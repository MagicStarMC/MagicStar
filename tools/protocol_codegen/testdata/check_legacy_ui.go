// Compile once per endpoint. The 924 codec has no data store or form reply packets.
package main

import (
	"bytes"
	"fmt"
	"os"
	"reflect"
	"strconv"
	"strings"

	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

const screenID = "magicstar:菜单"

var notifications = map[string]packet.Packet{
	"show":      &packet.ClientBoundDataDrivenUIShowScreen{ScreenID: screenID},
	"close-all": packet.NewServerPool()[334](),
	"reload":    &packet.ClientBoundDataDrivenUIReload{},
	"texture": &packet.ClientBoundTextureShift{
		ActionID: packet.TextureShiftActionSync, CollectionName: "season",
		FromStep: "spring", ToStep: "summer", AllSteps: []string{"spring", "summer", "autumn", "winter"},
		CurrentLengthTicks: 1<<32 + 129, TotalLengthTicks: 1<<51 + 17, Enabled: true,
	},
}

var requests = map[string]packet.Packet{}

func encode(pk packet.Packet) []byte {
	var buf bytes.Buffer
	pk.Marshal(protocol.NewWriter(&buf, 0))
	return buf.Bytes()
}

func decode(route string, expected map[string]packet.Packet, pool packet.Pool) {
	for name, want := range expected {
		path := route + "." + name
		body, err := os.ReadFile(path)
		if err != nil {
			panic(err)
		}
		got := pool[want.ID()]()
		reader := bytes.NewBuffer(body)
		got.Marshal(protocol.NewReader(reader, 0, true))
		if reader.Len() != 0 || !reflect.DeepEqual(got, want) || !bytes.Equal(encode(got), body) {
			panic(fmt.Sprintf("%s #%d: remaining=%d got=%#v want=%#v", path, want.ID(), reader.Len(), got, want))
		}
	}
	fmt.Printf("%s  %d packet bodies decoded, compared and re-encoded\n", route, len(expected))
}

func main() {
	version := strconv.Itoa(protocol.CurrentProtocol)
	if os.Args[2] != version {
		panic("wrong codec for " + os.Args[2] + ": " + version)
	}
	switch os.Args[1] {
	case "encode":
		samples := requests
		if protocol.CurrentProtocol == 2225 {
			samples = notifications
		}
		for name, pk := range samples {
			if err := os.WriteFile(version+"."+name, encode(pk), 0600); err != nil {
				panic(err)
			}
		}
	case "decode":
		if protocol.CurrentProtocol == 2225 {
			for _, sender := range []string{"944", "975", "1001"} {
				valid := make(map[string]packet.Packet)
				for name, request := range requests {
					if sender == "1001" || !strings.HasPrefix(name, "update-") {
						valid[name] = request
					}
				}
				decode(sender+"-to-2225", valid, packet.NewClientPool())
			}
		} else {
			// These Go releases encode fixed-width tags in both directions.
			// The retail data store uses VarUInt tags. Do not count this as a Go round trip.
			if protocol.CurrentProtocol == 944 || protocol.CurrentProtocol == 975 {
				delete(notifications, "store")
			}
			decode("2225-to-"+version, notifications, packet.NewServerPool())
		}
	default:
		panic("unknown operation")
	}
}
