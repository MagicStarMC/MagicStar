//go:build nethernet2620

package main

import (
	"bytes"
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"fmt"
	"io"
	"log/slog"
	"net"
	"net/http"
	"os"
	"testing"
	"time"

	"github.com/df-mc/go-nethernet"
	"github.com/df-mc/go-nethernet/endpoint"
	"github.com/pion/webrtc/v4"
)

func TestNNQueueLimits(t *testing.T) {
	q := batchQueue{frames: make(chan []byte, 3)}
	if q.push(nil) || q.push(make([]byte, maxBatch+1)) {
		t.Fatal("invalid batch accepted")
	}
	b := make([]byte, maxBatch)
	if !q.push(b) || !q.push(b) || q.push([]byte{1}) || q.size.Load() != queueLimit {
		t.Fatal("unbounded queue")
	}
	q.consumed(<-q.frames)
	if !q.push([]byte{1}) || !q.push([]byte{2}) || q.push([]byte{3}) || q.size.Load() != maxBatch+2 {
		t.Fatal("queue accounting")
	}
}

func TestNNStaleGeneration(t *testing.T) {
	// The same remote ID may be back online when the old leaf is destroyed.
	expired := &nnPeer{id: 42, claimed: true}
	expired.dead.Store(true)
	current := &nnPeer{id: 42, claimed: true}
	nnPeers[11], nnPeers[12] = expired, current
	t.Cleanup(func() { delete(nnPeers, 11); delete(nnPeers, 12) })
	MSNNDrop(11)
	MSNNDrop(11)
	if peerFor(11) != nil || peerFor(12) != current || current.dead.Load() || MSNNSent(11) != -1 {
		t.Fatal("old close event affected the replacement")
	}
}

// The pinned endpoint maps a signaling error to HTTP 500. Only a matching
// numeric reason proves that the offer was refused for its identity.
type rejectionProbe struct {
	*http.Transport
	rejected chan bool
}

func (p rejectionProbe) RoundTrip(r *http.Request) (*http.Response, error) {
	response, err := p.Transport.RoundTrip(r)
	if err == nil && response.StatusCode == http.StatusInternalServerError && r.Method == http.MethodPost {
		body, readErr := io.ReadAll(io.LimitReader(response.Body, 12))
		p.rejected <- readErr == nil && string(body) == fmt.Sprint(nethernet.ErrorCodeIdentityNotAllowed)
	}
	return response, err
}

func requireIdentityRejection(t *testing.T, port int, identity *nethernet.Identity) {
	t.Helper()
	engine := webrtc.SettingEngine{}
	engine.SetIncludeLoopbackCandidate(true)
	engine.SetNetworkTypes([]webrtc.NetworkType{webrtc.NetworkTypeUDP4})
	engine.SetIPFilter(func(ip net.IP) bool { return ip.IsLoopback() })
	engine.SetRemoteIPFilter(func(ip net.IP) bool { return ip.IsLoopback() })
	probe := rejectionProbe{&http.Transport{}, make(chan bool, 1)}
	defer probe.CloseIdleConnections()
	logger := slog.New(slog.NewTextHandler(io.Discard, nil))
	client := endpoint.ClientConfig{Logger: logger, HTTPClient: &http.Client{Transport: probe}}.New()
	ctx, cancel := context.WithTimeout(t.Context(), 6*time.Second)
	defer cancel()
	d := nethernet.Dialer{API: webrtc.NewAPI(webrtc.WithSettingEngine(engine)), Log: logger, Identity: identity}
	conn, err := d.DialContext(ctx, fmt.Sprintf("http://127.0.0.1:%d", port), client)
	if conn != nil {
		conn.Abort()
		t.Fatal("accepted unverified identity")
	}
	select {
	case matched := <-probe.rejected:
		if !matched || err == nil {
			t.Fatal("unexpected identity rejection")
		}
	default:
		t.Fatal("missing identity rejection code")
	}
}

