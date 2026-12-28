package discovery

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"io"
	"net"
	"net/http"
	"net/http/httptest"
	"net/netip"
	"strconv"
	"strings"
	"testing"
	"time"
	"unicode/utf8"
)

var sample = Status{Name: "MS Lab", Protocol: 2168, Version: "1.26.40", Level: "flat", Players: 0, MaxPlayers: 8}

func TestMissingBindStaysLocal(t *testing.T) {
	for _, raw := range []string{"transport=nethernet\n", "server-ip=\nonline-mode=true\n"} {
		p, err := ReadProperties([]byte(raw))
		if err != nil || p.IP != "127.0.0.1" {
			t.Fatal(p, err)
		}
	}
}

func TestPropertiesAndOptIn(t *testing.T) {
	raw := "# local\r\ntransport=nethernet\r\nserver-ip=127.0.0.1\r\nserver-port=50840\r\nserver-portv6=50841\r\nonline-mode=false"
	p, err := ReadProperties([]byte(raw))
	if err != nil || p.IP != "127.0.0.1" || p.Port != 50840 || p.PortV6 != 50841 || p.Online {
		t.Fatal(p, err)
	}
	for _, extra := range []string{"server-port=99999", "server-port=0", "server-ip=127.0.0.1", "transport=raknet"} {
		if _, err = ReadProperties([]byte(raw + "\n" + extra)); err == nil {
			t.Fatal(extra)
		}
	}
	for _, version := range []int{1001, 2168, 2193} {
		d, err := Open(p, version, 0, 0)
		if err != nil || d.Mode() != Inactive {
			t.Fatal(version, d, err)
		}
		d.Close()
	}
	for _, ip := range []string{"", "host.invalid", "0.0.0.0", "::", "192.0.2.1", "224.0.0.1"} {
		other := p
		other.IP = ip
		if _, err = Open(other, 2168, 50940, 0); err == nil {
			t.Fatal(ip)
		}
	}
	for _, tc := range []struct {
		v    int
		port uint16
	}{{975, 50940}, {2225, 50940}, {2168, p.Port}, {2168, p.PortV6}, {2168, 80}} {
		if _, err = Open(p, tc.v, tc.port, 0); err == nil {
			t.Fatal(tc)
		}
	}
}

func TestMissingHandlerNameUsesConfiguredServerName(t *testing.T) {
	props, err := ReadProperties([]byte("server-name=本机 26.32\n"))
	if err != nil {
		t.Fatal(err)
	}
	d := &Discovery{mode: RakNet, host: 1001, properties: props, guid: 7}
	for name, want := range map[string]string{"": "本机 26.32", "runtime": "runtime"} {
		s := sample
		s.Name, s.Protocol, s.Version = name, 1001, "1.26.32"
		raw, _ := json.Marshal(s)
		pong, err := d.Update(raw)
		if err != nil || len(pong) < 2 || int(binary.BigEndian.Uint16(pong)) != len(pong)-2 ||
			!strings.HasPrefix(string(pong[2:]), "MCPE;"+want+";1001;") {
			t.Fatal(err, string(pong))
		}
	}
}

func TestOnlyEmptyMatchingNativePong(t *testing.T) {
	const guid uint64 = 0x1122334455667788
	for _, tc := range []struct {
		name string
		guid uint64
		tail string
		want Mode
	}{
		{"empty", guid, "", RakNet}, {"zero length", guid, "\x00\x00", RakNet},
		{"occupied", guid, "\x00\x01x", Inactive}, {"different server", guid + 1, "", Inactive},
	} {
		t.Run(tc.name, func(t *testing.T) {
			s, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
			if err != nil {
				t.Fatal(err)
			}
			defer s.Close()
			go func() {
				var ping [34]byte
				s.SetReadDeadline(time.Now().Add(time.Second))
				n, addr, err := s.ReadFromUDP(ping[:])
				if err != nil || n != 33 || ping[0] != 1 {
					return
				}
				pong := binary.BigEndian.AppendUint64(append([]byte{28}, ping[1:9]...), tc.guid)
				pong = append(pong, ping[9:25]...)
				s.WriteToUDP(append(pong, tc.tail...), addr)
			}()
			port := s.LocalAddr().(*net.UDPAddr).AddrPort().Port()
			p := Properties{Transport: "raknet", Port: port, PortV6: 19133}
			d, err := Open(p, 1001, 0, guid)
			if err != nil || d.Mode() != tc.want {
				t.Fatal(d, err)
			}
			defer d.Close()
			if tc.want == Inactive {
				return
			}
			status := sample
			status.Name = "name;\n" + strings.Repeat("界", 160)
			status.Level = "a;b"
			status.Protocol = 1001
			status.Version = "1.26.32"
			status.GameType = 1
			b, _ := json.Marshal(status)
			pong, err := d.Update(b)
			if err != nil || len(pong) < 2 || len(pong) > 400 || int(binary.BigEndian.Uint16(pong)) != len(pong)-2 {
				t.Fatal("invalid offline payload length", len(pong), err)
			}
			fields := strings.Split(string(pong[2:]), ";")
			if !utf8.Valid(pong[2:]) || len(fields) != 13 || fields[0] != "MCPE" ||
				fields[2] != "1001" || fields[6] != strconv.FormatUint(guid, 10) || fields[7] != "a b" ||
				fields[8] != "Creative" || fields[10] != strconv.Itoa(int(port)) || fields[11] != "19133" {
				t.Fatal(string(pong), err)
			}
		})
	}
}

