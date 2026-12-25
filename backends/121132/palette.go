package main

import (
	"bytes"
	"compress/gzip"
	"encoding/binary"
	"encoding/json"
	"fmt"
	"github.com/df-mc/worldupgrader/blockupgrader"
	"github.com/sandertv/gophertunnel/minecraft/nbt"
	"os"
)

type entry struct {
	ID       int32          `nbt:"block_id"`
	NameHash int64          `nbt:"name_hash"`
	Name     string         `nbt:"name"`
	States   map[string]any `nbt:"states"`
	Version  int32          `nbt:"version"`
	Hash     int32          `nbt:"network_id"`
}

func key(e entry) string {
	state := blockupgrader.Upgrade(blockupgrader.BlockState{Name: e.Name, Properties: e.States, Version: e.Version})
	b, err := json.Marshal(state.Properties)
	if err != nil {
		panic(err)
	}
	return state.Name + string(b)
}

func read(version int) []entry {
	f, err := os.Open(fmt.Sprintf("palette%d.nbt", version))
	if err != nil {
		panic(err)
	}
	defer f.Close()
	compressed, err := gzip.NewReader(f)
	if err != nil {
		panic(err)
	}
	defer compressed.Close()
	var root struct {
		Blocks []entry `nbt:"blocks"`
	}
	if err := nbt.NewDecoderWithEncoding(compressed, nbt.BigEndian).Decode(&root); err != nil {
		panic(err)
	}
	if version == 649 {
		hashes, err := os.ReadFile("649.hashes")
		if err != nil || len(hashes) != 4*len(root.Blocks) {
			panic("649 hash count")
		}
		for i := range root.Blocks {
			root.Blocks[i].Hash = int32(binary.LittleEndian.Uint32(hashes[i*4:]))
		}
	}
	return root.Blocks
}

func main() {
	source := read(898)
	if len(source) != 15845 {
		panic("898 palette size")
	}
	for _, version := range []int{622, 630, 649, 662, 671} {
		states := read(version)
		ids := map[string]int32{}
		exact := map[int32]bool{}
		for _, s := range states {
			exact[s.Hash] = true
			// Both legacy snow and fern upgrade to fern. Only the fern variant renders correctly.
			if s.Name != "minecraft:tallgrass" || s.States["tall_grass_type"] != "snow" {
				ids[key(s)] = s.Hash
			}
		}
		air, exists := ids["minecraft:air{}"]
		if !exists {
			panic("missing legacy air")
		}
		var out, visuals bytes.Buffer
		matched, renamed := 0, 0
		for _, s := range source {
			id, ok := ids[key(s)]
			if exact[s.Hash] {
				id = s.Hash
				ok = true
			}
			if !ok {
				// Visual substitutes must never become the inverse mapping for a real plant.
				switch s.Name {
				case "minecraft:leaf_litter":
					id, ok = air, true
				case "minecraft:bush", "minecraft:firefly_bush":
					id, ok = ids["minecraft:fern{}"]
				case "minecraft:short_dry_grass", "minecraft:tall_dry_grass":
					id, ok = ids["minecraft:deadbush{}"]
				case "minecraft:wildflowers":
					s.Name = "minecraft:pink_petals"
					id, ok = ids[key(s)]
				case "minecraft:cactus_flower":
					id, ok = ids["minecraft:dandelion{}"]
				default:
					continue
				}
				if !ok {
					panic(fmt.Sprintf("missing plant substitute for %s on %d", s.Name, version))
				}
				binary.Write(&visuals, binary.LittleEndian, s.Hash)
				binary.Write(&visuals, binary.LittleEndian, id)
				continue
			}
			matched++
			if id != s.Hash {
				renamed++
			}
			binary.Write(&out, binary.LittleEndian, s.Hash)
			binary.Write(&out, binary.LittleEndian, id)
		}
		fmt.Println(version, len(states), matched, renamed)
		if matched < 9500 {
			panic("sparse palette")
		}
		if err := os.WriteFile(fmt.Sprintf("assets/%d.blocks", version), out.Bytes(), 0644); err != nil {
			panic(err)
		}
		if err := os.WriteFile(fmt.Sprintf("assets/%d.visuals", version), visuals.Bytes(), 0644); err != nil {
			panic(err)
		}
	}
}
