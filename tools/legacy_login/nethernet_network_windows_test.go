//go:build nethernet2620

package main

import (
	"fmt"
	"net"
	"net/http"
	"os"
	"strings"
	"testing"
	"time"

	"github.com/pion/ice/v4"
	"github.com/pion/webrtc/v4"
	"magicstar/legacylogin/discovery"
)

func TestNetherNetInterface(t *testing.T) {
	if os.Getenv("MAGICSTAR_TEST_NN_INTERFACE") != "1" {
		t.Skip("requires a private IPv4 interface")
	}
	port := nnTestPort(t)
	addrs, err := net.InterfaceAddrs()
	if err != nil {
		t.Fatal(err)
	}
	var ip net.IP
	for _, a := range addrs {
		if p, ok := a.(*net.IPNet); ok && p.IP.To4() != nil && p.IP.IsPrivate() {
			ip = p.IP.To4()
			break
		}
	}
	if ip == nil {
		t.Fatal("missing private interface")
	}
	udp, err := net.ListenUDP("udp4", &net.UDPAddr{IP: ip})
	if err != nil {
		t.Fatal(err)
	}
	defer udp.Close()
	data := udp.LocalAddr().(*net.UDPAddr).Port
	if err = os.WriteFile("server.properties", []byte(fmt.Sprintf("server-ip=%s\nserver-port=%d\nmax-players=2\nonline-mode=true\nallow-list=true\n", ip, port)), 0600); err != nil {
		t.Fatal(err)
	}
	options := nnOptions{scope: serverInterfaces, dataPort: uint16(data), publicIP: "203.0.113.72"}
	t.Cleanup(MSNNStop)
	if n := startNN(options); n != -4 {
		t.Fatalf("expected UDP conflict, got %d", n)
	}
	udp.Close()
	if n := startNN(options); n != port {
		t.Fatalf("failed to rebind both listeners, got %d", n)
	}
	addr := net.JoinHostPort(ip.String(), fmt.Sprint(port))
	client := http.Client{Timeout: time.Second * 4, Transport: &http.Transport{DisableKeepAlives: true}}
	response, err := client.Get("http://" + addr + "/v1/join")
	if err != nil {
		t.Fatal(err)
	}
	response.Body.Close()
	if response.StatusCode != http.StatusOK {
		t.Fatal("status endpoint not available")
	}
	network := nnHost.Load().network
	MSNNStop()
	engine := webrtc.SettingEngine{}
	mux, err := network.configure(&engine)
	if err != nil {
		t.Fatal(err)
	}
	defer mux.Close()
	g, err := webrtc.NewAPI(webrtc.WithSettingEngine(engine)).NewICEGatherer(webrtc.ICEGatherOptions{})
	if err != nil {
		t.Fatal(err)
	}
	defer g.Close()
	done := make(chan struct{})
	g.OnLocalCandidate(func(c *webrtc.ICECandidate) {
		if c == nil {
			close(done)
		}
	})
	if err := g.Gather(); err != nil {
		t.Fatal(err)
	}
	select {
	case <-done:
	case <-time.After(4 * time.Second):
		t.Fatal("gather timeout")
	}
	candidates, err := g.GetLocalCandidates()
	if err != nil {
		t.Fatal(err)
	}
	seen := map[string]bool{}
	for _, c := range candidates {
		if int(c.Port) != data {
			t.Fatal("unforwarded port")
		}
		seen[c.Address] = true
	}
	if len(seen) != 2 || !seen[ip.String()] || !seen[options.publicIP] {
		t.Fatalf("expected LAN and NAT candidates, count %d", len(seen))
	}

	// Two LAN clients and a client that can only see the forwarded address
	// must all get distinct replies using the same port.
	server := webrtc.NewAPI(webrtc.WithSettingEngine(engine))
	t.Run("shared-port", func(t *testing.T) {
		for _, label := range []string{"first", "second"} {
			t.Run(label, func(t *testing.T) {
				t.Parallel()
				exchangeOnInterface(t, server, ip, &net.UDPAddr{IP: ip, Port: data}, label)
			})
		}
		t.Run("forwarded", func(t *testing.T) {
			t.Parallel()
			exchangeOnInterface(t, server, ip, &net.UDPAddr{IP: net.ParseIP(options.publicIP), Port: data}, "forwarded")
		})
	})
}

