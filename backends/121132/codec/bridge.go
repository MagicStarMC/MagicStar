package main

import "C"
import (
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
	"sync"
	"sync/atomic"
	"unsafe"
)

var sessions sync.Map
var sequence atomic.Uint64

//export MSNewRoute
func MSNewRoute(version C.int) C.ulonglong {
	c := profiles[int(version)]
	if c == nil {
		return 0
	}
	key := sequence.Add(1)
	sessions.Store(key, &session{catalogue: c})
	return C.ulonglong(key)
}

//export MSDropRoute
func MSDropRoute(key C.ulonglong) { sessions.Delete(uint64(key)) }

//export MSConvert
func MSConvert(key C.ulonglong, direction, packetID C.int, ptr unsafe.Pointer, size C.int, dest unsafe.Pointer, capacity C.int) (length C.int) {
	defer func() {
		if recover() != nil {
			length = -4
		}
	}()
	route, ok := sessions.Load(uint64(key))
	if !ok || size < 0 || size > 8<<20 || capacity < 0 || ptr == nil || dest == nil {
		return -5
	}
	s := route.(*session)
	s.Lock()
	defer s.Unlock()
	id := uint32(packetID)
	body := unsafe.Slice((*byte)(ptr), int(size))
	var result []byte
	var code int
	switch direction {
	case 0:
		if len(body) > 1<<20 {
			return -2
		}
		switch id {
		case packet.IDInventoryTransaction, packet.IDItemStackRequest, packet.IDMobEquipment, 8, 9, 19, 33, 36, 44, 45, 47, 69, 77, 101, 113, 115, 129, 144, 152, 175:
			result, code = s.incoming(id, body)
		default:
			return -1
		}
	case 1:
		switch id {
		case packet.IDInventoryTransaction, packet.IDAddPlayer, packet.IDPlayerList, packet.IDPlayerSkin, packet.IDCraftingData,
			packet.IDUpdateBlockSynced, packet.IDPlayerArmourDamage, packet.IDCompletedUsingItem,
			packet.IDClientStartItemCooldown, packet.IDSpawnExperienceOrb, packet.IDDeathInfo,
			packet.IDSetScoreboardIdentity, packet.IDSetDisplayObjective, packet.IDRemoveObjective,
			packet.IDItemStackResponse, packet.IDCreativeContent, packet.IDMobArmourEquipment, packet.IDUpdateSubChunkBlocks, 5, 6, 7, 9, 10, 11, 13, 14, 15, 17, 18, 19, 21, 25, 26, 27, 28, 29, 31, 33, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 56, 58, 59, 60, 62, 69, 70, 72, 74, 77, 86, 87, 88, 100, 108, 111, 115, 119, 121, 122, 123, 138, 144, 150, 158, 159, 160, 161, 162, 168, 174, 187, 188:
			result, code = s.outgoing(id, body)
		default:
			return -1
		}
	default:
		return -5
	}
	if code != 0 {
		return C.int(-code)
	}
	if len(result) > int(capacity) {
		return -6
	}
	copy(unsafe.Slice((*byte)(dest), int(capacity)), result)
	return C.int(len(result))
}

//export MSInputSample
func MSInputSample(index C.int, dest unsafe.Pointer, capacity C.int) (length C.int) {
	defer func() {
		if recover() != nil {
			length = -1
		}
	}()
	wire := inputSample(int(index))
	if len(wire) > int(capacity) {
		return -1
	}
	return C.int(copy(unsafe.Slice((*byte)(dest), int(capacity)), wire))
}

func main() {}
