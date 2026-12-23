package main

import (
	"bytes"
	"compress/flate"
	"encoding/binary"
	"flag"
	"fmt"
	"slices"
	"testing"
	"time"

	"github.com/sandertv/go-raknet"
)

var probeLab = flag.Bool("probe-lab", false, "request settings from the isolated local server")
var probeBatch = flag.Bool("probe-cache-batch", false, "send cache status before login and expect the lab to close the connection")
var probeEmptyLogin = flag.Bool("probe-empty-login", false, "send an empty certificate chain to the isolated 1.20 lab and expect rejection")
var probePort = flag.Int("probe-port", 19132, "shared IPv4 port of the isolated local server")
var probeIdle = flag.Bool("probe-idle", false, "wait for the local server to release a settings-only peer")
var probeProtocol = flag.Int("probe-protocol", 2225, "Bedrock protocol for the local RakNet settings request")
var probePairs = flag.Bool("probe-pairs", false, "exercise all ordered pairs of local RakNet settings exchanges")
var probeOnline = flag.Int("probe-online", -1, "expected active BDS players in the local RakNet server list")
var probeCapacity = flag.Int("probe-capacity", 2, "expected BDS player capacity")
var probeName = flag.String("probe-name", "", "expected BDS server name")
var probeWorld = flag.String("probe-world", "", "expected BDS world name")
var probeMode = flag.String("probe-mode", "", "expected BDS game mode")

// Before compression negotiation the batch has one primary-client packet,
// ID 143, with the ten-byte body accepted by PreviewStartup.h for P2225.
func validSettingsReply(frame []byte) bool {
	if len(frame) != 14 || !bytes.Equal(frame[:4], []byte{0xfe, 12, 0x8f, 1}) || frame[8] > 1 {
		return false
	}
	algorithm := binary.LittleEndian.Uint16(frame[6:])
	return algorithm <= 1 || algorithm == 0xffff
}

func TestSettingsReply(t *testing.T) {
	frame := []byte{0xfe, 12, 0x8f, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0}
	for _, algorithm := range []uint16{0, 1, 0xffff} {
		binary.LittleEndian.PutUint16(frame[6:], algorithm)
		if !validSettingsReply(frame) {
			t.Fatalf("rejected algorithm %d", algorithm)
		}
	}
	for i := range frame {
		if validSettingsReply(frame[:i]) {
			t.Fatalf("accepted prefix of length %d", i)
		}
	}
	for _, bad := range [][]byte{append(bytes.Clone(frame), 0), append([]byte{0xfe}, frame...), frame[1:]} {
		if validSettingsReply(bad) {
			t.Fatal("accepted malformed envelope")
		}
	}
	for index, value := range map[int]byte{0: 0, 1: 11, 2: 0x90, 3: 9, 6: 2, 8: 2} {
		bad := bytes.Clone(frame)
		bad[index] = value
		if validSettingsReply(bad) {
			t.Fatalf("accepted invalid byte at %d", index)
		}
	}
}

func labAddress(t *testing.T) string {
	t.Helper()
	if *probePort < 1 || *probePort > 65535 {
		t.Fatal("invalid lab port")
	}
	return fmt.Sprintf("127.0.0.1:%d", *probePort)
}

func TestLabOnline(t *testing.T) {
	if !*probeLab || *probeOnline == -1 {
		t.Skip("requires an isolated server and the expected BDS roster size")
	}
	if *probeOnline < 0 || *probeCapacity < 1 {
		t.Fatal("invalid BDS roster")
	}
	pong, err := raknet.PingTimeout(labAddress(t), 3*time.Second)
	if err != nil {
		t.Fatal(err)
	}
	fields := bytes.Split(pong, []byte(";"))
	if len(fields) < 12 || len(fields[1]) == 0 || string(fields[4]) != fmt.Sprint(*probeOnline) ||
		string(fields[5]) != fmt.Sprint(*probeCapacity) {
		t.Fatalf("expected %d/%d active BDS players", *probeOnline, *probeCapacity)
	}
	for index, want := range map[int]string{1: *probeName, 7: *probeWorld, 8: *probeMode, 9: "1"} {
		if want != "" && string(fields[index]) != want {
			t.Fatalf("RakNet list field %d differs from BDS", index)
		}
	}
	if string(fields[10]) != fmt.Sprint(*probePort) || string(fields[11]) != fmt.Sprint(*probePort) {
		t.Fatal("RakNet discovery advertised another port")
	}
	t.Logf("RakNet server list reports %d/%d players", *probeOnline, *probeCapacity)
}

