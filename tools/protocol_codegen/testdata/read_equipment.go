// Decode the server's converted remote equipment bodies with a single historical Go codec.
package main

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"image/color"
	"os"
	"reflect"
	"strconv"

	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

// The two p975 item readers return nil and empty lists respectively for
// the same empty restrictions. Keep all non-empty fields and IDs exact.
func sameItem(a, b protocol.ItemInstance) bool {
	if protocol.CurrentProtocol == 975 {
		for _, stack := range []*protocol.ItemStack{&a.Stack, &b.Stack} {
			if len(stack.CanBePlacedOn) == 0 {
				stack.CanBePlacedOn = nil
			}
			if len(stack.CanBreak) == 0 {
				stack.CanBreak = nil
			}
		}
	}
	return reflect.DeepEqual(a, b)
}

func appendPickup(trace *bytes.Buffer, sender int, stack protocol.ItemInstance, shield int32) {
	drop := packet.AddItemActor{
		EntityUniqueID:  -0x100000001 - int64(sender),
		EntityRuntimeID: 0x200000082 + uint64(sender),
		Item:            stack,
		Position:        [3]float32{-12.5, 64.25, 3.75},
		Velocity:        [3]float32{0.125, -0.5, 0.25},
	}
	pickup := packet.TakeItemActor{ItemEntityRuntimeID: drop.EntityRuntimeID, TakerEntityRuntimeID: 129}
	removal := packet.RemoveActor{EntityUniqueID: drop.EntityUniqueID}
	writer := protocol.NewWriter(trace, shield)
	for _, pk := range []packet.Packet{&drop, &pickup, &removal} {
		var frame bytes.Buffer
		frame.WriteByte(byte(pk.ID()))
		pk.Marshal(protocol.NewWriter(&frame, shield))
		body := frame.Bytes()
		writer.ByteSlice(&body)
	}
}

// Encode the same choices independently for each observer. The diagonal
// supplies client requests, the rest are expected server updates.
func encodeSelections(apple, shield int32, sender int, returning packet.AddPlayer) {
	check(shield != 0 && shield != apple, "shield missing from selection registry")
	for step, item := range []int32{apple, 0, apple, shield, shield, apple} {
		slot := byte((sender + step) % 9)
		if item == shield {
			slot = 6
		}
		hand := packet.MobEquipment{
			EntityRuntimeID: uint64(sender)<<16 | 130,
			InventorySlot:   slot,
			HotBarSlot:      slot,
		}
		hand.NewItem.Stack.NetworkID = item
		switch item {
		case apple:
			hand.NewItem.Stack.Count = uint16((sender+step)%64 + 1)
			hand.NewItem.StackNetworkID = int32(sender*10 + step)
		case shield:
			hand.NewItem.Stack.Count = 1
			hand.NewItem.StackNetworkID = int32(sender*10 + 3)
		}
		var body bytes.Buffer
		hand.Marshal(protocol.NewWriter(&body, shield))
		var tick uint64
		if item == shield {
			// Older writers omit the tick from their public item model. Verify the
			// wire boundary before setting a non-zero tick on the same stack.
			check(body.Len() >= 11 && bytes.HasSuffix(body.Bytes(), append(make([]byte, 8), slot, slot, 0)),
				"unexpected shield trailer")
			if step == 4 {
				tick = uint64(sender)<<32 | 0x1234
				binary.LittleEndian.PutUint64(body.Bytes()[body.Len()-11:], tick)
			}
		}
		// AddPlayer and MobEquipment can use different item encodings in the same version.
		returning.EntityRuntimeID = hand.EntityRuntimeID
		returning.HeldItem = hand.NewItem
		if tick != 0 && protocol.CurrentProtocol >= 975 {
			returning.HeldItem = shieldAtTick(returning.HeldItem, tick)
		}
		var spawn bytes.Buffer
		returning.Marshal(protocol.NewWriter(&spawn, shield))
		if tick != 0 && protocol.CurrentProtocol < 975 {
			var held bytes.Buffer
			protocol.NewWriter(&held, shield).ItemInstance(&returning.HeldItem)
			check(bytes.HasSuffix(held.Bytes(), make([]byte, 8)) && bytes.Count(spawn.Bytes(), held.Bytes()) == 1,
				"ambiguous legacy spawn shield")
			offset := bytes.Index(spawn.Bytes(), held.Bytes()) + held.Len() - 8
			binary.LittleEndian.PutUint64(spawn.Bytes()[offset:], tick)
		}
		var trace bytes.Buffer
		writer := protocol.NewWriter(&trace, shield)
		join := append([]byte{byte(returning.ID())}, spawn.Bytes()...)
		update := append([]byte{byte(hand.ID())}, body.Bytes()...)
		writer.ByteSlice(&join)
		writer.ByteSlice(&update)
		if step == 0 {
			appendPickup(&trace, sender, hand.NewItem, shield)
		}
		path := fmt.Sprintf("%d.%d.%d.select", sender, protocol.CurrentProtocol, step)
		if err := os.WriteFile(path, trace.Bytes(), 0600); err != nil {
			panic(err)
		}
	}
}

