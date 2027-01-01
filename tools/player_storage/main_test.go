package main

import (
	"github.com/df-mc/goleveldb/leveldb"
	"github.com/google/uuid"
	"github.com/sandertv/gophertunnel/minecraft/nbt"
	"testing"
)

func TestNativeLink(t *testing.T) {
	self, msa := uuid.NewString(), uuid.NewString()
	first, second := "player_server_"+uuid.NewString(), "player_server_"+uuid.NewString()
	snapshotOf := func(a index, other *index, count byte) snapshot {
		dir := t.TempDir()
		db, err := leveldb.OpenFile(dir, nil)
		if err != nil {
			t.Fatal(err)
		}
		put := func(key string, v any) {
			b, err := nbt.MarshalEncoding(v, nbt.LittleEndian)
			if err != nil {
				t.Fatal(err)
			}
			if err = db.Put([]byte(key), b, nil); err != nil {
				t.Fatal(err)
			}
		}
		put("player_"+self, a)
		if other != nil {
			put("player_"+msa, *other)
		}
		put(a.ServerID, map[string]any{"Inventory": []map[string]any{{"Slot": byte(0), "Count": count, "Name": "minecraft:stone"}}})
		if err = db.Close(); err != nil {
			t.Fatal(err)
		}
		s, err := readSnapshot(dir)
		if err != nil || s.invalid != 0 {
			t.Fatal("unexpected invalid fixture", err)
		}
		return s
	}
	old := snapshotOf(index{SelfID: self, ServerID: first}, nil, 3)
	if old.audit(snapshot{}).SelfOnly != 1 {
		t.Fatal("missing self-only record")
	}
	rejoined := snapshotOf(index{SelfID: self, ServerID: first}, nil, 3)
	rejoined.inventories[second] = map[string]any{}
	if r := rejoined.audit(old); r.UnreferencedInventories != 1 || r.SelfInventorySame != 1 || r.LinkedPairs != 0 {
		t.Fatal(r)
	}
	if r := snapshotOf(index{SelfID: self, ServerID: first}, nil, 2).audit(old); r.SelfInventoryDifferent != 1 {
		t.Fatal(r)
	}
	a := index{msa, self, first}
	paired := snapshotOf(a, &a, 3)
	if r := snapshotOf(a, &a, 3).audit(paired); r.LinkedInventorySame != 1 || r.RetainedAfterLink != 0 {
		t.Fatal(r)
	}
	if r := snapshotOf(a, &a, 4).audit(paired); r.LinkedInventoryDifferent != 1 || r.SelfInventoryDifferent != 0 {
		t.Fatal(r)
	}
	if r := old.audit(paired); r.LinkedMappingChanged != 1 || r.UnresolvedAfterLink != 0 {
		t.Fatal(r)
	}
	same := snapshotOf(a, &a, 3).audit(old)
	if same.LinkedPairs != 1 || same.RetainedAfterLink != 1 || same.InventorySameAfterLink != 1 {
		t.Fatal(same)
	}
	b := index{msa, self, second}
	moved := snapshotOf(b, &b, 3).audit(old)
	if moved.ChangedAfterLink != 1 || moved.InventorySameAfterLink != 1 {
		t.Fatal(moved)
	}
	changed := snapshotOf(a, &a, 1).audit(old)
	if changed.InventoryDifferentAfterLink != 1 {
		t.Fatal(changed)
	}
	conflict := snapshotOf(a, &b, 3).audit(old)
	if conflict.LinkedPairs != 0 || conflict.UnresolvedAfterLink != 1 || conflict.MissingInventory != 1 {
		t.Fatal(conflict)
	}
}
