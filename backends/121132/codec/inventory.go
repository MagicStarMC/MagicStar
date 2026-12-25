package main

import (
	"github.com/df-mc/worldupgrader/itemupgrader"
	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

type itemMap struct {
	direct   map[int32]int32
	variants map[protocol.ItemType]protocol.ItemType
}

func newItemMap() itemMap {
	return itemMap{direct: map[int32]int32{0: 0}, variants: make(map[protocol.ItemType]protocol.ItemType)}
}

func (m itemMap) translate(src protocol.ItemType) (protocol.ItemType, bool) {
	if dst, ok := m.variants[src]; ok {
		return dst, true
	}
	id, ok := m.direct[src.NetworkID]
	src.NetworkID = id
	return src, ok
}

// Older block items encode species, colour and stone variants in four metadata bits.
// Build this index once per protocol. A simple rename preserves all damage values.
func legacyVariants(items map[string]int32) map[string]protocol.ItemType {
	variants := make(map[string]protocol.ItemType)
	ambiguous := make(map[string]bool)
	for name, id := range items {
		for meta := int16(0); meta < 16; meta++ {
			up := itemupgrader.Upgrade(itemupgrader.ItemMeta{Name: name, Meta: meta})
			if up.Name == name || up.Meta != 0 {
				continue
			}
			if _, exists := variants[up.Name]; exists {
				ambiguous[up.Name] = true
			}
			variants[up.Name] = protocol.ItemType{NetworkID: id, MetadataValue: uint32(meta)}
		}
	}
	for name := range ambiguous {
		delete(variants, name)
	}
	return variants
}

func (s *session) restoreBlock(id uint32) (uint32, bool) {
	if id == 0 {
		return 0, true
	}
	native := s.nativeBlocks[id]
	return native, native != 0
}

func (s *session) restoreStack(stack *protocol.ItemStack) bool {
	if stack.NetworkID == 0 {
		return stack.BlockRuntimeID == 0
	}
	id, ok := s.nativeItems.translate(stack.ItemType)
	block, found := s.restoreBlock(uint32(stack.BlockRuntimeID))
	if !ok || !found {
		return false
	}
	stack.ItemType = id
	stack.BlockRuntimeID = int32(block)
	return true
}

func (s *session) restoreActions(actions []protocol.InventoryAction) bool {
	for i := range actions {
		a := &actions[i]
		if !s.restoreStack(&a.OldItem.Stack) || !s.restoreStack(&a.NewItem.Stack) {
			return false
		}
	}
	return true
}

func (s *session) restoreUse(use *protocol.UseItemTransactionData) bool {
	id, ok := s.restoreBlock(use.BlockRuntimeID)
	if !ok {
		return false
	}
	use.BlockRuntimeID = id
	return s.restoreStack(&use.HeldItem.Stack) && s.restoreActions(use.Actions)
}

func (s *session) restoreRequest(request protocol.ItemStackRequest) bool {
	for _, a := range request.Actions {
		if craft, ok := a.(*protocol.AutoCraftRecipeStackRequestAction); ok {
			if !remapIngredients(s.nativeItems, craft.Ingredients) {
				return false
			}
		}
		if results, ok := a.(*protocol.CraftResultsDeprecatedStackRequestAction); ok {
			for i := range results.ResultItems {
				if !s.restoreStack(&results.ResultItems[i]) {
					return false
				}
			}
		}
	}
	return true
}

func (s *session) restoreItems(p packet.Packet) bool {
	switch v := p.(type) {
	case *packet.MobEquipment:
		return s.actor != 0 && v.EntityRuntimeID == s.actor && s.restoreStack(&v.NewItem.Stack)
	case *packet.InventoryTransaction:
		if !s.restoreActions(v.Actions) {
			return false
		}
		switch a := v.TransactionData.(type) {
		case *protocol.UseItemTransactionData:
			return s.restoreUse(a)
		case *protocol.UseItemOnEntityTransactionData:
			return s.restoreStack(&a.HeldItem.Stack)
		case *protocol.ReleaseItemTransactionData:
			return s.restoreStack(&a.HeldItem.Stack)
		}
	case *packet.PlayerAuthInput:
		return s.restoreUse(&v.ItemInteractionData) && s.restoreRequest(v.ItemStackRequest)
	case *packet.ItemStackRequest:
		for _, req := range v.Requests {
			if !s.restoreRequest(req) {
				return false
			}
		}
	}
	return true
}

func remapIngredients(ids itemMap, ingredients []protocol.ItemDescriptorCount) bool {
	for _, ingredient := range ingredients {
		if desc, ok := ingredient.Descriptor.(*protocol.DefaultItemDescriptor); ok {
			id, found := ids.translate(protocol.ItemType{NetworkID: int32(desc.NetworkID), MetadataValue: uint32(desc.MetadataValue)})
			if !found {
				return false
			}
			desc.NetworkID, desc.MetadataValue = int16(id.NetworkID), int16(id.MetadataValue)
		}
	}
	return true
}

func (s *session) outputs(items []protocol.ItemStack) bool {
	for i, stack := range items {
		if _, ok := s.itemIDs.translate(stack.ItemType); !ok {
			return false
		}
		item := protocol.ItemInstance{Stack: stack}
		s.item(&item)
		items[i] = item.Stack
	}
	return true
}

func (s *session) recipe(recipe protocol.Recipe) bool {
	switch r := recipe.(type) {
	case *protocol.ShapedRecipe:
		return remapIngredients(s.itemIDs, r.Input) && s.outputs(r.Output)
	case *protocol.ShapelessRecipe:
		return remapIngredients(s.itemIDs, r.Input) && s.outputs(r.Output)
	case *protocol.ShulkerBoxRecipe:
		return s.recipe(&r.ShapelessRecipe)
	case *protocol.FurnaceDataRecipe:
		return s.recipe(&r.FurnaceRecipe)
	case *protocol.FurnaceRecipe:
		id, ok := s.itemIDs.translate(r.InputType)
		if !ok {
			return false
		}
		r.InputType = id
		output := []protocol.ItemStack{r.Output}
		if !s.outputs(output) {
			return false
		}
		r.Output = output[0]
		return true
	case *protocol.SmithingTransformRecipe:
		output := []protocol.ItemStack{r.Result}
		if !s.outputs(output) {
			return false
		}
		r.Result = output[0]
		return remapIngredients(s.itemIDs, []protocol.ItemDescriptorCount{r.Template, r.Base, r.Addition})
	case *protocol.SmithingTrimRecipe:
		return remapIngredients(s.itemIDs, []protocol.ItemDescriptorCount{r.Template, r.Base, r.Addition})
	case *protocol.MultiRecipe:
		return true
	}
	return false
}

func (s *session) recipes(p *packet.CraftingData) {
	kept := p.Recipes[:0]
	for _, r := range p.Recipes {
		if s.recipe(r) {
			kept = append(kept, r)
		}
	}
	p.Recipes = kept
	potions := p.PotionRecipes[:0]
	for _, r := range p.PotionRecipes {
		input, a := s.itemIDs.direct[r.InputPotionID]
		output, b := s.itemIDs.direct[r.OutputPotionID]
		reagent, c := s.itemIDs.direct[r.ReagentItemID]
		if a && b && c {
			r.InputPotionID, r.OutputPotionID, r.ReagentItemID = input, output, reagent
			potions = append(potions, r)
		}
	}
	p.PotionRecipes = potions
	containers := p.PotionContainerChangeRecipes[:0]
	for _, r := range p.PotionContainerChangeRecipes {
		input, a := s.itemIDs.direct[r.InputItemID]
		output, b := s.itemIDs.direct[r.OutputItemID]
		reagent, c := s.itemIDs.direct[r.ReagentItemID]
		if a && b && c {
			r.InputItemID, r.OutputItemID, r.ReagentItemID = input, output, reagent
			containers = append(containers, r)
		}
	}
	p.PotionContainerChangeRecipes = containers
	p.MaterialReducers = nil
}
