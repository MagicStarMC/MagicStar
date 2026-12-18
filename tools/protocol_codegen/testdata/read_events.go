// Write the expected wire bodies with each version's own packet definitions.
package main

import (
	"bytes"
	"fmt"
	"os"
	"reflect"
	"strconv"
	"strings"

	"github.com/go-gl/mathgl/mgl32"
	"github.com/google/uuid"
	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

// Before 898 the empty string is the only representation of no filter.
func setFilter(text *packet.Text, value string) {
	switch field := any(&text.FilteredMessage).(type) {
	case *string:
		*field = value
	case *protocol.Optional[string]:
		*field = protocol.Option(value)
	default:
		panic("unknown filtered text representation")
	}
}

func writeSounds(write func(packet.Packet)) {
	note := packet.LevelSoundEvent{
		SoundType: packet.SoundEventNote, Position: mgl32.Vec3{12.5, -60.75, 0.125},
	}
	if actor := reflect.ValueOf(&note).Elem().FieldByName("EntityUniqueID"); actor.IsValid() {
		actor.SetInt(-1)
	}
	// Generate each target's complete table in its own instrument order.
	instruments := int32(26)
	if protocol.CurrentProtocol < 944 {
		instruments = 22
	}
	for instrument := int32(0); instrument < instruments; instrument++ {
		for pitch := int32(0); pitch <= 24; pitch++ {
			note.ExtraData = instrument<<8 | pitch
			write(&note)
		}
	}
	play := packet.PlaySound{
		SoundName: "random.pop", Position: mgl32.Vec3{-1.5, 0, 2.25}, Volume: 0.75, Pitch: 1.25,
	}
	check(play.ID() == 86 && (&packet.BlockEvent{}).ID() == 26, "positioned sound and block event IDs")
	for _, y := range []int32{-64, -4, -1, 0, 1, 64, 127, 128, 319} {
		play.Position[1] = float32(y) + 0.125
		write(&play)
		controlled := play
		fields := reflect.ValueOf(&controlled).Elem()
		if protocol.CurrentProtocol >= 975 {
			fields.FieldByName("Handle").Set(reflect.ValueOf(protocol.Option(uint64(0x100000001))))
		}
		if protocol.CurrentProtocol >= 2168 {
			fields.FieldByName("LoopCount").SetInt(3)
		}
		if protocol.CurrentProtocol >= 2193 {
			fields.FieldByName("BypassListenerRangeCheck").SetBool(true)
			fields.FieldByName("PlaybackPositionSeconds").Set(reflect.ValueOf(protocol.Option(float32(1.25))))
		}
		write(&controlled)
		if protocol.CurrentProtocol <= 975 || protocol.CurrentProtocol == 2225 {
			write(&packet.BlockEvent{Position: protocol.BlockPos{-2, y, 3}, EventType: 1, EventData: 2})
		}
	}
}

func writeSwings(write func(packet.Packet)) {
	swing := packet.Animate{ActionType: packet.AnimateActionSwingArm}
	check(swing.ID() == 44 && swing.ActionType == 1, "swing action ID")
	fields := reflect.ValueOf(&swing).Elem()
	data := fields.FieldByName("Data")
	source := fields.FieldByName("SwingSource")
	hand := fields.FieldByName("Hand")
	check(data.IsValid() == (protocol.CurrentProtocol >= 859), "swing data layout")
	check(source.IsValid() == (protocol.CurrentProtocol >= 898), "swing source layout")
	check(hand.IsValid() == (protocol.CurrentProtocol >= 2225), "swing hand layout")
	for slot := uint64(0); slot < 2; slot++ {
		if hand.IsValid() {
			hand.SetUint(slot)
		}
		// Zero omits the source. Values 1 through 9 include an explicit "none".
		for origin := uint64(0); origin <= 9; origin++ {
			swing.EntityRuntimeID = 130 + origin
			if data.IsValid() {
				data.SetFloat(float64(origin) * 0.25)
			}
			if source.IsValid() {
				source.SetUint(origin)
			}
			write(&swing)
		}
	}
}

func writeActorUpdates(write func(packet.Packet)) {
	pickup := packet.TakeItemActor{ItemEntityRuntimeID: 0x123456789, TakerEntityRuntimeID: 16385}
	check(pickup.ID() == 17, "pickup packet ID")
	write(&pickup)
	move := packet.MoveActorAbsolute{
		EntityRuntimeID: pickup.ItemEntityRuntimeID,
		Position:        mgl32.Vec3{-12.5, 64.25, 3.75},
		Rotation:        mgl32.Vec3{0, 90, 358.59375},
	}
	check(move.ID() == 18, "absolute movement packet ID")
	for flags := byte(0); flags < 16; flags++ {
		move.Flags = flags
		if protocol.CurrentProtocol <= 975 {
			move.Flags &= packet.MoveFlagOnGround | packet.MoveFlagTeleport
		}
		write(&move)
	}
}

func writeEffects(write func(packet.Packet)) {
	effect := packet.MobEffect{
		EntityRuntimeID: 0x100000082, Amplifier: -2, Particles: true,
		Duration: -1, Tick: 0x10000012c,
	}
	check(effect.ID() == 28 && (&packet.OnScreenTextureAnimation{}).ID() == 130, "effect packet IDs")
	ambient := reflect.ValueOf(&effect).Elem().FieldByName("Ambient")
	check(ambient.IsValid() == (protocol.CurrentProtocol >= 898), "ambient field")
	if ambient.IsValid() {
		ambient.SetBool(true)
	}
	// The field changed from int32 to uint32, with the same four wire bytes for these IDs.
	for _, animation := range []packet.OnScreenTextureAnimation{
		{AnimationType: 28}, {AnimationType: 29}, {AnimationType: 36}, {AnimationType: 37}, {AnimationType: 38},
	} {
		write(&animation)
	}
	for effect.EffectType = 36; effect.EffectType <= 38; effect.EffectType++ {
		for effect.Operation = packet.MobEffectAdd; effect.Operation <= packet.MobEffectRemove; effect.Operation++ {
			write(&effect)
		}
	}
}

func writePlayerNotices(write func(packet.Packet)) {
	check((&packet.SimpleEvent{}).ID() == 64 && (&packet.MultiPlayerSettings{}).ID() == 139 &&
		(&packet.EmoteList{}).ID() == 152, "player notice IDs")
	// The event field is signed in older releases. All shared values fit both types.
	write(&packet.SimpleEvent{EventType: 0})
	write(&packet.SimpleEvent{EventType: 1})
	write(&packet.SimpleEvent{EventType: 2})
	write(&packet.SimpleEvent{EventType: 3})
	for action := int32(0); action <= 2; action++ {
		write(&packet.MultiPlayerSettings{ActionType: action})
	}
	a := uuid.MustParse("01020304-0506-0708-090a-0b0c0d0e0f10")
	b := uuid.MustParse("ff00ff00-1111-2222-3333-444455556666")
	write(&packet.EmoteList{PlayerRuntimeID: 130})
	write(&packet.EmoteList{PlayerRuntimeID: 16385, EmotePieces: []uuid.UUID{a}})
	write(&packet.EmoteList{PlayerRuntimeID: 0x123456789, EmotePieces: []uuid.UUID{b, a, b, b, a, a}})
}

func main() {
	check(len(os.Args) == 26 && os.Args[1] == fmt.Sprint(protocol.CurrentProtocol), "event codec set")
	var fixtures bytes.Buffer
	write := func(pk packet.Packet) {
		var body bytes.Buffer
		pk.Marshal(protocol.NewWriter(&body, 0))
		check(body.Len() > 0 && body.Len() < 256, "fixture size")
		fixtures.WriteByte(byte(body.Len()))
		fixtures.Write(body.Bytes())
	}
	write(&packet.Disconnect{Reason: 14, Message: "leave"})
	write(&packet.Disconnect{Reason: 14, HideDisconnectionScreen: true})
	shield := packet.LevelSoundEvent{
		SoundType: packet.SoundEventShieldBlock, ExtraData: -1,
		Position: [3]float32{10.5, -61, 2.75}, EntityType: "minecraft:player",
	}
	if actor := reflect.ValueOf(&shield).Elem().FieldByName("EntityUniqueID"); actor.IsValid() {
		actor.SetInt(-1)
	}
	write(&shield)
	writeSounds(write)
	writeSwings(write)
	writeActorUpdates(write)
	writeEffects(write)
	if protocol.CurrentProtocol <= 975 || protocol.CurrentProtocol == 2225 {
		writePlayerNotices(write)
		hurt := packet.ActorEvent{EntityRuntimeID: 130, EventType: packet.ActorEventHurt}
		check(hurt.ID() == 27 && hurt.EventType == 2, "Hurt event ID")
		location := reflect.ValueOf(&hurt).Elem().FieldByName("FireAtPosition")
		check(location.IsValid() == (protocol.CurrentProtocol >= 975), "Hurt position layout")
		if location.IsValid() {
			location.Set(reflect.ValueOf(protocol.Option(mgl32.Vec3{-12.5, 64.25, 3.75})))
		}
		for cause := int32(0); cause <= 33; cause++ {
			hurt.EventData = cause
			write(&hurt)
		}
		locks := &packet.UpdateClientInputLocks{}
		check(locks.ID() == 196, "input lock packet ID")
		position := reflect.ValueOf(locks).Elem().FieldByName("Position")
		check(position.IsValid() == (protocol.CurrentProtocol < 944), "input lock position")
		if position.IsValid() {
			position.Set(reflect.ValueOf([3]float32{-1.5, 64, 0.5}))
		}
		// Two shared permissions and nine independent restrictions from 975.
		for restrictions := uint32(0); restrictions < 512; restrictions++ {
			for shared := uint32(0); shared < 4; shared++ {
				locks.Locks = shared << 1
				if protocol.CurrentProtocol >= 975 {
					locks.Locks |= restrictions << 4
				}
				write(locks)
			}
		}
	}
	for kind := byte(0); kind < 12; kind++ {
		notice := packet.Text{
			TextType: kind, NeedsTranslation: true, Message: "message.key",
			SourceName: "Test", Parameters: []string{"A", "测试", "", "B"},
			XUID: "123", PlatformChatID: "platform",
		}
		setFilter(&notice, "替代文本")
		write(&notice)
	}

	for _, arg := range os.Args[2:] {
		sender, err := strconv.Atoi(arg)
		check(err == nil, "invalid event sender")
		chat := packet.Text{
			TextType: packet.TextTypeChat, SourceName: "玩家" + arg,
			Message: strings.Repeat("界", 43) + arg, XUID: arg, PlatformChatID: "test-" + arg,
		}
		write(&chat)
		setFilter(&chat, "过滤后"+arg)
		write(&chat)
		// Named constants are numeric on older codecs and strings on newer ones.
		for index, sound := range []packet.LevelSoundEvent{
			{SoundType: packet.SoundEventItemUseOn},
			{SoundType: packet.SoundEventHit},
			{SoundType: packet.SoundEventStep},
			{SoundType: packet.SoundEventBreak},
			{SoundType: packet.SoundEventPlace},
		} {
			sound.Position = [3]float32{float32(sender) + 0.5, -61, float32(index) - 1.25}
			stone := uint32(0x80310e21)
			sound.ExtraData = int32(stone)
			sound.EntityType = "minecraft:player"
			// Older senders lack the field. Their ingress adapter supplies zero.
			actor := reflect.ValueOf(&sound).Elem().FieldByName("EntityUniqueID")
			check(actor.IsValid() == (protocol.CurrentProtocol >= 786), "sound actor field")
			if actor.IsValid() && sender >= 786 {
				actor.SetInt(-1)
			}
			write(&sound)
		}
	}
	if err := os.WriteFile(os.Args[1]+".events", fixtures.Bytes(), 0600); err != nil {
		panic(err)
	}
}