func readShield(name string, pk packet.Packet, id int32, trailer int, tick uint64) {
	body := readPacket(name, pk, id)
	var encoded bytes.Buffer
	pk.Marshal(protocol.NewWriter(&encoded, id))
	offset := encoded.Len() - trailer - 8
	check(offset >= 0 && len(body) == encoded.Len() && binary.LittleEndian.Uint64(body[offset:]) == tick,
		name+" native tick")
	_, equipment := pk.(*packet.MobEquipment)
	_, slot := pk.(*packet.InventorySlot)
	if protocol.CurrentProtocol < 975 || (protocol.CurrentProtocol == 975 && (equipment || slot)) {
		// In 975 only MobEquipment and InventorySlot use ItemInstanceNew,
		// which drops the tick. InventoryContent and transactions retain it.
		check(binary.LittleEndian.Uint64(encoded.Bytes()[offset:]) == 0, name+" legacy tick offset")
		binary.LittleEndian.PutUint64(encoded.Bytes()[offset:], tick)
	}
	check(bytes.Equal(body, encoded.Bytes()), name+" framing or blocking tick")
}

// Older ItemStack definitions lack this field. Adjust only the expected copy.
func shieldAtTick(item protocol.ItemInstance, tick uint64) protocol.ItemInstance {
	reflect.ValueOf(&item.Stack).Elem().FieldByName("BlockingTick").SetInt(int64(tick))
	return item
}

func checkShieldTransactions(remote protocol.ItemInstance, id int32) {
	const tick = 0x1000000001234
	face := int32(-1)
	if protocol.CurrentProtocol >= 1001 {
		face = 255 // Starting with this layout the face is a byte, not a signed VarInt.
	}
	if protocol.CurrentProtocol >= 975 {
		remote = shieldAtTick(remote, tick)
	}
	// Vectors and a zero block ID follow the item. Prediction and cooldown
	// arrived at separate protocol boundaries.
	trailer := 25
	if protocol.CurrentProtocol > 686 {
		trailer++
	}
	if protocol.CurrentProtocol > 924 {
		trailer++
	}
	checkUse := func(name string, request int32, hand uint64) {
		var tx packet.InventoryTransaction
		readShield(fmt.Sprintf("%s_%d", name, request), &tx, id, trailer, tick)
		check(tx.LegacyRequestID == request && len(tx.Actions) == 0, "shield transaction header")
		if request == -2 {
			check(len(tx.LegacySetItemSlots) == 1 && tx.LegacySetItemSlots[0].ContainerID == 7 &&
				bytes.Equal(tx.LegacySetItemSlots[0].Slots, []byte{3, 6}), "legacy slot list")
		} else {
			check(len(tx.LegacySetItemSlots) == 0, "unexpected legacy slots")
		}
		use, ok := tx.TransactionData.(*protocol.UseItemTransactionData)
		check(ok && use.ActionType == 1 && use.HotBarSlot == 6 && use.BlockFace == face &&
			use.BlockPosition == (protocol.BlockPos{2, -4, 3}) && use.BlockRuntimeID == 0 &&
			sameItem(use.HeldItem, remote), "shield use fields")
		selector := reflect.ValueOf(use).Elem().FieldByName("Hand")
		check(selector.IsValid() == (protocol.CurrentProtocol >= 2193), "shield use hand layout")
		if selector.IsValid() {
			check(selector.Uint() == hand, "shield use hand changed")
		}
	}
	for _, request := range []int32{0, -1, -2, -3} {
		checkUse("use_shield", request, 0)
		if protocol.CurrentProtocol >= 2193 {
			checkUse("offhand_shield", request, 1)
		}
	}
	var hit, release packet.InventoryTransaction
	readShield("attack_shield", &hit, id, 24, tick)
	attack, ok := hit.TransactionData.(*protocol.UseItemOnEntityTransactionData)
	check(ok && attack.TargetEntityRuntimeID == 130 && attack.ActionType == 1 &&
		attack.HotBarSlot == 6 && sameItem(attack.HeldItem, remote), "shield actor use")
	releaseTail := 12
	if protocol.CurrentProtocol >= 2225 {
		releaseTail++ // Only the two latest layouts append a hand after the vector.
	}
	readShield("release_shield", &release, id, releaseTail, tick)
	stop, ok := release.TransactionData.(*protocol.ReleaseItemTransactionData)
	check(ok && stop.ActionType == 1 && stop.HotBarSlot == 6 && sameItem(stop.HeldItem, remote), "shield release")
}

