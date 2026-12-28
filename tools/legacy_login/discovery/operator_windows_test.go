package discovery

import (
	"bytes"
	"crypto/x509"
	"encoding/binary"
	"io"
	"net"
	"net/http"
	"net/http/httptest"
	"net/netip"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/df-mc/go-nethernet"
	"github.com/pion/sdp/v3"
)

func TestOperatorIdentitySurvivesRestart(t *testing.T) {
	path := filepath.Join(t.TempDir(), "operator.dpapi")
	first, err := loadOperatorIdentity(path)
	if err != nil {
		t.Fatal(err)
	}
	sealed, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	der, err := x509.MarshalECPrivateKey(first.key)
	if err != nil || bytes.Contains(sealed, der) {
		t.Fatal("key was not protected")
	}
	clear(der)
	second, err := loadOperatorIdentity(path)
	if err != nil || !first.key.Equal(second.key) {
		t.Fatal("operator identity changed", err)
	}
	if _, err := createOperatorIdentity(path); err == nil {
		t.Fatal("replaced existing identity")
	}
	for _, broken := range [][]byte{nil, sealed[:len(sealed)/2], make([]byte, 16385)} {
		if err := os.WriteFile(path, broken, 0600); err != nil {
			t.Fatal(err)
		}
		if _, err := loadOperatorIdentity(path); err == nil {
			t.Fatal("accepted corrupt identity")
		}
		raw, err := os.ReadFile(path)
		if err != nil || !bytes.Equal(raw, broken) {
			t.Fatal("rotated corrupt identity")
		}
	}
}

func TestOnlyOwnReversedSocket(t *testing.T) {
	for _, address := range []string{"127.0.0.1:0", "[::1]:0"} {
		l, err := net.Listen("tcp", address)
		if err != nil {
			t.Fatal(err)
		}
		c, err := net.DialTimeout("tcp", l.Addr().String(), 2*time.Second)
		if err != nil {
			t.Fatal(err)
		}
		accepted, err := l.Accept()
		if err != nil {
			t.Fatal(err)
		}
		owned := sameProcessPeer(c)
		accepted.Close()
		c.Close()
		l.Close()
		if !owned {
			t.Fatal("own listener not recognized", address)
		}
	}
	server := netip.MustParseAddrPort("127.0.0.1:50932")
	client := netip.MustParseAddrPort("127.0.0.1:60123")
	var table [28]byte
	table[0] = 1
	copy(table[8:12], server.Addr().AsSlice())
	copy(table[16:20], client.Addr().AsSlice())
	binary.BigEndian.PutUint16(table[12:], server.Port())
	binary.BigEndian.PutUint16(table[20:], client.Port())
	binary.LittleEndian.PutUint32(table[24:], 27)
	if !ownsConnection(table[:], server, client, 27) || ownsConnection(table[:], server, client, 28) ||
		ownsConnection(table[:], client, server, 27) || ownsConnection(table[:27], server, client, 27) {
		t.Fatal("connection ownership check")
	}
}

func TestOnlySignNativeAnswer(t *testing.T) {
	op, err := loadOperatorIdentity(filepath.Join(t.TempDir(), "operator.dpapi"))
	if err != nil {
		t.Fatal(err)
	}
	fingerprint := "a=fingerprint:sha-256 " + strings.Repeat("25:", 31) + "23"
	answer := strings.Join([]string{
		"v=0", "o=- 12345 2 IN IP4 127.0.0.1", "s=-", "t=0 0", fingerprint,
		"m=application 9 UDP/DTLS/SCTP webrtc-datachannel", "c=IN IP4 0.0.0.0",
		"a=ice-ufrag:test", "a=ice-pwd:local-service-test-only", "a=setup:passive",
		"a=max-message-size:262144", "a=sctp-port:5000", "",
	}, "\r\n")
	for _, bad := range []string{"invalid", strings.Replace(answer, "passive", "actpass", 1),
		answer + fingerprint + "\r\n", strings.Replace(answer, "application", "audio", 1),
		strings.Replace(answer, fingerprint, "a=identity:broken", 1)} {
		if _, err := op.signAnswer([]byte(bad)); err == nil {
			t.Fatal("signed invalid response")
		}
	}

	native := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		request, _ := io.ReadAll(r.Body)
		if string(request) != "local-test-offer" {
			t.Error("offer modified")
		}
		if r.URL.Path == "/v1/join/2" {
			w.WriteHeader(http.StatusForbidden)
		}
		io.WriteString(w, answer)
	}))
	defer native.Close()
	upstream := native.Listener.Addr().(*net.TCPAddr).AddrPort()
	j, err := listen(upstream.Addr(), 0, upstream.Port(), op)
	if err != nil {
		t.Fatal(err)
	}
	defer j.close()
	for _, id := range []string{"1", "2"} {
		c := http.Client{Timeout: 3 * time.Second}
		resp, err := c.Post("http://"+j.listener.Addr().String()+"/v1/join/"+id, "application/sdp", strings.NewReader("local-test-offer"))
		if err != nil {
			t.Fatal(err)
		}
		b, err := io.ReadAll(resp.Body)
		resp.Body.Close()
		if err != nil {
			t.Fatal(err)
		}
		if id == "2" {
			if resp.StatusCode != http.StatusForbidden || string(b) != answer {
				t.Fatal("signed upstream error")
			}
			continue
		}
		var session sdp.SessionDescription
		if resp.StatusCode != 200 || session.Unmarshal(b) != nil {
			t.Fatal("invalid session", resp.StatusCode)
		}
		desc, err := nethernet.ParseDescription(&session)
		if err != nil || desc.Identity == nil {
			t.Fatal("missing identity", err)
		}
		public, err := desc.Identity.PublicKey(true)
		if err != nil || !op.key.PublicKey.Equal(public) || desc.Identity.Verify(desc, public) != nil {
			t.Fatal("invalid server assertion", err)
		}
		attr, _ := session.Attribute("identity")
		if strings.Replace(string(b), "a=identity:"+attr+"\r\n", "", 1) != answer {
			t.Fatal("native session changed")
		}
		if again, err := op.signAnswer(b); err != nil || !bytes.Equal(again, b) {
			t.Fatal("native assertion replaced")
		}
	}
}