func TestLabSettings(t *testing.T) {
	if !*probeLab {
		t.Skip("requires an explicitly selected running isolation lab")
	}
	if *probeProtocol < 0 || *probeProtocol > 0xffff || (!isExperimental120(uint16(*probeProtocol)) && !slices.Contains(supportedProtocols[:], uint16(*probeProtocol))) {
		t.Fatal("unsupported RakNet protocol")
	}
	if (*probeBatch || *probeEmptyLogin) && !isExperimental120(uint16(*probeProtocol)) {
		t.Fatal("post-settings probes require a 1.20 loopback protocol")
	}
	if *probeBatch && *probeEmptyLogin {
		t.Fatal("select only one post-settings probe")
	}
	probeSettings(t, uint16(*probeProtocol))
}

func TestLab120SettingsTimeout(t *testing.T) {
	if !*probeLab || !*probeIdle || *probeProtocol < 0 || *probeProtocol > 0xffff || !isExperimental120(uint16(*probeProtocol)) {
		t.Skip("requires a 1.20 loopback protocol and the isolated lab")
	}
	if *probeBatch || *probeEmptyLogin {
		t.Fatal("idle probes must stop after NetworkSettings")
	}
	protocol := uint16(*probeProtocol)
	idle := probeSettings(t, protocol)
	start := time.Now()
	time.Sleep(7 * time.Second)
	other := probeSettings(t, 685)
	select {
	case <-idle.Context().Done():
		if elapsed := time.Since(start); elapsed < 9500*time.Millisecond {
			t.Fatalf("early disconnect after %v", elapsed)
		} else {
			t.Logf("%d settings-only peer closed after %v", protocol, elapsed)
		}
	case <-time.After(8 * time.Second):
		t.Fatal("1.20 peer still live at 15s")
	}
	probeSettings(t, protocol)
	if other.Context().Err() != nil {
		t.Fatal("timeout or slot reuse closed the other protocol")
	}
}

func TestLabSettingsTimeout(t *testing.T) {
	if !*probeLab || !*probeIdle {
		t.Skip("requires the isolated lab and a minute of exclusive access")
	}
	idle := probeSettings(t, 685)
	start := time.Now()
	time.Sleep(45 * time.Second)
	other := probeSettings(t, 2225)
	select {
	case <-idle.Context().Done():
		if elapsed := time.Since(start); elapsed < 55*time.Second {
			t.Fatalf("early disconnect after %v", elapsed)
		} else {
			t.Logf("settings-only peer closed after %v", elapsed)
		}
	case <-time.After(25 * time.Second):
		t.Fatal("settings-only peer retained")
	}
	if other.Context().Err() != nil {
		t.Fatal("timeout closed the later peer")
	}
	probeSettings(t, 686)
	if other.Context().Err() != nil {
		t.Fatal("slot reuse closed the later peer")
	}
}

// Run during a retail session. Each subtest waits for its own shutdown so
// there is never more than one probe occupying the remaining player slot.
func TestLabCoexistence(t *testing.T) {
	if !*probeLab {
		t.Skip("requires an isolated server with every RakNet adapter enabled")
	}
	for _, protocol := range supportedProtocols {
		if !t.Run(fmt.Sprint(protocol), func(t *testing.T) {
			probeSettings(t, protocol)
		}) {
			t.FailNow()
		}
	}
}