func checkShield(id int32) {
	check(id != 0, "shield missing from item table")
	// The full inventory ends in a dynamic ID, a container plus capacity,
	// or a container plus empty storage (one byte before 1001, eight after).
	trailer := 3
	if protocol.CurrentProtocol <= 686 {
		trailer = 0
	} else if protocol.CurrentProtocol == 712 {
		trailer = 1
	} else if protocol.CurrentProtocol >= 1001 {
		trailer = 10
	}
	var pristine protocol.ItemInstance
	for _, phase := range []struct {
		name string
		tick uint64
	}{{"shield", 0}, {"blocking", 0x1234}, {"damaged", 0x1000000001234}, {"broken", 0}} {
		read := func(suffix string, pk packet.Packet, tail int) {
			if phase.name == "broken" {
				decode(phase.name+suffix, pk)
				return
			}
			readShield(phase.name+suffix, pk, id, tail, phase.tick)
		}
		var main, remote packet.MobEquipment
		var slot, hotbarStored, offhand, stored packet.InventorySlot
		var snapshot packet.InventoryContent
		read("_main", &main, 3)
		read("_remote", &remote, 3)
		read("", &slot, 0)
		read("_hotbar_storage", &hotbarStored, 0)
		read("_offhand", &offhand, 0)
		read("_storage", &stored, 0)
		read("_content", &snapshot, trailer)
		if phase.name == "shield" {
			pristine = remote.NewItem
			stack := pristine.Stack
			check(stack.NetworkID == id && pristine.StackNetworkID == -3 && stack.Count == 1 &&
				stack.MetadataValue == 0 && stack.BlockRuntimeID == 0 && len(stack.NBTData) == 0 &&
				len(stack.CanBePlacedOn) == 0 && len(stack.CanBreak) == 0, "initial shield")
		}
		expected := pristine
		switch phase.name {
		case "blocking":
			checkShieldTransactions(remote.NewItem, id)
		case "damaged":
			expected.Stack.NBTData = map[string]any{"Damage": int32(335)}
			expected.Stack.CanBePlacedOn = []string{"minecraft:stone"}
			expected.Stack.CanBreak = []string{"minecraft:dirt"}
		case "broken":
			expected = protocol.ItemInstance{}
			// Through 860 ItemInstance allocates an empty NBT map before reading the air ID.
			if protocol.CurrentProtocol <= 860 {
				expected.Stack.NBTData = map[string]any{}
			}
		}
		if protocol.CurrentProtocol >= 1001 {
			expected = shieldAtTick(expected, phase.tick)
		}
		check(main.EntityRuntimeID == 130 && main.WindowID == 0 && main.InventorySlot == 6 && main.HotBarSlot == 6 &&
			sameItem(main.NewItem, expected), phase.name+" main hand")
		check(remote.EntityRuntimeID == 130 && remote.WindowID == protocol.WindowIDOffHand &&
			remote.InventorySlot == 0 && remote.HotBarSlot == 0 && sameItem(remote.NewItem, expected), phase.name+" offhand")
		for _, delta := range []packet.InventorySlot{slot, hotbarStored} {
			check(delta.WindowID == 0 && delta.Slot == 6 && sameItem(delta.NewItem, expected), phase.name+" hotbar")
		}
		for _, delta := range []packet.InventorySlot{offhand, stored} {
			check(delta.WindowID == protocol.WindowIDOffHand && delta.Slot == 0 && sameItem(delta.NewItem, expected),
				phase.name+" offhand slot")
		}
		if protocol.CurrentProtocol == 975 {
			expected = shieldAtTick(expected, phase.tick)
		}
		check(snapshot.WindowID == offhand.WindowID && len(snapshot.Content) == 1 && sameItem(snapshot.Content[0], expected),
			phase.name+" offhand content")
	}
}

