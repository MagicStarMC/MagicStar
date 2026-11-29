package main

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"reflect"
	"testing"

	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

func TestMakeRequestNetworkSettingsExact(t *testing.T) {
	tests := []struct {
		protocol int32
		want     []byte
	}{
		{protocol: 1001, want: []byte{0xc1, 0x01, 0x00, 0x00, 0x03, 0xe9}},
		{protocol: 2168, want: []byte{0xc1, 0x01, 0x00, 0x00, 0x08, 0x78}},
	}
	for _, test := range tests {
		got, err := makeRequestNetworkSettings(test.protocol)
		if err != nil {
			t.Fatal(err)
		}
		if !bytes.Equal(got, test.want) {
			t.Fatalf("protocol %d packet = %x, want %x", test.protocol, got, test.want)
		}
	}
}

func TestParseResponseAcceptedPackets(t *testing.T) {
	for _, payloadSize := range []int{1, 10, 64} {
		settings, err := applicationPacket(packet.IDNetworkSettings, make([]byte, payloadSize), 0, 0)
		if err != nil {
			t.Fatal(err)
		}
		got, err := parseResponse([][]byte{settings})
		if err != nil || got.outcome != "network_settings" || got.playStatus != nil {
			t.Fatalf("network settings payload size %d = %#v, %v", payloadSize, got, err)
		}
	}

	for _, status := range []int32{packet.PlayStatusLoginFailedClient, packet.PlayStatusLoginFailedServer} {
		statusBytes := make([]byte, 4)
		binary.BigEndian.PutUint32(statusBytes, uint32(status))
		playStatus, err := applicationPacket(packet.IDPlayStatus, statusBytes, 0, 0)
		if err != nil {
			t.Fatal(err)
		}
		got, err := parseResponse([][]byte{playStatus})
		if err != nil || got.outcome != "version_mismatch" || got.playStatus == nil || *got.playStatus != status {
			t.Fatalf("play status %d = %#v, %v", status, got, err)
		}
		for _, payloadSize := range []int{1, 1024} {
			disconnect, err := applicationPacket(packet.IDDisconnect, make([]byte, payloadSize), 0, 0)
			if err != nil {
				t.Fatal(err)
			}
			got, err = parseResponse([][]byte{playStatus, disconnect})
			if err != nil || got.outcome != "version_mismatch" || got.playStatus == nil || *got.playStatus != status {
				t.Fatalf("play status %d with disconnect size %d = %#v, %v", status, payloadSize, got, err)
			}
		}
	}
}

func TestParseResponseRejectsInvalidPackets(t *testing.T) {
	validSettings, _ := applicationPacket(packet.IDNetworkSettings, make([]byte, 10), 0, 0)
	wrongStatus := make([]byte, 4)
	binary.BigEndian.PutUint32(wrongStatus, uint32(packet.PlayStatusLoginSuccess))

	tests := []struct {
		name    string
		packets func() [][]byte
	}{
		{name: "no packet", packets: func() [][]byte { return nil }},
		{name: "extra packet", packets: func() [][]byte { return [][]byte{validSettings, validSettings} }},
		{name: "extra after mismatch", packets: func() [][]byte {
			statusBytes := make([]byte, 4)
			binary.BigEndian.PutUint32(statusBytes, uint32(packet.PlayStatusLoginFailedClient))
			playStatus, _ := applicationPacket(packet.IDPlayStatus, statusBytes, 0, 0)
			return [][]byte{playStatus, validSettings}
		}},
		{name: "mismatch then empty disconnect", packets: func() [][]byte {
			statusBytes := make([]byte, 4)
			binary.BigEndian.PutUint32(statusBytes, uint32(packet.PlayStatusLoginFailedClient))
			playStatus, _ := applicationPacket(packet.IDPlayStatus, statusBytes, 0, 0)
			disconnect, _ := applicationPacket(packet.IDDisconnect, nil, 0, 0)
			return [][]byte{playStatus, disconnect}
		}},
		{name: "mismatch then oversized disconnect", packets: func() [][]byte {
			statusBytes := make([]byte, 4)
			binary.BigEndian.PutUint32(statusBytes, uint32(packet.PlayStatusLoginFailedClient))
			playStatus, _ := applicationPacket(packet.IDPlayStatus, statusBytes, 0, 0)
			disconnect, _ := applicationPacket(packet.IDDisconnect, make([]byte, 1025), 0, 0)
			return [][]byte{playStatus, disconnect}
		}},
		{name: "mismatch then sender subclient disconnect", packets: func() [][]byte {
			statusBytes := make([]byte, 4)
			binary.BigEndian.PutUint32(statusBytes, uint32(packet.PlayStatusLoginFailedClient))
			playStatus, _ := applicationPacket(packet.IDPlayStatus, statusBytes, 0, 0)
			disconnect, _ := applicationPacket(packet.IDDisconnect, []byte{1}, 1, 0)
			return [][]byte{playStatus, disconnect}
		}},
		{name: "mismatch then target subclient disconnect", packets: func() [][]byte {
			statusBytes := make([]byte, 4)
			binary.BigEndian.PutUint32(statusBytes, uint32(packet.PlayStatusLoginFailedClient))
			playStatus, _ := applicationPacket(packet.IDPlayStatus, statusBytes, 0, 0)
			disconnect, _ := applicationPacket(packet.IDDisconnect, []byte{1}, 0, 1)
			return [][]byte{playStatus, disconnect}
		}},
		{name: "malformed header", packets: func() [][]byte { return [][]byte{{0x80}} }},
		{name: "network settings empty", packets: packetsFor(packet.IDNetworkSettings, nil, 0, 0)},
		{name: "network settings too long", packets: packetsFor(packet.IDNetworkSettings, make([]byte, 65), 0, 0)},
		{name: "play status short", packets: packetsFor(packet.IDPlayStatus, make([]byte, 3), 0, 0)},
		{name: "play status long", packets: packetsFor(packet.IDPlayStatus, make([]byte, 5), 0, 0)},
		{name: "wrong play status", packets: packetsFor(packet.IDPlayStatus, wrongStatus, 0, 0)},
		{name: "sender subclient", packets: packetsFor(packet.IDNetworkSettings, make([]byte, 10), 1, 0)},
		{name: "target subclient", packets: packetsFor(packet.IDNetworkSettings, make([]byte, 10), 0, 1)},
		{name: "unknown ID", packets: packetsFor(999, nil, 0, 0)},
	}
	for _, test := range tests {
		t.Run(test.name, func(t *testing.T) {
			if _, err := parseResponse(test.packets()); err == nil {
				t.Fatal("parseResponse accepted invalid packets")
			}
		})
	}
}

