package main

import (
	"bytes"
	"encoding/binary"
	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
	"testing"
)

func marshal(p packet.Packet) []byte {
	var b bytes.Buffer
	p.Marshal(protocol.NewWriter(&b, 0))
	return b.Bytes()
}
func TestTaigaVegetation(t *testing.T) {
	const fern, oldFern = 0xbbab0b0a, 0x33dc77e8
	for version, c := range profiles {
		s := session{catalogue: c}
		for native, old := range map[uint32]uint32{
			fern: oldFern, 0xb0816dab: oldFern, 0x13a38845: oldFern, // fern, bush, firefly bush
			0xa88e6325: 0xf2b5e94a, 0x65421c6a: 0x65421c6a, // short grass, sweet berries
		} {
			payload := binary.AppendVarint([]byte{9, 1, 4, 1}, int64(int32(native)))
			want := binary.AppendVarint([]byte{9, 1, 4, 1}, int64(int32(old)))
			if !bytes.Equal(s.terrain(payload, 1), want) {
				t.Fatalf("%d: wrong vegetation for %x", version, native)
			}
		}
		if id, ok := s.restoreBlock(oldFern); !ok || id != fern {
			t.Fatalf("%d: substitute changed fern interaction to %x", version, id)
		}
	}
}

func TestProfiles(t *testing.T) {
	if len(profiles) != 5 {
		t.Fatal("profile count")
	}
	for version, c := range profiles {
		s := session{catalogue: c}
		if len(c.blocks) < 9500 || len(c.items) < 1300 || len(c.actors) == 0 || len(c.biomes) == 0 {
			t.Fatal(version, "catalogue")
		}
		for _, p := range []packet.Packet{
			&packet.ResourcePacksInfo{WorldTemplateVersion: "0.0.0"}, &packet.ResourcePackStack{BaseGameVersion: "*"},
			&packet.StartGame{EntityUniqueID: -5, EntityRuntimeID: 5, BaseGameVersion: "*", WorldName: "Lab", GameVersion: "1.21.132", PropertyData: map[string]any{}, UseBlockNetworkIDHashes: true, GameRules: []protocol.GameRule{{Name: "showcoordinates", Value: true}}},
			&packet.ItemRegistry{}, &packet.InventoryContent{}, &packet.InventorySlot{},
			&packet.LevelChunk{RawPayload: []byte{1, 2, 3}, SubChunkCount: 0xfffffffe, HighestSubChunk: 3},
			&packet.SubChunk{SubChunkEntries: []protocol.SubChunkEntry{{Result: 1, RawPayload: []byte{9, 1, 0, 1, 2}, RenderHeightMapType: 4}, {Result: 6}}},
			&packet.SetActorData{EntityRuntimeID: 5, EntityMetadata: map[uint32]any{0: int64(1 << 35), 7: int16(299), 42: int16(300)}},
			&packet.UpdateAttributes{EntityRuntimeID: 5, Attributes: []protocol.Attribute{{AttributeValue: protocol.AttributeValue{Name: "minecraft:health", Value: 17, Max: 20}, Default: 20}}},
			&packet.AddPlayer{EntityRuntimeID: 7, Username: "Player", EntityMetadata: map[uint32]any{}},
			&packet.AddActor{EntityRuntimeID: 8, EntityType: "minecraft:sheep", EntityMetadata: map[uint32]any{}},
			&packet.UpdateSubChunkBlocks{Blocks: []protocol.BlockChangeEntry{{BlockRuntimeID: 0x14d36468}}},
			&packet.UpdateBlock{NewBlockRuntimeID: 0x14d36468}, &packet.NetworkChunkPublisherUpdate{}, &packet.MovePlayer{},
		} {
			got, code := s.outgoing(p.ID(), marshal(p))
			if code != 0 || len(got) == 0 {
				t.Fatal(version, p.ID(), code)
			}
			c.verify(p.ID(), got)
		}
		for _, id := range []uint32{8, 69, 113, 129, 144, 175} {
			raw := map[uint32][]byte{8: {3, 0, 0}, 69: {8, 8}, 113: {5}, 129: {1}, 175: {0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0}}[id]
			if id == 144 {
				raw = append(make([]byte, 32), 0, 1, 0, 2, 100)
				raw = append(raw, make([]byte, 20)...)
			}
			b, code := s.incoming(id, raw)
			if code != 0 {
				t.Fatal(version, id, code)
			}
			r := bytes.NewBuffer(b)
			nativeClient[id]().Marshal(protocol.NewReader(r, 0, true))
			if r.Len() != 0 {
				t.Fatal(version, id, "trailing bytes")
			}
		}
		if _, code := s.incoming(113, []byte{6}); code == 0 {
			t.Fatal("unbound actor")
		}
		t.Log(version, len(c.items), len(c.blocks))
	}
}
