package main

import (
	"bytes"
	"embed"
	"encoding/binary"
	"fmt"
	"reflect"
	"sync"

	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

//go:embed assets/*
var assets embed.FS

type catalogue struct {
	blocks, nativeBlocks       map[uint32]uint32
	items                      map[string]int32
	variants                   map[string]protocol.ItemType
	components, biomes, actors []byte
	verify                     func(uint32, []byte)
	encode                     func(packet.Packet) []byte
	decode                     func(uint32, []byte) packet.Packet
}

var profiles = map[int]*catalogue{}
var nativeClient = packet.NewClientPool()
var nativePool = packet.NewServerPool()

func asset(version int, kind string) []byte {
	b, err := assets.ReadFile(fmt.Sprintf("assets/%d.%s", version, kind))
	if err != nil {
		panic(err)
	}
	return b
}

func newCatalogue(version int) *catalogue {
	c := &catalogue{blocks: map[uint32]uint32{}, nativeBlocks: map[uint32]uint32{0: 0}, items: map[string]int32{}, components: asset(version, "components"), biomes: asset(version, "biomes"), actors: asset(version, "actors")}
	b := asset(version, "blocks")
	for len(b) > 0 {
		native, old := binary.LittleEndian.Uint32(b), binary.LittleEndian.Uint32(b[4:])
		c.blocks[native] = old
		// Preserve exact identities and reject ambiguous reverse mappings.
		if prev, ok := c.nativeBlocks[old]; !ok || old == native {
			c.nativeBlocks[old] = native
		} else if prev != old && prev != native {
			c.nativeBlocks[old] = 0
		}
		b = b[8:]
	}
	for b := asset(version, "visuals"); len(b) > 0; b = b[8:] {
		c.blocks[binary.LittleEndian.Uint32(b)] = binary.LittleEndian.Uint32(b[4:])
	}
	return c
}

// Only explicitly selected packets enter this projection. Different named structs
// in the pinned releases share fields, while target Marshal controls wire order.
func project(dst, src any) {
	assign(reflect.ValueOf(dst).Elem(), reflect.ValueOf(src).Elem())
}
func projectWorld(dst any, src *packet.StartGame) {
	target := reflect.ValueOf(dst).Elem()
	native := reflect.ValueOf(src).Elem()
	for i := 0; i < target.NumField(); i++ {
		key := target.Type().Field(i).Name
		if key == "ForceExperimentalGameplay" || key == "Items" || key == "Blocks" {
			continue
		}
		if field := native.FieldByName(key); field.IsValid() {
			assign(target.Field(i), field)
		}
	}
}

// The concrete type of a recipe or ingredient is encoded by a wire tag.
// Resolve it in the destination protocol before projecting its fields.
var variants = map[reflect.Type]map[reflect.Type]reflect.Type{}

func registerVariant[To, From any](target To, source From) {
	key := reflect.TypeFor[To]()
	if variants[key] == nil {
		variants[key] = map[reflect.Type]reflect.Type{}
	}
	variants[key][reflect.TypeOf(source)] = reflect.TypeOf(target)
}

func assign(dst, src reflect.Value) {
	if src.Type().AssignableTo(dst.Type()) {
		dst.Set(src)
		return
	}
	if src.Kind() != dst.Kind() {
		panic("field type mismatch")
	}
	switch dst.Kind() {
	case reflect.Interface:
		target := variants[dst.Type()][src.Elem().Type()]
		if target == nil {
			panic("unknown wire variant")
		}
		value := reflect.New(target.Elem())
		assign(value.Elem(), src.Elem().Elem())
		dst.Set(value)
	case reflect.Struct:
		if src.Type() == reflect.TypeOf(protocol.StackResponseContainerInfo{}) {
			container := src.Interface().(protocol.StackResponseContainerInfo).Container
			if container.ContainerID >= protocol.ContainerDynamic {
				panic("dynamic container")
			}
			dst.FieldByName("ContainerID").SetUint(uint64(container.ContainerID))
		}
		for i := 0; i < dst.NumField(); i++ {
			field := dst.Field(i)
			if !field.CanSet() {
				continue
			}
			value := src.FieldByName(dst.Type().Field(i).Name)
			if value.IsValid() {
				assign(field, value)
			}
		}
	case reflect.Slice:
		dst.Set(reflect.MakeSlice(dst.Type(), src.Len(), src.Len()))
		for i := 0; i < src.Len(); i++ {
			assign(dst.Index(i), src.Index(i))
		}
	case reflect.Array:
		if dst.Len() != src.Len() {
			panic("array length mismatch")
		}
		for i := 0; i < src.Len(); i++ {
			assign(dst.Index(i), src.Index(i))
		}
	default:
		if !src.CanConvert(dst.Type()) {
			panic("no conversion")
		}
		dst.Set(src.Convert(dst.Type()))
	}
}

type session struct {
	sync.Mutex
	*catalogue
	actor                uint64
	shield               int32
	itemIDs, nativeItems itemMap
}

func (s *session) registry(items []protocol.ItemEntry) {
	s.itemIDs, s.nativeItems = newItemMap(), newItemMap()
	s.shield = 0
	for _, entry := range items {
		native := int32(entry.RuntimeID)
		if native == 0 {
			continue
		}
		if entry.Name == "minecraft:shield" {
			s.shield = int32(entry.RuntimeID)
		}
		if id, ok := s.items[entry.Name]; ok {
			s.itemIDs.direct[native] = id
			s.nativeItems.direct[id] = native
		} else if old, ok := s.variants[entry.Name]; ok {
			current := protocol.ItemType{NetworkID: native}
			s.itemIDs.variants[current] = old
			s.nativeItems.variants[old] = current
		}
	}
}
func (s *session) item(stack *protocol.ItemInstance) {
	if stack.Stack.NetworkID == 0 {
		return
	}
	id, ok := s.itemIDs.translate(stack.Stack.ItemType)
	if !ok {
		// A new item must not cancel updates to every other slot. BDS retains ownership.
		*stack = protocol.ItemInstance{}
		return
	}
	stack.Stack.ItemType = id
	if stack.Stack.BlockRuntimeID != 0 {
		stack.Stack.BlockRuntimeID = int32(s.block(uint32(stack.Stack.BlockRuntimeID)))
	}
}
func (s *session) block(id uint32) uint32 {
	if target, ok := s.blocks[id]; ok {
		return target
	}
	// A visible unknown block is preferable to a missing floor for new states.
	return 0xfffffffe
}

func (s *session) outgoing(id uint32, body []byte) ([]byte, int) {
	switch id {
	case 119:
		return s.actors, 0
	case 122:
		return s.biomes, 0
	}
	create := nativePool[id]
	if create == nil {
		return nil, 1
	}
	p := create()
	r := bytes.NewBuffer(body)
	p.Marshal(protocol.NewReader(r, s.shield, false))
	if r.Len() != 0 {
		return nil, 2
	}
	switch v := p.(type) {
	case *packet.ResourcePacksInfo:
		if v.TexturePackRequired || v.HasAddons || v.HasScripts || len(v.TexturePacks) != 0 {
			return nil, 3
		}
	case *packet.ResourcePackStack:
		if v.TexturePackRequired || len(v.TexturePacks) != 0 || len(v.Experiments) != 0 {
			return nil, 3
		}
	case *packet.StartGame:
		if v.Dimension != 0 || v.Hardcore || v.ClientSideGeneration || !v.UseBlockNetworkIDHashes || v.ForceExperimentalGameplay || len(v.Experiments) != 0 || v.EntityRuntimeID == 0 {
			return nil, 3
		}
		v.Blocks = nil
		v.ServerBlockStateChecksum = 0
		s.actor = v.EntityRuntimeID
	case *packet.ItemRegistry:
		s.registry(v.Items)
		return s.components, 0
	case *packet.LevelChunk:
		if v.Dimension != 0 || v.CacheEnabled {
			return nil, 3
		}
		if v.SubChunkCount < 0xfffffffe {
			v.RawPayload = s.terrain(v.RawPayload, v.SubChunkCount)
		}
	case *packet.SubChunk:
		if v.Dimension != 0 || v.CacheEnabled {
			return nil, 3
		}
		for i := range v.SubChunkEntries {
			entry := &v.SubChunkEntries[i]
			if entry.Result == 1 {
				entry.RawPayload = s.terrain(entry.RawPayload, 1)
			}
		}
	case *packet.UpdateSubChunkBlocks:
		for _, changes := range [][]protocol.BlockChangeEntry{v.Blocks, v.Extra} {
			for i := range changes {
				changes[i].BlockRuntimeID = s.block(changes[i].BlockRuntimeID)
			}
		}
	case *packet.CreativeContent:
		visible := v.Items[:0]
		for _, entry := range v.Items {
			if _, ok := s.itemIDs.translate(entry.Item.ItemType); !ok {
				continue
			}
			item := protocol.ItemInstance{Stack: entry.Item}
			s.item(&item)
			entry.Item = item.Stack
			visible = append(visible, entry)
		}
		v.Items = visible
	case *packet.MobArmourEquipment:
		for _, item := range []*protocol.ItemInstance{&v.Helmet, &v.Chestplate, &v.Leggings, &v.Boots} {
			s.item(item)
		}
	case *packet.CraftingData:
		s.recipes(v)
	case *packet.UpdateBlockSynced:
		v.NewBlockRuntimeID = s.block(v.NewBlockRuntimeID)
	case *packet.UpdateBlock:
		v.NewBlockRuntimeID = s.block(v.NewBlockRuntimeID)
	case *packet.InventoryTransaction:
		switch v.TransactionData.(type) {
		case *protocol.NormalTransactionData, *protocol.MismatchTransactionData:
		default:
			return nil, 3
		}
		for i := range v.Actions {
			s.item(&v.Actions[i].OldItem)
			s.item(&v.Actions[i].NewItem)
		}
	case *packet.InventoryContent:
		for i := range v.Content {
			s.item(&v.Content[i])
		}
	case *packet.InventorySlot:
		s.item(&v.NewItem)
	case *packet.MobEquipment:
		s.item(&v.NewItem)
	case *packet.AddItemActor:
		s.item(&v.Item)
		v.EntityMetadata = s.metadata(v.EntityMetadata)
	case *packet.AddPlayer:
		s.item(&v.HeldItem)
		v.EntityProperties = protocol.EntityProperties{}
		v.EntityMetadata = s.metadata(v.EntityMetadata)
	case *packet.SetActorData:
		v.EntityProperties = protocol.EntityProperties{}
		v.EntityMetadata = s.metadata(v.EntityMetadata)
	case *packet.AddActor:
		v.EntityMetadata = s.metadata(v.EntityMetadata)
		v.EntityProperties = protocol.EntityProperties{}
	case *packet.CorrectPlayerMovePrediction:
		if v.PredictionType != 0 {
			return nil, 3
		}
	}
	result := s.encode(p)
	if result == nil {
		return nil, 1
	}
	return result, 0
}

func (s *session) metadata(data map[uint32]any) map[uint32]any {
	result := make(map[uint32]any, len(data))
	for k, v := range data {
		if k > protocol.EntityDataKeyCollisionBox || k == protocol.EntityDataKeyInvulnerableTicks {
			continue
		}
		switch k {
		case protocol.EntityDataKeyFlagsTwo:
			if flags, ok := v.(int64); ok {
				v = flags & ((1 << (protocol.EntityDataFlagTimerFlag3 - 63)) - 1)
			}
		case protocol.EntityDataKeyDisplayTileRuntimeID, protocol.EntityDataKeyCarryBlockRuntimeID:
			if id, ok := v.(int32); ok && id != 0 {
				v = int32(s.block(uint32(id)))
			}
		}
		result[k] = v
	}
	return result
}

func (s *session) incoming(id uint32, body []byte) ([]byte, int) {
	var p packet.Packet
	switch id {
	case 144:
		if s.actor == 0 {
			return nil, 3
		}
		if len(body) > 65536 {
			return nil, 2
		}
		p = s.decode(id, body)
	case 129:
		p = &packet.ClientCacheStatus{Enabled: false}
	case 69:
		r := bytes.NewReader(body)
		radius, err := binary.ReadVarint(r)
		if err != nil || r.Len() != 1 || radius < 0 || radius > 128 {
			return nil, 2
		}
		p = &packet.RequestChunkRadius{ChunkRadius: int32(radius), MaxChunkRadius: body[len(body)-1]}
	default:
		p = s.decode(id, body)
	}
	if p == nil {
		return nil, 1
	}
	if !s.restoreItems(p) {
		return nil, 3
	}
	if ack, ok := p.(*packet.SetLocalPlayerAsInitialised); ok && (s.actor == 0 || ack.EntityRuntimeID != s.actor) {
		return nil, 3
	}
	var out bytes.Buffer
	p.Marshal(protocol.NewWriter(&out, s.shield))
	return out.Bytes(), 0
}