func checkIconCrack(name string, item int32) {
	var event packet.LevelEvent
	decode("icon_crack_"+name, &event)
	// Some historical Go constants differ from Mojang's native IconCrack ID.
	check(event.ID() == 25 && event.EventType == 0x400e && event.Position == [3]float32{-12.5, 64.25, 3.75},
		name+" IconCrack type or position")
	check(event.EventData>>16 == item && event.EventData&0xffff == 0, name+" IconCrack item or metadata")
}

func checkChestUpdates(apple int32) {
	if protocol.CurrentProtocol <= 712 || protocol.CurrentProtocol > 944 {
		return
	}
	// FullContainerName is absent in the oldest codecs.
	checkName := func(pk packet.Packet) {
		container := reflect.ValueOf(pk).Elem().FieldByName("Container")
		check(container.FieldByName("ContainerID").Uint() == 7 &&
			container.FieldByName("DynamicContainerID").IsZero(), "chest container name")
	}
	for _, count := range []int{27, 54} {
		prefix := fmt.Sprintf("chest_%d", count)
		var snapshot packet.InventoryContent
		decode(prefix, &snapshot)
		checkName(&snapshot)
		check(snapshot.WindowID == 3 && len(snapshot.Content) == count, "chest window or size")
		last := snapshot.Content[count-1]
		check(last.Stack.NetworkID == apple && last.Stack.Count == 1 && last.StackNetworkID == -3, "chest apple")
		var clear, restore packet.InventorySlot
		decode(prefix+"_clear", &clear)
		decode(prefix+"_restore", &restore)
		for _, delta := range []*packet.InventorySlot{&clear, &restore} {
			checkName(delta)
			check(delta.WindowID == 3 && int(delta.Slot) == count-1, "chest slot")
		}
		check(sameItem(clear.NewItem, snapshot.Content[0]) && sameItem(restore.NewItem, last), "chest clear and restore")
	}
	fmt.Printf("p%d chest snapshots, clears and restores OK\n", protocol.CurrentProtocol)
}

