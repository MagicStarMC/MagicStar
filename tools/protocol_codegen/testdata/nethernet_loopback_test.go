// Temporary test identities are sent only to the local test handler.
// The real socket tests require explicit selection and the player's webrtc4.go.
package main

import (
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"errors"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"net"
	"net/http"
	"net/http/httptest"
	"testing"
	"time"

	"github.com/df-mc/go-nethernet"
	"github.com/df-mc/go-nethernet/endpoint"
	"github.com/pion/ice/v4"
	"github.com/pion/transport/v5/vnet"
	"github.com/pion/webrtc/v4"
)

var hostLoopback = flag.Bool("host-loopback", false, "exercise the player API with real loopback sockets")
var bdsLabName = flag.String("bds-lab-name", "", "exact name of the isolated BDS at 127.0.0.1")
var bdsLabPort = flag.Int("bds-lab-port", 19132, "shared IPv4 port of the isolated local server")

// The online BDS must reject an offer without an identity assertion before
// opening a data channel. Only the separate in-process test uses a test identity.
func TestNetherNetRequiresIdentity(t *testing.T) {
	if *bdsLabName == "" {
		t.Skip("requires an explicitly selected local BDS lab")
	}
	if *bdsLabPort < 1 || *bdsLabPort > 65535 {
		t.Fatal("invalid lab port")
	}
	address := fmt.Sprintf("http://127.0.0.1:%d", *bdsLabPort)
	transport := &http.Transport{}
	defer transport.CloseIdleConnections()
	client := &http.Client{
		Transport: transport,
		CheckRedirect: func(*http.Request, []*http.Request) error {
			return http.ErrUseLastResponse
		},
	}
	logger := slog.New(slog.NewTextHandler(io.Discard, nil))
	c := endpoint.ClientConfig{
		HTTPClient: client, Logger: logger,
		ClientInfo: endpoint.ClientInfo{Version: "1.26.70", Protocol: 2259, Platform: 1},
	}.New()
	ctx, cancel := context.WithTimeout(context.Background(), 20*time.Second)
	defer cancel()
	status, err := c.Status(ctx, address)
	if err != nil || status.ServerName != *bdsLabName || status.Protocol != 2225 || status.MaxPlayerCount != 2 {
		t.Fatal("could not confirm the selected 2225 lab")
	}
	conn, err := (nethernet.Dialer{API: localWebRTC(), Log: logger}).DialContext(ctx, address, c)
	if conn != nil {
		_ = conn.Abort()
		t.Fatal("BDS accepted an identityless offer")
	}
	var httpErr *endpoint.StatusError
	if errors.As(err, &httpErr) {
		t.Fatalf("HTTP %d is not an identity rejection", httpErr.StatusCode)
	}
	// The pinned endpoint library reports a numeric signaling reply as a
	// wrapped text error. Do not log signaling bodies, network IDs or URLs.
	want := fmt.Sprintf("signal offer: negotiation failed with error code: %d", nethernet.ErrorCodeIdentityNotAllowed)
	if err == nil || err.Error() != want {
		t.Fatalf("expected identity rejection, got %T", err)
	}
	t.Logf("NetherNet rejected the identityless offer (code %d), no Login sent", nethernet.ErrorCodeIdentityNotAllowed)
}

const virtualLabHost = "lab.invalid:19132"

type memorySignaling struct{ handler http.Handler }

func (s memorySignaling) RoundTrip(req *http.Request) (*http.Response, error) {
	if req.Body != nil {
		defer req.Body.Close()
	}
	if req.URL.Host != virtualLabHost {
		return nil, errors.New("unexpected signaling destination")
	}
	response := httptest.NewRecorder()
	s.handler.ServeHTTP(response, req)
	return response.Result(), nil
}

func TestNetherNetInProcess(t *testing.T) {
	// Filtering host candidates alone still allows ICE to open mDNS sockets.
	// Both ends share a private UDP loopback with no route to the host.
	network, err := vnet.NewNet(&vnet.NetConfig{})
	if err != nil {
		t.Fatal(err)
	}
	newAPI := func() *webrtc.API {
		var settings webrtc.SettingEngine
		settings.SetNet(network)
		settings.SetNetworkTypes([]webrtc.NetworkType{webrtc.NetworkTypeUDP4})
		settings.SetICEMulticastDNSMode(ice.MulticastDNSModeDisabled)
		settings.SetIncludeLoopbackCandidate(true)
		settings.SetIPFilter(func(ip net.IP) bool { return ip.IsLoopback() && ip.To4() != nil })
		return webrtc.NewAPI(webrtc.WithSettingEngine(settings))
	}
	h := endpoint.NewHandler()
	defer h.Close()
	client := &http.Client{Transport: memorySignaling{h}}
	checkNetherNetReconnect(t, h, "http://"+virtualLabHost, client, newAPI)
}

func TestNetherNetLoopback(t *testing.T) {
	if !*hostLoopback {
		t.Skip("requires -host-loopback to open real sockets")
	}
	h := endpoint.NewHandler()
	defer h.Close()
	s := httptest.NewServer(h)
	defer s.Close()
	checkNetherNetReconnect(t, h, s.URL, s.Client(), localWebRTC)
}

func checkNetherNetReconnect(t *testing.T, h *endpoint.Handler, address string, client *http.Client, newAPI func() *webrtc.API) {
	t.Helper()
	h.Status(endpoint.Status{ServerName: "lab", Protocol: 2225, Version: "1.26.60", MaxPlayerCount: 2})
	l, err := (nethernet.ListenConfig{API: newAPI()}).Listen(h)
	if err != nil {
		t.Fatal(err)
	}
	defer l.Close()
	for _, round := range []string{"first", "reconnect"} {
		if !t.Run(round, func(t *testing.T) {
			ctx, cancel := context.WithTimeout(context.Background(), 12*time.Second)
			defer cancel()
			c := endpoint.ClientConfig{HTTPClient: client, ClientInfo: endpoint.ClientInfo{Version: "1.26.70", Protocol: 2259, Platform: 1}}.New()
			status, err := c.Status(ctx, address)
			if err != nil {
				t.Fatal("status", err)
			}
			if status.Protocol != 2225 {
				t.Fatal("wrong discovery protocol")
			}
			key, err := ecdsa.GenerateKey(elliptic.P384(), rand.Reader)
			if err != nil {
				t.Fatal(err)
			}
			identity, err := nethernet.SelfSignedIdentity(key, "https://test.invalid/")
			if err != nil {
				t.Fatal(err)
			}
			got := make(chan error, 1)
			go func() {
				peer, err := l.Accept()
				if err != nil {
					got <- err
					return
				}
				defer peer.Close()
				var b [64]byte
				n, err := peer.Read(b[:])
				if err == nil && string(b[:n]) != round {
					err = errors.New("wrong connection payload")
				}
				got <- err
			}()
			conn, err := (nethernet.Dialer{API: newAPI(), Identity: identity}).DialContext(ctx, address, c)
			if err != nil {
				t.Fatal("offer", err)
			}
			defer conn.Close()
			if _, err := conn.Write([]byte(round)); err != nil {
				t.Fatal("write", err)
			}
			select {
			case err := <-got:
				if err != nil {
					t.Fatal("read", err)
				}
			case <-ctx.Done():
				t.Fatal(ctx.Err())
			}
		}) {
			return
		}
	}
}