// forwardedPort models a port-preserving static mapping at the client socket.
// Only the host's private interface ever receives a datagram. There is no
// direct LAN fallback for this client and no traffic to the example address.
type forwardedPort struct {
	net.PacketConn
	external, internal *net.UDPAddr
}

func (p forwardedPort) WriteTo(b []byte, addr net.Addr) (int, error) {
	dst, ok := addr.(*net.UDPAddr)
	if !ok || !dst.IP.Equal(p.external.IP) || dst.Port != p.external.Port {
		return 0, fmt.Errorf("unexpected forwarding destination")
	}
	return p.PacketConn.WriteTo(b, p.internal)
}

func (p forwardedPort) ReadFrom(b []byte) (int, net.Addr, error) {
	for {
		n, addr, err := p.PacketConn.ReadFrom(b)
		if err != nil {
			return 0, nil, err
		}
		if src, ok := addr.(*net.UDPAddr); ok && src.IP.Equal(p.internal.IP) && src.Port == p.internal.Port {
			return n, p.external, nil
		}
	}
}

func exchangeOnInterface(t *testing.T, server *webrtc.API, ip net.IP, remote *net.UDPAddr, label string) {
	t.Helper()
	settings := webrtc.SettingEngine{}
	settings.SetNetworkTypes([]webrtc.NetworkType{webrtc.NetworkTypeUDP4})
	settings.SetIPFilter(ip.Equal)
	settings.SetRemoteIPFilter(remote.IP.Equal)
	if !remote.IP.Equal(ip) {
		socket, err := net.ListenUDP("udp4", &net.UDPAddr{IP: ip})
		if err != nil {
			t.Fatal(err)
		}
		forward := forwardedPort{socket, remote, &net.UDPAddr{IP: ip, Port: remote.Port}}
		mux := ice.NewUDPMuxDefault(ice.UDPMuxParams{UDPConn: forward})
		defer mux.Close()
		settings.SetICEUDPMux(mux)
	}
	client, err := webrtc.NewAPI(webrtc.WithSettingEngine(settings)).NewPeerConnection(webrtc.Configuration{})
	if err != nil {
		t.Fatal(err)
	}
	defer client.Close()
	peer, err := server.NewPeerConnection(webrtc.Configuration{})
	if err != nil {
		t.Fatal(err)
	}
	defer peer.Close()
	received := make(chan string, 1)
	peer.OnDataChannel(func(c *webrtc.DataChannel) {
		c.OnMessage(func(m webrtc.DataChannelMessage) {
			if string(m.Data) == label {
				_ = c.SendText("ack-" + label)
			}
		})
	})
	channel, err := client.CreateDataChannel(label, nil)
	if err != nil {
		t.Fatal(err)
	}
	channel.OnMessage(func(m webrtc.DataChannelMessage) { received <- string(m.Data) })
	channel.OnOpen(func() { _ = channel.SendText(label) })
	connect := func(pc, other *webrtc.PeerConnection, d webrtc.SessionDescription) {
		t.Helper()
		done := webrtc.GatheringCompletePromise(pc)
		if err := pc.SetLocalDescription(d); err != nil {
			t.Fatal(err)
		}
		select {
		case <-done:
		case <-time.After(5 * time.Second):
			t.Fatal("ICE gather timed out")
		}
		if err := other.SetRemoteDescription(*pc.LocalDescription()); err != nil {
			t.Fatal(err)
		}
	}
	offer, err := client.CreateOffer(nil)
	if err != nil {
		t.Fatal(err)
	}
	connect(client, peer, offer)
	answer, err := peer.CreateAnswer(nil)
	if err != nil {
		t.Fatal(err)
	}
	connect(peer, client, answer)
	if !strings.Contains(peer.LocalDescription().SDP, fmt.Sprintf(" %s %d typ host", remote.IP, remote.Port)) {
		t.Fatal("the selected listener port was not advertised")
	}
	select {
	case ack := <-received:
		if ack != "ack-"+label {
			t.Fatal("data crossed peer boundaries")
		}
	case <-time.After(10 * time.Second):
		t.Fatal("no WebRTC data returned on the private interface")
	}
	pair, err := client.SCTP().Transport().ICETransport().GetSelectedCandidatePair()
	if err != nil || pair == nil || !net.ParseIP(pair.Remote.Address).Equal(remote.IP) || int(pair.Remote.Port) != remote.Port {
		t.Fatal("ICE selected a different address or port")
	}
}

