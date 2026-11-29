// f001-probe exercises the RakNet request-settings boundary without logging
// authentication chains or other client identity payloads.
package main

import (
	"encoding/binary"
	"encoding/json"
	"flag"
	"fmt"
	"log/slog"
	"net"
	"os"
	"sync/atomic"
	"time"

	"github.com/sandertv/gophertunnel/minecraft"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

const (
	observedRequestNetworkSettings uint32 = 1 << iota
	observedNetworkSettings
	observedLogin
	observedPlayStatus
)

type probeProtocol struct {
	minecraft.Protocol
	id      int32
	version string
}

func (p probeProtocol) ID() int32   { return p.id }
func (p probeProtocol) Ver() string { return p.version }

type report struct {
	Address                string   `json:"address"`
	Protocol               int32    `json:"protocol"`
	Outcome                string   `json:"outcome"`
	Stage                  string   `json:"stage"`
	Observed               []string `json:"observed_packets"`
	PlayStatus             *int32   `json:"play_status,omitempty"`
	VersionRejectConfirmed bool     `json:"version_reject_confirmed"`
	Error                  string   `json:"error,omitempty"`
	Elapsed                int64    `json:"elapsed_ms"`
}

type playStatusObservation struct {
	status int32
	valid  bool
}

func decodePlayStatus(payload []byte) (int32, bool) {
	if len(payload) != 4 {
		return 0, false
	}
	return int32(binary.BigEndian.Uint32(payload)), true
}

func expectedVersionReject(bits uint32, accepted bool, status *playStatusObservation) bool {
	if accepted || bits&observedRequestNetworkSettings == 0 || bits&observedLogin != 0 || status == nil || !status.valid {
		return false
	}
	return status.status == packet.PlayStatusLoginFailedClient || status.status == packet.PlayStatusLoginFailedServer
}

func classify(bits uint32, accepted bool, status *playStatusObservation) (string, string, []string) {
	observed := make([]string, 0, 4)
	if bits&observedRequestNetworkSettings != 0 {
		observed = append(observed, "request_network_settings")
	}
	if bits&observedNetworkSettings != 0 {
		observed = append(observed, "network_settings")
	}
	if bits&observedLogin != 0 {
		observed = append(observed, "login")
	}
	if bits&observedPlayStatus != 0 {
		observed = append(observed, "play_status")
	}

	if accepted {
		return "accepted", "connected", observed
	}
	if bits&observedPlayStatus != 0 {
		if status == nil || !status.valid {
			return "malformed_play_status", "play_status", observed
		}
		if status.status == packet.PlayStatusLoginFailedClient || status.status == packet.PlayStatusLoginFailedServer {
			return "version_rejected", "play_status", observed
		}
		return "unexpected_play_status", "play_status", observed
	}
	if bits&observedLogin != 0 {
		return "login_failed", "login", observed
	}
	if bits&observedNetworkSettings != 0 {
		return "login_not_sent", "network_settings", observed
	}
	if bits&observedRequestNetworkSettings != 0 {
		return "version_rejected_or_closed", "request_network_settings", observed
	}
	return "transport_failed", "raknet", observed
}

func main() {
	address := flag.String("address", "127.0.0.1:19152", "RakNet server address")
	protocolID := flag.Int("protocol", 975, "client protocol to advertise")
	timeout := flag.Duration("timeout", 8*time.Second, "dial timeout")
	expectReject := flag.Bool("expect-reject", false, "return failure if the server accepts the connection")
	flag.Parse()

	started := time.Now()
	result := report{Address: *address, Protocol: int32(*protocolID)}
	var observed atomic.Uint32
	var playStatus atomic.Pointer[playStatusObservation]
	client := minecraft.Dialer{
		ErrorLog: slog.New(slog.NewTextHandler(os.Stderr, &slog.HandlerOptions{Level: slog.LevelError})),
		PacketFunc: func(header packet.Header, payload []byte, _, _ net.Addr) {
			switch header.PacketID {
			case packet.IDRequestNetworkSettings:
				observed.Or(observedRequestNetworkSettings)
			case packet.IDNetworkSettings:
				observed.Or(observedNetworkSettings)
			case packet.IDLogin:
				observed.Or(observedLogin)
			case packet.IDPlayStatus:
				status, valid := decodePlayStatus(payload)
				playStatus.CompareAndSwap(nil, &playStatusObservation{status: status, valid: valid})
				observed.Or(observedPlayStatus)
			}
		},
		Protocol: probeProtocol{
			Protocol: minecraft.DefaultProtocol,
			id:       int32(*protocolID),
			version:  fmt.Sprintf("probe-%d", *protocolID),
		},
	}
	conn, err := client.DialTimeout("raknet", *address, *timeout)
	result.Elapsed = time.Since(started).Milliseconds()
	bits := observed.Load()
	status := playStatus.Load()
	result.Outcome, result.Stage, result.Observed = classify(bits, err == nil, status)
	if status != nil && status.valid {
		result.PlayStatus = &status.status
	}
	result.VersionRejectConfirmed = expectedVersionReject(bits, err == nil, status)
	if err != nil {
		result.Error = err.Error()
	} else {
		_ = conn.Close()
	}

	if encodeErr := json.NewEncoder(os.Stdout).Encode(result); encodeErr != nil {
		os.Exit(2)
	}
	if *expectReject && !result.VersionRejectConfirmed {
		os.Exit(1)
	}
}