func checkDroppedItems(apple, shield int32) {
	checkDrop := func(name string, pk packet.AddItemActor, unique int64, runtime uint64, id int32, count uint16, fishing bool) {
		check(pk.ID() == 15 && pk.EntityUniqueID == unique && pk.EntityRuntimeID == runtime, name+" drop identity")
		stack := pk.Item.Stack
		check(pk.Item.StackNetworkID == -3 && stack.NetworkID == id && stack.Count == count &&
			stack.MetadataValue == 0 && stack.BlockRuntimeID == 0 && len(stack.NBTData) == 0 &&
			len(stack.CanBePlacedOn) == 0 && len(stack.CanBreak) == 0, name+" dropped stack")
		check(pk.Position == [3]float32{-12.5, 64.25, 3.75} && pk.Velocity == [3]float32{0.125, -0.5, 0.25},
			name+" drop position or velocity")
		check(pk.FromFishing == fishing && len(pk.EntityMetadata) == 1 &&
			pk.EntityMetadata[protocol.EntityDataKeyVariant] == int32(5), name+" drop fishing or metadata")
	}
	var apples, droppedShield packet.AddItemActor
	decode("drop_apple", &apples)
	checkDrop("apple", apples, -0x100000001, 0x200000082, apple, 2, true)
	// Two vectors, one variant entry and the fishing flag follow the shield.
	trailer := 24 + 4 + 1
	if protocol.CurrentProtocol >= 2168 {
		trailer++ // Metadata type selector.
	}
	readShield("drop_shield", &droppedShield, shield, trailer, 0x1000000001234)
	checkDrop("shield", droppedShield, -0x100000002, 0x200000083, shield, 1, false)
}

func checkShieldStates(next func(packet.Packet), visitor packet.AddPlayer) {
	const (
		collision int64 = 1 << protocol.EntityDataFlagHasCollision
		crouched        = collision | 1<<protocol.EntityDataFlagSneaking
		blocking  int64 = 1 << (protocol.EntityDataFlagBlocking - 64)
		raising   int64 = 1 << (protocol.EntityDataFlagTransitionBlocking - 64)
		blocked   int64 = 1 << (protocol.EntityDataFlagBlockedUsingShield - 64)
		damaged   int64 = 1 << (protocol.EntityDataFlagBlockedUsingDamagedShield - 64)
	)
	for step, state := range []struct {
		name            string
		flags, flagsTwo int64
	}{
		{"sneak", crouched, 0},
		{"raise", crouched, raising},
		{"block", crouched, blocking},
		{"hit", crouched, blocking | blocked},
		{"recover", crouched, blocking},
		{"damaged shield hit", crouched, blocking | damaged},
		{"lower", crouched, 0},
		{"stand", collision, 0},
	} {
		var pk packet.SetActorData
		next(&pk)
		check(pk.EntityRuntimeID == visitor.EntityRuntimeID && pk.Tick == 1<<32+uint64(step+1),
			state.name+" actor or tick")
		check(len(pk.EntityMetadata) == 2 && pk.EntityMetadata[protocol.EntityDataKeyFlags] == state.flags &&
			pk.EntityMetadata[protocol.EntityDataKeyFlagsTwo] == state.flagsTwo, state.name+" shield flags")
		check(len(pk.EntityProperties.IntegerProperties) == 0 && len(pk.EntityProperties.FloatProperties) == 0,
			state.name+" unexpected actor properties")
	}
}

