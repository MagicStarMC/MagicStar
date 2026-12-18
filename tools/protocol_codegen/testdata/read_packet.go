// Decode the server's converted packet bodies with a single historical Go codec.
package main

import (
	"bytes"
	"fmt"
	"os"

	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

func check(condition bool, name string) {
	if !condition {
		panic(fmt.Sprintf("p%d: %s", protocol.CurrentProtocol, name))
	}
}

func readPacket(name string, pk packet.Packet, shieldID int32) []byte {
	body, err := os.ReadFile(fmt.Sprintf("%d.%s", protocol.CurrentProtocol, name))
	if err != nil {
		panic(err)
	}
	reader := bytes.NewBuffer(body)
	// The dialler accepts server registries larger than the inbound client
	// slice limit. Only the locally generated, digest-pinned registry needs it.
	pk.Marshal(protocol.NewReader(reader, shieldID, name != "registry"))
	check(reader.Len() == 0, name+" trailing bytes")
	return body
}

func decode(name string, pk packet.Packet) {
	body := readPacket(name, pk, 0)
	var encoded bytes.Buffer
	pk.Marshal(protocol.NewWriter(&encoded, 0))
	check(bytes.Equal(encoded.Bytes(), body), name+" re-encoding changed")
}