func TestLabPairs(t *testing.T) {
	if !*probeLab || !*probePairs {
		t.Skip("requires an isolated server with every RakNet adapter enabled")
	}
	for _, first := range supportedProtocols {
		for _, second := range supportedProtocols {
			if !t.Run(fmt.Sprintf("%d_%d", first, second), func(t *testing.T) {
				left := probeSettings(t, first)
				right := probeSettings(t, second)
				if left.Context().Err() != nil || right.Context().Err() != nil {
					t.Fatal("lost a transport during overlapping settings")
				}
			}) {
				t.FailNow()
			}
		}
	}
}

func probeSettings(t *testing.T, protocol uint16) *raknet.Conn {
	t.Helper()
	return probeSettingsWithDialer(t, protocol, raknet.Dialer{})
}

func probeSettingsWithDialer(t *testing.T, protocol uint16, dialer raknet.Dialer) *raknet.Conn {
	t.Helper()
	c, err := dialer.DialTimeout(labAddress(t), 4*time.Second)
	if err != nil {
		t.Fatal(err)
	}
	// Close only schedules the disconnect. Exiting before the writer sends
	// it would leave the server waiting for a transport timeout on each run.
	t.Cleanup(func() {
		c.Close()
		select {
		case <-c.Context().Done():
		case <-time.After(6 * time.Second):
			t.Error("RakNet shutdown timed out")
		}
	})
	request := []byte{0xfe, 6, 0xc1, 1, 0, 0, 8, 0xb1}
	binary.BigEndian.PutUint32(request[4:], uint32(protocol))
	if n, err := c.Write(request); err != nil || n != len(request) {
		t.Fatalf("settings write failed (n=%d, err=%v)", n, err)
	}
	// The pinned RakNet version does not implement SetReadDeadline.
	reply := make(chan []byte, 1)
	go func() {
		frame, _ := c.ReadPacket()
		reply <- frame
	}()
	select {
	case frame := <-reply:
		if !validSettingsReply(frame) {
			t.Fatalf("expected primary %d NetworkSettings, received %d bytes", protocol, len(frame))
		}
		emptyLogin := *probeEmptyLogin && t.Name() == "TestLabSettings" && isExperimental120(protocol)
		if emptyLogin {
			t.Logf("%d NetworkSettings received; testing empty Login rejection", protocol)
		} else {
			t.Logf("%d NetworkSettings received; no Login sent", protocol)
		}
		if (*probeBatch || emptyLogin) && isExperimental120(protocol) {
			if binary.LittleEndian.Uint16(frame[6:]) != 0 {
				t.Fatal("post-settings probe requires a DEFLATE lab")
			}
			packet := []byte{0x81, 1, 0} // #129 before Login must be rejected.
			if emptyLogin {
				// Fixed literals only. No player identity, credentials or signed data.
				const chain = `{"chain":[]}`
				request := binary.LittleEndian.AppendUint32(nil, uint32(len(chain)))
				request = append(request, chain...)
				request = binary.LittleEndian.AppendUint32(request, 1)
				request = append(request, 'x')
				packet = binary.BigEndian.AppendUint32([]byte{1}, uint32(protocol))
				packet = binary.AppendUvarint(packet, uint64(len(request)))
				packet = append(packet, request...)
			}
			var batch bytes.Buffer
			batch.WriteByte(0xfe)
			if protocol != 622 && protocol != 630 {
				batch.WriteByte(0)
			}
			writer, err := flate.NewWriter(&batch, flate.DefaultCompression)
			if err != nil {
				t.Fatal(err)
			}
			if _, err = writer.Write(append(binary.AppendUvarint(nil, uint64(len(packet))), packet...)); err != nil {
				t.Fatal(err)
			}
			if err = writer.Close(); err != nil {
				t.Fatal(err)
			}
			if _, err = c.Write(batch.Bytes()); err != nil {
				t.Fatal(err)
			}
			select {
			case <-c.Context().Done():
				t.Logf("%d peer closed, verify packet and rejection stage on server", protocol)
			case <-time.After(8 * time.Second):
				t.Fatal("pre-login probe was not closed")
			}
		}
	case <-time.After(5 * time.Second):
		t.Fatal("timed out waiting for NetworkSettings")
	}
	return c
}