func TestValidateLoopbackAddress(t *testing.T) {
	valid := []string{"127.0.0.1:19132", "127.10.20.30:1", "[::1]:65535"}
	for _, address := range valid {
		if err := validateLoopbackAddress(address); err != nil {
			t.Errorf("validateLoopbackAddress(%q): %v", address, err)
		}
	}
	invalid := []string{
		"localhost:19132", "192.0.2.1:19132", "[2001:db8::1]:19132", "127.0.0.1:0",
		"127.0.0.1:65536", "127.0.0.1", ":19132", "127.0.0.1:not-a-port",
	}
	for _, address := range invalid {
		if err := validateLoopbackAddress(address); err == nil {
			t.Errorf("validateLoopbackAddress(%q) succeeded", address)
		}
	}
}

func TestParseOptionsBounds(t *testing.T) {
	valid := [][]string{
		{"--protocol", "1", "--timeout", "1s"},
		{"--protocol", "2147483647", "--timeout", "30s"},
	}
	for _, args := range valid {
		if _, err := parseOptions(args); err != nil {
			t.Errorf("parseOptions(%v): %v", args, err)
		}
	}
	invalid := [][]string{
		{"--protocol", "0"}, {"--protocol", "-1"}, {"--protocol", "2147483648"},
		{"--timeout", "999ms"}, {"--timeout", "30s1ms"}, {"argument"},
	}
	for _, args := range invalid {
		if _, err := parseOptions(args); err == nil {
			t.Errorf("parseOptions(%v) succeeded", args)
		}
	}
}

func TestReportJSONAllowlistAndCounters(t *testing.T) {
	status := int32(packet.PlayStatusLoginFailedClient)
	data, err := json.Marshal(report{
		Protocol:                   1001,
		Outcome:                    "version_mismatch",
		PlayStatus:                 &status,
		OutboundApplicationPackets: outboundApplicationPackets,
		LoginPacketsSent:           loginPacketsSent,
	})
	if err != nil {
		t.Fatal(err)
	}
	var fields map[string]any
	if err := json.Unmarshal(data, &fields); err != nil {
		t.Fatal(err)
	}
	wantKeys := []string{"login_packets_sent", "outbound_application_packets", "outcome", "play_status", "protocol"}
	gotKeys := make([]string, 0, len(fields))
	for _, key := range wantKeys {
		if _, ok := fields[key]; ok {
			gotKeys = append(gotKeys, key)
		}
	}
	if !reflect.DeepEqual(gotKeys, wantKeys) || len(fields) != len(wantKeys) {
		t.Fatalf("JSON fields = %v, want exactly %v; JSON: %s", fields, wantKeys, data)
	}
	if fields["outbound_application_packets"] != float64(1) || fields["login_packets_sent"] != float64(0) {
		t.Fatalf("packet counters in JSON = %v", fields)
	}
}

func TestReportOmitsPlayStatusForNetworkSettings(t *testing.T) {
	data, err := json.Marshal(report{
		Protocol:                   2168,
		Outcome:                    "network_settings",
		OutboundApplicationPackets: 1,
	})
	if err != nil {
		t.Fatal(err)
	}
	var fields map[string]any
	if err := json.Unmarshal(data, &fields); err != nil {
		t.Fatal(err)
	}
	if _, ok := fields["play_status"]; ok {
		t.Fatalf("play_status present in JSON: %s", data)
	}
}

func TestSelfTest(t *testing.T) {
	if err := selfTest(); err != nil {
		t.Fatal(err)
	}
}

func packetsFor(id uint32, payload []byte, sender, target byte) func() [][]byte {
	return func() [][]byte {
		encoded, err := applicationPacket(id, payload, sender, target)
		if err != nil {
			panic(err)
		}
		return [][]byte{encoded}
	}
}

func applicationPacket(id uint32, payload []byte, sender, target byte) ([]byte, error) {
	var encoded bytes.Buffer
	header := packet.Header{PacketID: id, SenderSubClient: sender, TargetSubClient: target}
	if err := header.Write(&encoded); err != nil {
		return nil, err
	}
	_, _ = encoded.Write(payload)
	return encoded.Bytes(), nil
}