func checkPlayerLifecycle(apple, shield int32) packet.AddPlayer {
	trace, err := os.ReadFile(fmt.Sprintf("%d.lifecycle", protocol.CurrentProtocol))
	if err != nil {
		panic(err)
	}
	batch := bytes.NewBuffer(trace)
	reader := protocol.NewReader(batch, shield, true)
	next := func(pk packet.Packet) {
		var frame []byte
		reader.ByteSlice(&frame)
		check(len(frame) > 0 && uint32(frame[0]) == pk.ID(), fmt.Sprintf("expected %T in join sequence", pk))
		body := bytes.NewBuffer(frame[1:])
		pk.Marshal(protocol.NewReader(body, shield, true))
		var encoded bytes.Buffer
		pk.Marshal(protocol.NewWriter(&encoded, shield))
		want := frame[1:]
		if list, ok := pk.(*packet.PlayerList); ok && protocol.CurrentProtocol == 2259 {
			// The 2225 fixture writes "false". The 2259 reader accepts it
			// case-insensitively and its writer emits "False" for that value.
			expectedFlags := 0
			for _, entry := range list.Entries {
				if entry.Username != "" {
					expectedFlags++
				}
			}
			check(bytes.Count(want, []byte("\x05false")) == expectedFlags, "missing native skin trust flag")
			want = bytes.ReplaceAll(want, []byte("\x05false"), []byte("\x05False"))
		}
		check(body.Len() == 0 && bytes.Equal(want, encoded.Bytes()), fmt.Sprintf("%T framing or re-encoding", pk))
	}
	list := func(action uint64, count int) []protocol.PlayerListEntry {
		var pk packet.PlayerList
		next(&pk)
		check(len(pk.Entries) == count, "roster size")
		for _, entry := range pk.Entries {
			// ActionType moved from the packet to each entry in 2168.
			owner := reflect.ValueOf(pk)
			if protocol.CurrentProtocol >= 2168 {
				owner = reflect.ValueOf(entry)
			}
			check(owner.FieldByName("ActionType").Uint() == action, "roster action")
		}
		return pk.Entries
	}
	visible := make(map[uint64]packet.AddPlayer)
	join := func(entry protocol.PlayerListEntry, runtime uint64, item int32) {
		var actor packet.AddPlayer
		next(&actor)
		check(actor.UUID == entry.UUID && actor.Username == entry.Username && actor.BuildPlatform == entry.BuildPlatform &&
			actor.PlatformChatID == entry.PlatformChatID && actor.AbilityData.EntityUniqueID == entry.EntityUniqueID &&
			actor.EntityRuntimeID == runtime, "actor and roster identity disagree")
		held := actor.HeldItem
		check(held.Stack.NetworkID == item && ((item == 0 && held.Stack.Count == 0 && held.StackNetworkID == 0) ||
			(item != 0 && held.Stack.Count == 1 && held.StackNetworkID == -3)), "wrong held item on join")
		for _, other := range visible {
			check(actor.UUID != other.UUID && actor.AbilityData.EntityUniqueID != other.AbilityData.EntityUniqueID &&
				actor.EntityRuntimeID != other.EntityRuntimeID, "duplicate visible actor")
		}
		visible[actor.EntityRuntimeID] = actor
	}
	initial := list(0, 2)
	visitor, resident := initial[0], initial[1]
	if protocol.CurrentProtocol <= 1001 {
		check(any(visitor.Skin.SkinColour) == "#112233" && any(resident.Skin.SkinColour) == "#0",
			"legacy roster base colours")
	} else {
		check(any(visitor.Skin.SkinColour) == (color.RGBA{R: 0x11, G: 0x22, B: 0x33, A: 0x80}) &&
			any(resident.Skin.SkinColour) == (color.RGBA{}), "modern roster base colours")
	}
	check(bytes.Equal(visitor.UUID[:], bytes.Repeat([]byte{'a'}, 16)) && visitor.EntityUniqueID == -99 &&
		visitor.Username == "player" && visitor.BuildPlatform == 8, "visitor identity")
	check(bytes.Equal(resident.UUID[:], bytes.Repeat([]byte{'b'}, 16)) && resident.EntityUniqueID == 1 &&
		resident.Username == "host" && resident.BuildPlatform == 8, "resident identity")
	join(visitor, 128, apple)
	join(resident, 129, 0)
	var leave packet.RemoveActor
	next(&leave)
	check(leave.EntityUniqueID == visitor.EntityUniqueID, "RemoveActor must use the signed unique ID")
	for runtime, actor := range visible {
		if actor.AbilityData.EntityUniqueID == leave.EntityUniqueID {
			delete(visible, runtime)
		}
	}
	removed := list(1, 1)[0]
	check(removed.UUID == visitor.UUID && len(visible) == 1 && visible[129].UUID == resident.UUID, "wrong player left")
	returning := list(0, 1)[0]
	check(reflect.DeepEqual(returning, visitor), "returning roster entry changed")
	join(returning, 130, shield)
	checkShieldStates(next, visible[130])
	_, stale := visible[128]
	check(batch.Len() == 0 && !stale && len(visible) == 2 && visible[129].UUID == resident.UUID &&
		visible[130].UUID == visitor.UUID, "extra packet or stale actor after rejoin")
	return visible[130]
}