func TestNNLiveAuthority(t *testing.T) {
	if os.Getenv("MAGICSTAR_TEST_LIVE_AUTHORITY") != "1" {
		t.Skip("requires access to the Minecraft authorization service")
	}
	port := nnTestPort(t)
	if n := MSNNStartV1(0); int(n) != port {
		t.Fatalf("listener start %d", n)
	}
	t.Cleanup(MSNNStop)
	server := nnHost.Load()
	verifier := server.authority()
	if verifier == nil || server.authority() != verifier {
		t.Fatal("could not discover and reuse the online verifier")
	}
	// A well-formed local test identity is not issued by Minecraft.
	key, err := ecdsa.GenerateKey(elliptic.P384(), rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	identity, err := nethernet.SelfSignedIdentity(key, "https://lab.invalid/")
	if err != nil {
		t.Fatal(err)
	}
	requireIdentityRejection(t, port, identity)
	peersMu.Lock()
	count := len(nnPeers)
	peersMu.Unlock()
	if count != 0 {
		t.Fatal("rejected connection left a native peer")
	}
	MSNNStop()
	if server.ctx.Err() == nil {
		t.Fatal("authority refresh outlived listener")
	}
	stopped := &nnServer{ctx: server.ctx}
	if stopped.authority() != nil {
		t.Fatal("published verifier after listener stop")
	}
}

func nnTestPort(t *testing.T) int {
	t.Helper()
	t.Chdir(t.TempDir())
	const config = "plugins/MagicStar/config"
	if err := os.MkdirAll(config, 0700); err != nil {
		t.Fatal(err)
	}
	tcp, err := net.ListenTCP("tcp4", &net.TCPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	port := tcp.Addr().(*net.TCPAddr).Port
	tcp.Close()
	writeNNProperties(t, port, true, true)
	return port
}

func writeNNProperties(t *testing.T, port int, online, allow bool) {
	t.Helper()
	props := fmt.Sprintf("server-ip=127.0.0.1\nserver-port=%d\ntransport=raknet\nmax-players=3\nonline-mode=%t\nallow-list=%t\n", port, online, allow)
	if err := os.WriteFile("server.properties", []byte(props), 0600); err != nil {
		t.Fatal(err)
	}
}

func TestNNLifecycle(t *testing.T) {
	port := nnTestPort(t)
	const file = "plugins/MagicStar/config/nethernet-operator.dpapi"
	t.Cleanup(MSNNStop)
	for _, state := range [][2]bool{{false, true}, {true, false}, {false, false}} {
		writeNNProperties(t, port, state[0], state[1])
		if MSNNStartV1(0) != -1 {
			t.Fatal("unsafe server properties accepted")
		}
	}
	writeNNProperties(t, port, true, true)
	for i := 0; i < 2; i++ {
		if n := MSNNStartV1(0); int(n) != port {
			t.Fatalf("listener start %d", n)
		}
		if MSNNStartV1(0) != -6 {
			t.Fatal("duplicate listener")
		}
		MSNNStatus(1, 3)
		if i == 0 {
			requireIdentityRejection(t, port, nil)
			b := nnHost.Load()
			if b.verifier.Load() != nil {
				t.Fatal("BDS start must not depend on OIDC discovery")
			}
		}
		MSNNStop()
		if c, e := net.DialTimeout("tcp4", fmt.Sprintf("127.0.0.1:%d", port), time.Second); e == nil {
			c.Close()
			t.Fatal("listener still active")
		}
	}
	damaged := []byte("invalid test identity")
	if err := os.WriteFile(file, damaged, 0600); err != nil {
		t.Fatal(err)
	}
	if MSNNStartV1(0) != -3 {
		t.Fatal("accepted damaged operator identity")
	}
	if b, err := os.ReadFile(file); err != nil || !bytes.Equal(b, damaged) {
		t.Fatal("overwrote existing identity")
	}
}

func TestNNFirstJoinGrace(t *testing.T) {
	parent, stop := context.WithCancel(t.Context())
	defer stop()
	start := time.Now()
	ctx, cancel := nnTransportContext(parent, nil)
	defer cancel()
	deadline, ok := ctx.Deadline()
	if !ok || deadline.Before(start.Add(30*time.Second)) || deadline.After(time.Now().Add(30*time.Second)) {
		t.Fatal("missing bounded first-join confirmation window")
	}
	stop()
	if ctx.Err() != context.Canceled {
		t.Fatal("transport setup outlived its listener")
	}
}

func TestNNBind(t *testing.T) {
	local := net.IPv4(127, 0, 0, 1)
	if l, err := nnBind(local, 80, 0); err == nil {
		l.Close()
		t.Fatal("reserved port accepted")
	}
	for attempt := 0; attempt < 16; attempt++ {
		held, err := net.ListenTCP("tcp4", &net.TCPAddr{IP: net.IPv4(127, 0, 0, 1)})
		if err != nil {
			t.Fatal(err)
		}
		defer held.Close()
		p := uint16(held.Addr().(*net.TCPAddr).Port)
		if p > 65533 {
			continue
		}
		if l, err := nnBind(local, p, p); err == nil {
			l.Close()
			t.Fatal("explicit conflict silently relocated")
		}
		l, err := nnBind(local, p, 0)
		if err != nil {
			continue
		}
		defer l.Close()
		a := l.Addr().(*net.TCPAddr)
		if a.Port != int(p)+2 || !a.IP.IsLoopback() {
			t.Fatal("wrong fallback address")
		}
		return
	}
	t.Fatal("could not exercise automatic fallback")
}
