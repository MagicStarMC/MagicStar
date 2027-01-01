// Inspect native BDS player indexes on stopped world snapshots. Never log identities.
package main

import (
	"encoding/json"
	"fmt"
	"os"
	"reflect"
	"strings"

	"github.com/df-mc/goleveldb/leveldb"
	"github.com/df-mc/goleveldb/leveldb/opt"
	"github.com/df-mc/goleveldb/leveldb/util"
	"github.com/google/uuid"
	"github.com/sandertv/gophertunnel/minecraft/nbt"
)

type index struct {
	MsaID    string `nbt:"MsaId"`
	SelfID   string `nbt:"SelfSignedId"`
	ServerID string `nbt:"ServerId"`
}
type snapshot struct {
	aliases     map[string]index
	inventories map[string]map[string]any
	invalid     int
}

func validID(id string) bool {
	parsed, err := uuid.Parse(id)
	return err == nil && parsed != uuid.Nil && parsed.String() == id
}

func readSnapshot(path string) (snapshot, error) {
	s := snapshot{aliases: map[string]index{}, inventories: map[string]map[string]any{}}
	db, err := leveldb.OpenFile(path, &opt.Options{ReadOnly: true, ErrorIfMissing: true})
	if err != nil {
		return s, err
	}
	defer db.Close()
	it := db.NewIterator(util.BytesPrefix([]byte("player_")), nil)
	defer it.Release()
	for it.Next() {
		key := string(it.Key())
		if strings.HasPrefix(key, "player_server_") {
			var player map[string]any
			if nbt.UnmarshalEncoding(it.Value(), &player, nbt.LittleEndian) != nil {
				s.invalid++
				continue
			}
			if _, ok := player["Inventory"].([]any); ok {
				s.inventories[key] = map[string]any{
					"Inventory": player["Inventory"], "Armor": player["Armor"],
					"Offhand": player["Offhand"], "EnderChestInventory": player["EnderChestInventory"],
				}
			} else {
				s.invalid++
			}
			continue
		}
		id := strings.TrimPrefix(key, "player_")
		if !validID(id) {
			continue
		}
		var a index
		if nbt.UnmarshalEncoding(it.Value(), &a, nbt.LittleEndian) != nil || (a.MsaID != id && a.SelfID != id) ||
			!strings.HasPrefix(a.ServerID, "player_server_") || !validID(strings.TrimPrefix(a.ServerID, "player_server_")) {
			s.invalid++
			continue
		}
		s.aliases[id] = a
	}
	return s, it.Error()
}

// An alias is storage metadata, never proof that a client owns either account.
func (s snapshot) linked(a index) bool {
	return a.MsaID != "" && a.SelfID != "" && a.MsaID != a.SelfID && s.aliases[a.MsaID] == a &&
		s.aliases[a.SelfID] == a && s.inventories[a.ServerID] != nil
}

type report struct {
	LinkedInventorySame, LinkedInventoryDifferent, LinkedMappingChanged    int
	UnreferencedInventories, SelfInventorySame, SelfInventoryDifferent     int
	InventorySameAfterLink, InventoryDifferentAfterLink                    int
	Indexes, Inventories, LinkedPairs, SelfOnly, MissingInventory, Invalid int
	RetainedAfterLink, ChangedAfterLink, UnresolvedAfterLink               int
}

func (s snapshot) audit(before snapshot) report {
	r := report{Indexes: len(s.aliases), Inventories: len(s.inventories), Invalid: s.invalid}
	referenced := make(map[string]bool)
	for id, a := range s.aliases {
		if s.inventories[a.ServerID] == nil {
			r.MissingInventory++
		} else {
			referenced[a.ServerID] = true
		}
		if a.MsaID == "" && a.SelfID == id {
			r.SelfOnly++
		}
		if id == a.MsaID && s.linked(a) {
			r.LinkedPairs++
		}
	}
	r.UnreferencedInventories = r.Inventories - len(referenced)
	for id, old := range before.aliases {
		if old.SelfID != id || before.inventories[old.ServerID] == nil {
			continue
		}
		now, ok := s.aliases[id]
		// A synthetic offline UUID can already be the MsaId. Count each
		// complete pair once without treating it as proof of a new link.
		if old.MsaID != "" {
			if !before.linked(old) {
				continue
			}
			switch {
			case !ok || now != old || !s.linked(now):
				r.LinkedMappingChanged++
			case reflect.DeepEqual(before.inventories[old.ServerID], s.inventories[now.ServerID]):
				r.LinkedInventorySame++
			default:
				r.LinkedInventoryDifferent++
			}
			continue
		}
		if ok && now == old && s.inventories[now.ServerID] != nil {
			if reflect.DeepEqual(before.inventories[old.ServerID], s.inventories[now.ServerID]) {
				r.SelfInventorySame++
			} else {
				r.SelfInventoryDifferent++
			}
			continue
		}
		switch {
		case !ok || now.SelfID != id || !s.linked(now):
			r.UnresolvedAfterLink++
			continue
		case old.ServerID == now.ServerID:
			r.RetainedAfterLink++
		default:
			r.ChangedAfterLink++
		}
		if reflect.DeepEqual(before.inventories[old.ServerID], s.inventories[now.ServerID]) {
			r.InventorySameAfterLink++
		} else {
			r.InventoryDifferentAfterLink++
		}
	}
	return r
}

func main() {
	if len(os.Args) < 2 || len(os.Args) > 3 {
		fmt.Fprintln(os.Stderr, "usage: playerstorage [before-db] after-db")
		os.Exit(2)
	}
	var before, after snapshot
	for _, path := range os.Args[1:] {
		s, err := readSnapshot(path)
		if err != nil {
			fmt.Fprintln(os.Stderr, "cannot read snapshot:", err)
			os.Exit(1)
		}
		before, after = after, s
	}
	if err := json.NewEncoder(os.Stdout).Encode(after.audit(before)); err != nil {
		os.Exit(1)
	}
}
