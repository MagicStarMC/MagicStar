// Decode the server's converted world bodies with a single historical Go codec.
package main

import (
	"fmt"
	"os"
	"reflect"

	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

func main() {
	check(len(os.Args) == 2 && os.Args[1] == fmt.Sprint(protocol.CurrentProtocol), "wrong codec selected")
	decode("info", &packet.ResourcePacksInfo{})
	decode("stack", &packet.ResourcePackStack{})
	var start packet.StartGame
	decode("start", &start)
	check(start.WorldName == "name" && start.LevelID == "level" && start.WorldSpawn[1] == -64 &&
		start.UseBlockNetworkIDHashes, "world identity or spawn")
	var registry packet.Packet = &start
	if protocol.CurrentProtocol >= 776 {
		registry = packet.NewServerPool()[162]()
		decode("items", registry)
	}
	// Items moved between structures in 776. Neither codec declares both fields.
	items := reflect.ValueOf(registry).Elem().FieldByName("Items").Interface().([]protocol.ItemEntry)
	check(len(items) == 1 && items[0].Name == "minecraft:stone" && items[0].RuntimeID == -10 &&
		items[0].ComponentBased, "item table")
	decode("biome", &packet.BiomeDefinitionList{})
	for _, name := range []string{"camera", "camera-unbound"} {
		var camera packet.CameraInstruction
		decode(name, &camera)
		set, haveSet := camera.Set.Value()
		check(haveSet == (name == "camera" && protocol.CurrentProtocol != 712), "camera preset availability")
		if haveSet {
			def, ok := set.Default.Value()
			check(set.Preset == 1 && ok && def, "camera preset index or default")
		}
		clear, ok := camera.Clear.Value()
		check(ok && !clear, "camera clear flag")
		fade, ok := camera.Fade.Value()
		timing, haveTiming := fade.TimeData.Value()
		colour, haveColour := fade.Colour.Value()
		check(ok && haveTiming && timing.FadeOutDuration == 3 && haveColour &&
			colour.R == 255 && colour.G == 0 && colour.B == 0, "camera fade")
		if protocol.CurrentProtocol >= 712 {
			target := cameraField(camera, "Target")
			check(target.FieldByName("EntityUniqueID").Int() == 42, "camera target")
		}
		if protocol.CurrentProtocol >= 827 {
			fov := cameraField(camera, "FieldOfView")
			check(fov.FieldByName("FieldOfView").Float() == 90, "camera FOV")
		}
		if protocol.CurrentProtocol >= 859 {
			spline := cameraField(camera, "Spline")
			check(spline.FieldByName("ProgressKeyFrames").Len() == 1 &&
				spline.FieldByName("RotationOptions").Len() == 1 &&
				cameraField(camera, "AttachToEntity").Int() == -42 &&
				!cameraField(camera, "DetachFromEntity").Bool(), "camera spline or attachment")
		}
	}

	var list, remove, rejoin packet.PlayerList
	var actor packet.AddPlayer
	decode("list", &list)
	decode("player", &actor)
	var damage packet.PlayerArmourDamage
	decode("damage", &damage)
	if protocol.CurrentProtocol < 844 {
		fields := reflect.ValueOf(damage)
		check(fields.FieldByName("HelmetDamage").Int() == 128 && fields.FieldByName("BootsDamage").Int() == -1,
			"armor mask order")
		if protocol.CurrentProtocol > 686 {
			check(fields.FieldByName("BodyDamage").Int() == 2, "body armor damage")
		}
	} else {
		list := reflect.ValueOf(damage).FieldByName("List")
		check(list.Len() == 3, "armor list size")
		for i, slot := range []int{3, 0, 4} {
			entry := list.Index(i)
			check(fmt.Sprint(entry.FieldByName("ArmourSlot").Interface()) == fmt.Sprint(slot) &&
				entry.FieldByName("Damage").Int() == []int64{-1, 128, 2}[i], "armor list entry")
		}
	}
	server := packet.NewServerPool()
	for _, id := range []uint32{38, 74, 75, 87, 88, 100, 103, 104, 106, 107, 118, 164, 176, 179, 186, 308, 310, 325, 326} {
		if (id == 310 && protocol.CurrentProtocol < 686) || (id == 325 && protocol.CurrentProtocol < 859) ||
			(id == 326 && protocol.CurrentProtocol < 800) {
			continue
		}
		check(server[id] != nil, fmt.Sprintf("missing server packet %d", id))
		decode(fmt.Sprint(id), server[id]())
	}
	for _, name := range []string{"visible", "plain", "hidden"} {
		var dc packet.Disconnect
		decode(name, &dc)
		check(dc.Reason == 53 && dc.HideDisconnectionScreen == (name == "hidden"), "disconnect reason or visibility")
		message, filtered := "", ""
		switch name {
		case "visible":
			message = "ok"
			if protocol.CurrentProtocol >= 712 {
				message, filtered = "bad", "ok"
			}
		case "plain":
			message = "bye"
		}
		check(dc.Message == message, "disconnect message")
		field := reflect.ValueOf(dc).FieldByName("FilteredMessage")
		check(field.IsValid() == (protocol.CurrentProtocol >= 712) &&
			(!field.IsValid() || field.String() == filtered), "filtered disconnect message")
	}
	var emote packet.Emote
	decode("emote", &emote)
	check(emote.ID() == 138 && emote.EntityRuntimeID == 130 && emote.EmoteID == "wave" &&
		emote.XUID == "123" && emote.PlatformID == "pc" && emote.Flags == 3, "emote routing or fields")
	duration := reflect.ValueOf(emote).FieldByName("EmoteLength")
	check(duration.IsValid() == (protocol.CurrentProtocol >= 729) &&
		(!duration.IsValid() || duration.Uint() == 300), "emote duration")
	decode("remove", &remove)
	decode("rejoin", &rejoin)
	check(list.ActionType == 0 && len(list.Entries) == 2, "initial roster")
	visitor, host := list.Entries[0], list.Entries[1]
	check(visitor.UUID != host.UUID && visitor.BuildPlatform == 7 && host.BuildPlatform == 8 &&
		host.Username == "host", "distinct players and platforms")
	check(actor.UUID == visitor.UUID && actor.Username == visitor.Username && actor.EntityRuntimeID == 128 &&
		actor.AbilityData.EntityUniqueID == visitor.EntityUniqueID && actor.BuildPlatform == visitor.BuildPlatform,
		"actor and roster disagree")
	check(remove.ActionType == 1 && len(remove.Entries) == 1 && remove.Entries[0].UUID == visitor.UUID,
		"wrong player removed")
	check(rejoin.ActionType == 0 && len(rejoin.Entries) == 1 && reflect.DeepEqual(rejoin.Entries[0], visitor),
		"returning player changed")
	fmt.Printf("p%d world, roster and camera OK\n", protocol.CurrentProtocol)
}

// The earliest 1.21 codecs do not declare these optional fields at all.
func cameraField(camera packet.CameraInstruction, name string) reflect.Value {
	field := reflect.ValueOf(camera).FieldByName(name)
	check(field.IsValid(), name+" field")
	values := field.MethodByName("Value").Call(nil)
	check(values[1].Bool(), name+" presence")
	return values[0]
}