func TestNetherNetScope(t *testing.T) {
	t.Setenv("MAGICSTAR_LOOPBACK_ONLY", "")
	base := discovery.Properties{IP: "127.0.0.1", Transport: "raknet", Online: true, Port: 19132}
	remote := nnOptions{scope: serverInterfaces}
	for _, tc := range []struct {
		ip string
		ok bool
	}{
		{"127.0.0.1", true}, {"192.168.12.7", true}, {"0.0.0.0", true}, {"203.0.113.10", true},
		{"", false}, {"::1", false}, {"::ffff:127.0.0.1", false}, {"127.0.0.2", false},
		{"169.254.1.1", false}, {"224.0.0.1", false}, {"255.255.255.255", false}, {"example.com", false},
	} {
		p := base
		p.IP = tc.ip
		addr, err := remote.network(p, "false")
		if (err == nil) != tc.ok {
			t.Errorf("server-ip %s: %v", tc.ip, err)
		}
		if err != nil {
			continue
		}
		if addr.external() != (tc.ip != "127.0.0.1") {
			t.Fatal("exposure changed")
		}
		if !addr.external() {
			continue
		}
		if addr.port != 19142 || !addr.permitsPeer(net.ParseIP("10.1.5.9")) || !addr.permitsPeer(net.ParseIP("203.0.113.9")) {
			t.Fatal("external peer denied")
		}
		for _, ip := range []string{"169.254.1.2", "0.0.0.0", "224.0.0.1", "255.255.255.255", "::1", "bad"} {
			if addr.permitsPeer(net.ParseIP(ip)) {
				t.Errorf("invalid candidate %s", ip)
			}
		}
		if tc.ip != "0.0.0.0" && addr.gather(net.ParseIP("10.1.5.9")) {
			t.Fatal("wrong interface advertised")
		}
		if _, err := (nnOptions{}).network(p, "true"); err == nil {
			t.Fatal("old ABI exposed external listener")
		}
	}
	for _, allow := range []string{"true", "false", ""} {
		if _, err := remote.network(base, allow); err != nil {
			t.Fatal(err)
		}
	}
	if _, err := remote.network(base, "not-a-bool"); err == nil {
		t.Fatal("invalid allowlist setting")
	}
	base.IP = "192.168.1.20"
	if _, err := (nnOptions{scope: serverInterfaces, publicIP: "192.168.1.2"}).network(base, "true"); err == nil {
		t.Fatal("accepted private public address")
	}
	for _, port := range []uint16{53, 19132, 19133} {
		base.PortV6 = 19133
		if _, err := (nnOptions{scope: serverInterfaces, dataPort: port}).network(base, "true"); err == nil {
			t.Fatal("reserved or conflicting data port")
		}
	}
	base.Port = 65530
	if _, err := remote.network(base, "true"); err == nil {
		t.Fatal("data port overflow")
	}
	base.Port = 19132
	base.Online = false
	if _, err := remote.network(base, "true"); err == nil {
		t.Fatal("online-mode is required")
	}
	base.Online = true
	t.Setenv("MAGICSTAR_LOOPBACK_ONLY", "isolated")
	if _, err := remote.network(base, "true"); err == nil {
		t.Fatal("lab must never accept external traffic")
	}
}

func TestNetherNetAllowListFollowsBDS(t *testing.T) {
	port := nnTestPort(t)
	t.Cleanup(MSNNStop)
	writeNNProperties(t, port, true, false)
	if n := startNN(nnOptions{scope: serverInterfaces}); n != port {
		t.Fatalf("online-only listener failed: %d", n)
	}
	requireIdentityRejection(t, port, nil)
	MSNNStop()
	writeNNProperties(t, port, false, false)
	if startNN(nnOptions{scope: serverInterfaces}) != -1 {
		t.Fatal("disabled online auth accepted")
	}
	if err := os.WriteFile("server.properties", []byte("server-ip=127.0.0.1\nallow-list=true\nallow-list=false\nmax-players=2\nonline-mode=true\n"), 0600); err != nil {
		t.Fatal(err)
	}
	if startNN(nnOptions{scope: serverInterfaces}) != -1 {
		t.Fatal("ambiguous properties")
	}
}
