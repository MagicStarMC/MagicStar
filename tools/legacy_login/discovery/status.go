// Package discovery adapts the server list exchanges of early 26.x BDS.
// BDS still owns WebRTC, RakNet, login and all gameplay connections.
package discovery

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"errors"
	"fmt"
	"net"
	"net/netip"
	"strconv"
	"strings"
	"time"
	"unicode/utf8"
)

type Status struct {
	Name       string `json:"name"`
	Protocol   int    `json:"protocol"`
	Version    string `json:"version"`
	Level      string `json:"level"`
	Players    int    `json:"players"`
	MaxPlayers int    `json:"maxPlayers"`
	GameType   int    `json:"gameType"`
}

type Properties struct {
	Name      string
	Transport string
	IP        string
	Port      uint16
	PortV6    uint16
	Online    bool
}

// Parse only the properties governing the selected transport. Never infer a
// public bind from an absent server-ip, or authentication from missing data.
func ReadProperties(raw []byte) (Properties, error) {
	p := Properties{Name: "Dedicated Server", Transport: "raknet", Port: 19132, PortV6: 19133}
	seen := map[string]bool{}
	for _, line := range strings.Split(strings.TrimPrefix(string(raw), "\ufeff"), "\n") {
		key, value, ok := strings.Cut(strings.TrimSpace(line), "=")
		if !ok {
			continue
		}
		key, value = strings.TrimSpace(key), strings.TrimSpace(value)
		switch key {
		case "server-name":
			p.Name = value
		case "transport":
			p.Transport = value
		case "server-ip":
			p.IP = value
		case "server-port", "server-portv6":
			n, err := strconv.ParseUint(value, 10, 16)
			if err != nil || n == 0 {
				return Properties{}, errors.New("invalid server port")
			}
			if key == "server-port" {
				p.Port = uint16(n)
			} else {
				p.PortV6 = uint16(n)
			}
		case "online-mode":
			p.Online = value == "true"
		default:
			continue
		}
		if seen[key] {
			return Properties{}, fmt.Errorf("duplicate property %s", key)
		}
		seen[key] = true
	}
	if p.IP == "" {
		p.IP = "127.0.0.1"
	}
	return p, nil
}

type Mode int

const (
	Inactive Mode = iota
	RakNet
	NetherNet
)

type Discovery struct {
	mode       Mode
	host       int
	properties Properties
	guid       uint64
	http       *joinServer
}

func Open(p Properties, host int, port uint16, guid uint64) (*Discovery, error) {
	d := &Discovery{host: host, properties: p}
	if host != 1001 && host != 2168 && host != 2193 {
		return nil, errors.New("unsupported discovery host")
	}
	switch p.Transport {
	case "raknet":
		// Only 26.32 has been seen returning a valid unconnected pong with
		// no text. Don't compete with another mod or an existing BDS MOTD.
		if host == 1001 && guid != 0 && emptyPong(p.Port, guid) {
			d.mode, d.guid = RakNet, guid
		}
	case "nethernet":
		if port == 0 {
			return d, nil
		}
		ip, err := netip.ParseAddr(p.IP)
		if err != nil || !ip.IsValid() || ip.IsMulticast() || ip.Zone() != "" ||
			(!ip.IsLoopback() && !p.Online) || port == p.Port || port == p.PortV6 || port < 1024 {
			return nil, errors.New("invalid discovery address or protocol settings")
		}
		var identity *operatorIdentity
		if host == 1001 {
			identity, err = loadOperatorIdentity("plugins/MagicStar/config/nethernet-operator.dpapi")
			if err != nil {
				return nil, err
			}
		}
		d.http, err = listen(ip, port, p.Port, identity)
		if err != nil {
			return nil, err
		}
		d.mode = NetherNet
	default:
		return nil, errors.New("unknown transport")
	}
	return d, nil
}

func (d *Discovery) Mode() Mode { return d.mode }

func (d *Discovery) Close() {
	if d.http != nil {
		d.http.close()
	}
}

func (d *Discovery) Update(raw []byte) ([]byte, error) {
	var s Status
	if err := json.Unmarshal(raw, &s); err != nil {
		return nil, err
	}
	if s.Protocol != d.host || s.Version == "" || s.MaxPlayers <= 0 || s.Players < 0 {
		return nil, errors.New("invalid server snapshot")
	}
	// 26.32 can leave ServerNetworkHandler's name empty even though the
	// configured server name is present in server.properties.
	if s.Name == "" {
		s.Name = d.properties.Name
	}
	switch d.mode {
	case NetherNet:
		status, err := json.Marshal(s)
		if err != nil {
			return nil, err
		}
		d.http.status.Store(&status)
	case RakNet:
		mode, kind := "Survival", 1
		if s.GameType == 1 {
			mode, kind = "Creative", 2
		}
		if s.GameType == 2 {
			mode, kind = "Adventure", 3
		}
		// RakPeer appends its offline payload verbatim after the 33-byte
		// Pong header. Bedrock expects a big-endian byte count before MCPE.
		motd := fmt.Sprintf("MCPE;%s;%d;%s;%d;%d;%d;%s;%s;%d;%d;%d;",
			pongText(s.Name), s.Protocol, s.Version, s.Players, s.MaxPlayers, d.guid,
			pongText(s.Level), mode, kind, d.properties.Port, d.properties.PortV6)
		if len(motd) > 398 {
			return nil, errors.New("server list text exceeds RakPeer offline payload limit")
		}
		payload := make([]byte, 2+len(motd))
		binary.BigEndian.PutUint16(payload, uint16(len(motd)))
		copy(payload[2:], motd)
		return payload, nil
	}
	return nil, nil
}

func pongText(s string) string {
	s = strings.NewReplacer(";", " ", "\r", " ", "\n", " ", "\x00", " ").Replace(s)
	if len(s) > 128 {
		s = s[:128]
		for !utf8.ValidString(s) {
			s = s[:len(s)-1]
		}
	}
	return s
}

var magic = []byte{0, 0xff, 0xff, 0, 0xfe, 0xfe, 0xfe, 0xfe, 0xfd, 0xfd, 0xfd, 0xfd, 0x12, 0x34, 0x56, 0x78}

func emptyPong(port uint16, guid uint64) bool {
	c, err := net.DialUDP("udp4", nil, &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: int(port)})
	if err != nil {
		return false
	}
	defer c.Close()
	if c.SetDeadline(time.Now().Add(250*time.Millisecond)) != nil {
		return false
	}
	ping := binary.BigEndian.AppendUint64([]byte{1}, uint64(time.Now().UnixMilli()))
	ping = append(ping, magic...)
	ping = binary.BigEndian.AppendUint64(ping, guid^1)
	if _, err = c.Write(ping); err != nil {
		return false
	}
	var b [36]byte
	n, err := c.Read(b[:])
	return err == nil && (n == 33 || n == 35 && b[33] == 0 && b[34] == 0) &&
		b[0] == 28 && bytes.Equal(b[1:9], ping[1:9]) &&
		binary.BigEndian.Uint64(b[9:17]) == guid && bytes.Equal(b[17:33], magic)
}
