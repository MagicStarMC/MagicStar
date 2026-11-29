package main

import (
	"bytes"
	"context"
	"encoding/binary"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"math"
	"net"
	"os"
	"strconv"
	"time"

	"github.com/sandertv/go-raknet"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

const (
	defaultAddress  = "127.0.0.1:19132"
	defaultProtocol = int64(1001)
	defaultTimeout  = 8 * time.Second

	outboundApplicationPackets = 1
	loginPacketsSent           = 0
)

var (
	errInvalidArguments    = errors.New("invalid_arguments")
	errProbeFailed         = errors.New("probe_failed")
	errResponsePacketCount = errors.New("response_packet_count")
	errResponseHeader      = errors.New("response_header")
	errResponseSubclient   = errors.New("response_subclient")
	errNetworkSettingsSize = errors.New("network_settings_size")
	errPlayStatusSize      = errors.New("play_status_size")
	errPlayStatusValue     = errors.New("play_status_value")
	errExtraAfterMismatch  = errors.New("extra_after_mismatch")
	errUnexpectedPacket    = errors.New("unexpected_packet")
)

type options struct {
	address  string
	protocol int32
	timeout  time.Duration
	selfTest bool
}

type report struct {
	Protocol                   int32  `json:"protocol"`
	Outcome                    string `json:"outcome"`
	PlayStatus                 *int32 `json:"play_status,omitempty"`
	OutboundApplicationPackets int    `json:"outbound_application_packets"`
	LoginPacketsSent           int    `json:"login_packets_sent"`
}

type response struct {
	outcome    string
	playStatus *int32
}

func main() {
	os.Exit(run(os.Args[1:], os.Stdout, os.Stderr))
}

func run(args []string, stdout, stderr io.Writer) int {
	opts, err := parseOptions(args)
	if err != nil {
		_, _ = fmt.Fprintln(stderr, errInvalidArguments)
		return 1
	}
	if opts.selfTest {
		if err := selfTest(); err != nil {
			_, _ = fmt.Fprintln(stderr, errProbeFailed)
			return 1
		}
		_, _ = fmt.Fprintln(stdout, "self-test ok")
		return 0
	}

	result, err := probe(opts)
	if err != nil {
		_, _ = fmt.Fprintln(stderr, err)
		return 1
	}
	if err := json.NewEncoder(stdout).Encode(result); err != nil {
		_, _ = fmt.Fprintln(stderr, errProbeFailed)
		return 1
	}
	return 0
}

func parseOptions(args []string) (options, error) {
	fs := flag.NewFlagSet("assetcheck", flag.ContinueOnError)
	fs.SetOutput(io.Discard)
	address := fs.String("address", defaultAddress, "RakNet server address")
	protocol := fs.Int64("protocol", defaultProtocol, "client protocol version")
	timeout := fs.Duration("timeout", defaultTimeout, "probe timeout")
	selfTest := fs.Bool("self-test", false, "run offline invariants")
	if err := fs.Parse(args); err != nil || fs.NArg() != 0 {
		return options{}, errInvalidArguments
	}
	if err := validateLoopbackAddress(*address); err != nil {
		return options{}, errInvalidArguments
	}
	if *protocol <= 0 || *protocol > math.MaxInt32 {
		return options{}, errInvalidArguments
	}
	if *timeout < time.Second || *timeout > 30*time.Second {
		return options{}, errInvalidArguments
	}
	return options{address: *address, protocol: int32(*protocol), timeout: *timeout, selfTest: *selfTest}, nil
}

func validateLoopbackAddress(address string) error {
	host, portText, err := net.SplitHostPort(address)
	if err != nil {
		return errInvalidArguments
	}
	ip := net.ParseIP(host)
	if ip == nil || !ip.IsLoopback() {
		return errInvalidArguments
	}
	port, err := strconv.Atoi(portText)
	if err != nil || port < 1 || port > 65535 {
		return errInvalidArguments
	}
	return nil
}

func makeRequestNetworkSettings(protocol int32) ([]byte, error) {
	var payload bytes.Buffer
	header := packet.Header{PacketID: packet.IDRequestNetworkSettings}
	if err := header.Write(&payload); err != nil {
		return nil, err
	}
	var protocolBytes [4]byte
	binary.BigEndian.PutUint32(protocolBytes[:], uint32(protocol))
	_, _ = payload.Write(protocolBytes[:])
	return payload.Bytes(), nil
}

func parseResponse(packets [][]byte) (response, error) {
	if len(packets) > 1 {
		first, err := parseApplicationResponse(packets[0])
		if err == nil && first.outcome == "version_mismatch" {
			if len(packets) == 2 && isDisconnectPacket(packets[1]) {
				return first, nil
			}
			return response{}, errExtraAfterMismatch
		}
		return response{}, errResponsePacketCount
	}
	if len(packets) == 0 {
		return response{}, errResponsePacketCount
	}
	return parseApplicationResponse(packets[0])
}

func isDisconnectPacket(applicationPacket []byte) bool {
	buf := bytes.NewBuffer(applicationPacket)
	var header packet.Header
	if err := header.Read(buf); err != nil {
		return false
	}
	return header.PacketID == packet.IDDisconnect && header.SenderSubClient == 0 &&
		header.TargetSubClient == 0 && buf.Len() > 0 && buf.Len() <= 1024
}

func parseApplicationResponse(applicationPacket []byte) (response, error) {
	buf := bytes.NewBuffer(applicationPacket)
	var header packet.Header
	if err := header.Read(buf); err != nil {
		return response{}, errResponseHeader
	}
	if header.SenderSubClient != 0 || header.TargetSubClient != 0 {
		return response{}, errResponseSubclient
	}

	switch header.PacketID {
	case packet.IDNetworkSettings:
		if buf.Len() < 1 || buf.Len() > 64 {
			return response{}, errNetworkSettingsSize
		}
		return response{outcome: "network_settings"}, nil
	case packet.IDPlayStatus:
		if buf.Len() != 4 {
			return response{}, errPlayStatusSize
		}
		status := int32(binary.BigEndian.Uint32(buf.Bytes()))
		if status != packet.PlayStatusLoginFailedClient && status != packet.PlayStatusLoginFailedServer {
			return response{}, errPlayStatusValue
		}
		return response{outcome: "version_mismatch", playStatus: &status}, nil
	default:
		return response{}, errUnexpectedPacket
	}
}

func probe(opts options) (report, error) {
	result := report{
		Protocol:                   opts.protocol,
		OutboundApplicationPackets: outboundApplicationPackets,
		LoginPacketsSent:           loginPacketsSent,
	}
	ctx, cancel := context.WithTimeout(context.Background(), opts.timeout)
	defer cancel()

	conn, err := raknet.DialContext(ctx, opts.address)
	if err != nil {
		return report{}, errProbeFailed
	}
	defer conn.Close()

	payload, err := makeRequestNetworkSettings(opts.protocol)
	if err != nil {
		return report{}, errProbeFailed
	}
	if err := packet.NewEncoder(conn).Encode([][]byte{payload}); err != nil {
		return report{}, errProbeFailed
	}

	packets, err := decodeWithContext(ctx, conn, packet.NewDecoder(conn))
	_ = conn.Close()
	if err != nil {
		return report{}, errProbeFailed
	}
	parsed, err := parseResponse(packets)
	if err != nil {
		return report{}, err
	}
	result.Outcome = parsed.outcome
	result.PlayStatus = parsed.playStatus
	return result, nil
}

type batchDecoder interface {
	Decode() ([][]byte, error)
}

func decodeWithContext(ctx context.Context, closer io.Closer, decoder batchDecoder) ([][]byte, error) {
	type decodeResult struct {
		packets [][]byte
		err     error
	}
	result := make(chan decodeResult, 1)
	go func() {
		packets, err := decoder.Decode()
		result <- decodeResult{packets: packets, err: err}
	}()
	select {
	case decoded := <-result:
		return decoded.packets, decoded.err
	case <-ctx.Done():
		_ = closer.Close()
		return nil, ctx.Err()
	}
}

func selfTest() error {
	tests := []struct {
		protocol int32
		want     []byte
	}{
		{protocol: 1001, want: []byte{0xc1, 0x01, 0x00, 0x00, 0x03, 0xe9}},
		{protocol: 2168, want: []byte{0xc1, 0x01, 0x00, 0x00, 0x08, 0x78}},
	}
	for _, test := range tests {
		got, err := makeRequestNetworkSettings(test.protocol)
		if err != nil || !bytes.Equal(got, test.want) {
			return errProbeFailed
		}
	}
	if outboundApplicationPackets != 1 || loginPacketsSent != 0 {
		return errProbeFailed
	}
	return nil
}