func main() {
	check(len(os.Args) >= 2 && os.Args[1] == fmt.Sprint(protocol.CurrentProtocol), "wrong codec selected")
	var registry packet.Packet = &packet.StartGame{}
	if protocol.CurrentProtocol >= 776 {
		registry = packet.NewServerPool()[162]()
	}
	// The full registry includes NBT maps with no guaranteed iteration order.
	readPacket("registry", registry, 0)
	items := reflect.ValueOf(registry).Elem().FieldByName("Items").Interface().([]protocol.ItemEntry)
	var apple, egg, shield int32
	for _, item := range items {
		switch item.Name {
		case "minecraft:apple":
			apple = int32(item.RuntimeID)
		case "minecraft:frostbite_spawn_egg":
			egg = int32(item.RuntimeID)
		case "minecraft:shield":
			shield = int32(item.RuntimeID)
		}
	}
	check(apple != 0, "apple missing from item table")
	checkShield(shield)
	checkIconCrack("apple", apple)
	checkIconCrack("shield", shield)
	checkDroppedItems(apple, shield)
	checkChestUpdates(apple)
	returning := checkPlayerLifecycle(apple, shield)
	var other int32
	if protocol.CurrentProtocol >= 2225 {
		check(egg == 791, "missing native spawn egg")
		other = egg
	} else if protocol.CurrentProtocol != 1001 {
		check(egg == 0, "unavailable spawn egg advertised")
	}
	var initial packet.AddPlayer
	var initialHand packet.MobEquipment
	for _, kind := range []string{"apple", "other", "disc_press", "restored"} {
		if kind == "disc_press" && protocol.CurrentProtocol != 2259 {
			continue
		}
		var spawn packet.AddPlayer
		var hand packet.MobEquipment
		var armor packet.MobArmourEquipment
		decode(kind+"_spawn", &spawn)
		decode(kind+"_hand", &hand)
		decode(kind+"_armor", &armor)
		expected := apple
		if kind == "other" {
			expected = other
		} else if kind == "disc_press" {
			expected = 0
			check(sameItem(hand.NewItem, protocol.ItemInstance{}), "disc_press left stale item fields")
		}
		check(spawn.DeviceID == "abc" && spawn.BuildPlatform == 8 && spawn.Username == "p", "player suffix or name")
		check(spawn.EntityRuntimeID == 130 && hand.EntityRuntimeID == 130 && hand.HotBarSlot == 3 &&
			hand.InventorySlot == 3 && hand.WindowID == 0, "wrong actor or equipment slot")
		check(hand.NewItem.Stack.NetworkID == expected && sameItem(spawn.HeldItem, hand.NewItem),
			kind+" spawn, hand and registry disagree")
		if expected != 0 {
			check(hand.NewItem.Stack.Count == 1 && hand.NewItem.StackNetworkID == -3, "item count or stack ID")
		} else {
			check(hand.NewItem.Stack.Count == 0 && hand.NewItem.StackNetworkID == 0, "stale stack")
		}
		if kind == "apple" {
			initial, initialHand = spawn, hand
		} else if kind == "restored" {
			check(reflect.DeepEqual(spawn, initial) && reflect.DeepEqual(hand, initialHand), "item not restored")
		}
		check(armor.EntityRuntimeID == 130 && sameItem(armor.Helmet, hand.NewItem) &&
			sameItem(armor.Chestplate, initialHand.NewItem) && armor.Leggings.Stack.NetworkID == 0 &&
			armor.Boots.Stack.NetworkID == 0, kind+" armor or neighboring slot changed")
	}
	if protocol.CurrentProtocol == 2259 {
		fmt.Println("p2259 disc_press spawn, remote hand and armor clear and restore OK")
	}
	for _, arg := range os.Args[2:] {
		sender, err := strconv.Atoi(arg)
		check(err == nil && sender > 0, "bad sender")
		encodeSelections(apple, shield, sender, returning)
	}
	fmt.Printf("p%d equipment OK, apple %d, %d items, roster and rejoin OK, shield flags OK, shield wear and clear OK, IconCrack apple and shield OK, AddItemActor apple and shield OK\n",
		protocol.CurrentProtocol, apple, len(items))
}
