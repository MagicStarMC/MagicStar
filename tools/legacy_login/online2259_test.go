package main

import (
	"context"
	"crypto"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"encoding/binary"
	"fmt"
	"os"
	"testing"
	"time"

	"github.com/coreos/go-oidc/v3/oidc"
	"github.com/go-jose/go-jose/v4"
	"github.com/go-jose/go-jose/v4/jwt"
	"github.com/sandertv/gophertunnel/minecraft/protocol/login"
)

func TestOnlineDiscovery(t *testing.T) {
	if os.Getenv("MAGICSTAR_CHECK_PUBLIC_KEYS") != "1" {
		t.Skip("live public metadata check")
	}
	ctx, cancel := context.WithTimeout(context.Background(), 12*time.Second)
	defer cancel()
	if _, err := discoverOnlineKeys(ctx); err != nil {
		t.Fatal(err)
	}
}

func TestOnline2259(t *testing.T) {
	makeKey := func() *ecdsa.PrivateKey {
		k, e := ecdsa.GenerateKey(elliptic.P384(), rand.Reader)
		if e != nil {
			t.Fatal(e)
		}
		return k
	}
	authority, client := makeKey(), makeKey()
	sign := func(k *ecdsa.PrivateKey, claims any) string {
		s, e := jose.NewSigner(jose.SigningKey{Algorithm: jose.ES384, Key: k}, nil)
		if e != nil {
			t.Fatal(e)
		}
		token, e := jwt.Signed(s).Claims(claims).Serialize()
		if e != nil {
			t.Fatal(e)
		}
		return token
	}
	const issuer = "https://test.invalid/"
	v := oidc.NewVerifier(issuer, &oidc.StaticKeySet{PublicKeys: []crypto.PublicKey{&authority.PublicKey}}, &oidc.Config{ClientID: multiplayerAudience, SupportedSigningAlgs: []string{"ES384"}})
	claims := map[string]any{"iss": issuer, "aud": multiplayerAudience, "exp": time.Now().Add(time.Hour).Unix(), "xid": "123", "xname": "Test Player", "cpk": login.MarshalPublicKey(&client.PublicKey)}
	token := sign(authority, claims)
	body := sign(client, map[string]any{"DeviceOS": 1})
	request := func(mode, credential, clientData string) []byte {
		outer := fmt.Sprintf(`{"Token":%q,"AuthenticationType":%s,"Certificate":""}`, credential, mode)
		b := binary.LittleEndian.AppendUint32(nil, uint32(len(outer)))
		b = append(b, outer...)
		b = binary.LittleEndian.AppendUint32(b, uint32(len(clientData)))
		return append(b, clientData...)
	}
	valid := request("2", token, body)
	pos := verifyOnlineRequest(valid, v)
	if pos <= 0 || valid[pos-1] != '2' {
		t.Fatalf("valid request position %d", pos)
	}
	valid[pos-1] = '0'
	if string(valid) != string(request("0", token, body)) {
		t.Fatal("unexpected signed data edit")
	}
	if verifyOnlineRequest(request("2", token, body), nil) != -2 {
		t.Fatal("missing verifier accepted")
	}
	for _, mode := range []string{"0", "1", "3", "2.0", `2,"AuthenticationType":2`, `2,"token":"x"`} {
		if verifyOnlineRequest(request(mode, token, body), v) != 0 {
			t.Fatal("ambiguous or unrelated mode selected")
		}
	}
	if verifyOnlineRequest(request("2", "invalid", body), v) != -31 {
		t.Fatal("malformed token not classified")
	}
	if verifyOnlineRequest(request("2", sign(client, claims), body), v) != -32 {
		t.Fatal("untrusted signature not classified")
	}
	if verifyOnlineRequest(request("2", token, sign(makeKey(), map[string]any{})), v) != -5 {
		t.Fatal("unbound client accepted")
	}
	for field, tc := range map[string]struct {
		wrong any
		want  int
	}{
		"iss": {"https://other.invalid/", -33},
		"aud": {"other", -34},
		"exp": {time.Now().Add(-time.Hour).Unix(), -35},
		"nbf": {time.Now().Add(time.Hour).Unix(), -36},
		"xid": {"", -4}, "cpk": {"", -4},
	} {
		original, present := claims[field]
		claims[field] = tc.wrong
		if got := verifyOnlineRequest(request("2", sign(authority, claims), body), v); got != tc.want {
			t.Fatalf("%s status = %d, want %d", field, got, tc.want)
		}
		if present {
			claims[field] = original
		} else {
			delete(claims, field)
		}
	}
	valid[pos-1] = '2'
	for i := range valid {
		if verifyOnlineRequest(valid[:i], v) > 0 {
			t.Fatal("accepted truncated request")
		}
	}
}