func TestOccupiedJoinPortDoesNotTakeOwnership(t *testing.T) {
	existing, err := net.Listen("tcp4", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer existing.Close()
	port := existing.Addr().(*net.TCPAddr).AddrPort().Port()
	p := Properties{IP: "127.0.0.1", Transport: "nethernet", Port: 19132, PortV6: 19133, Online: true}
	if service, err := Open(p, 2168, port, 0); err == nil {
		service.Close()
		t.Fatal("accepted an occupied TCP join port")
	}
	conn, err := net.DialTimeout("tcp4", existing.Addr().String(), time.Second)
	if err != nil {
		t.Fatal("failed discovery disturbed the previous listener", err)
	}
	conn.Close()
}

func TestJoinCompatibility(t *testing.T) {
	offers := make(chan string, 3)
	native := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Header.Get("Content-Type") != "application/sdp" || r.Method != "POST" || r.URL.RawQuery != "" || r.Header.Get("X-Test") != "" {
			t.Error("unexpected upstream request")
		}
		body, _ := io.ReadAll(r.Body)
		offers <- r.URL.Path + " " + string(body)
		w.Header().Set("Content-Type", "application/sdp")
		w.WriteHeader(http.StatusOK)
		w.Write([]byte("answer"))
	}))
	defer native.Close()
	upstream := native.Listener.Addr().(*net.TCPAddr).AddrPort()
	j, err := listen(netip.MustParseAddr("127.0.0.1"), 0, upstream.Port(), nil)
	if err != nil {
		t.Fatal(err)
	}
	d := &Discovery{host: 2168, mode: NetherNet, http: j}
	defer d.Close()
	base := "http://" + j.listener.Addr().String()
	send := func(method, path string, payload string, want int) []byte {
		t.Helper()
		r, err := http.NewRequest(method, base+path, strings.NewReader(payload))
		if err != nil {
			t.Fatal(err)
		}
		r.Header.Set("X-Test", "do-not-forward")
		resp, err := (&http.Client{Timeout: 3 * time.Second}).Do(r)
		if err != nil {
			t.Fatal(err)
		}
		defer resp.Body.Close()
		b, err := io.ReadAll(resp.Body)
		if err != nil || resp.StatusCode != want {
			t.Fatalf("%s %s: %v %v", method, path, resp.StatusCode, err)
		}
		return b
	}
	send("GET", "/v1/join", "", 503)
	for _, players := range []int{0, 2, 1} {
		s := sample
		s.Players = players
		raw, _ := json.Marshal(s)
		if pong, err := d.Update(raw); err != nil || len(pong) != 0 {
			t.Fatal(err, pong)
		}
		for _, q := range []string{"", "?version=1.26.70&protocol=2259&platform=7&id=9"} {
			if b := send("GET", "/v1/join"+q, "", 200); !bytes.Equal(b, raw) {
				t.Fatal(string(b))
			}
		}
	}
	s := sample
	s.Protocol = 1001
	raw, _ := json.Marshal(s)
	if _, err := d.Update(raw); err == nil {
		t.Fatal("wrong upstream")
	}
	send("GET", "/other", "", 404)
	send("POST", "/v1/join/abc", "x", 400)
	send("POST", "/v1/join/7/extra", "x", 400)
	send("POST", "/v1/join/3", strings.Repeat("x", maxSDP+1), 413)
	if b := send("POST", "/v1/join/7?protocol=2259", "offer", 200); string(b) != "answer" {
		t.Fatal(string(b))
	}
	if len(offers) != 1 || <-offers != "/v1/join/7 offer" {
		t.Fatal("unexpected offer")
	}
	d.Close()
	if conn, err := net.DialTimeout("tcp", j.listener.Addr().String(), time.Second); err == nil {
		conn.Close()
		t.Fatal("listener still active")
	}
}
