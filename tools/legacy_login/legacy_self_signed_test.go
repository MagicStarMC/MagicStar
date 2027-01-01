package main

import (
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"encoding/binary"
	"encoding/json"
	"testing"

	"github.com/sandertv/gophertunnel/minecraft/protocol/login"
)

func TestLegacySelfSignedCompatibility(t *testing.T) {
	const self = "33a01a05-65c7-4d26-8bf4-000000000001"
	key, err := ecdsa.GenerateKey(elliptic.P384(), rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	client := login.ClientData{SelfSignedID: self}
	identity := login.IdentityData{DisplayName: "Client", Identity: "f8a15aaa-2222-4333-8444-000000000002", XUID: "12345"}
	direct := login.EncodeOffline(identity, client, key, true)
	outerLen := int(binary.LittleEndian.Uint32(direct))
	chain := string(direct[4 : outerLen+4])
	clientBytes := direct[outerLen+4:]
	envelope := func(outer string) []byte {
		b := binary.LittleEndian.AppendUint32(nil, uint32(len(outer)))
		return append(append(b, outer...), clientBytes...)
	}
	wrap := func(mode int, token string) []byte {
		b, err := json.Marshal(map[string]any{"Certificate": chain, "AuthenticationType": mode, "Token": token})
		if err != nil {
			t.Fatal(err)
		}
		return envelope(string(b))
	}
	modern, _ := selfSigned(t, 2, self, "Client", map[string]any{"xid": "12345"})
	ref, status := resolveLegacySelfSigned(modern)
	standard, _ := resolveOfflineLogin(modern)
	if status != offlineVerified || ref.XUID == "12345" || ref.XUID == standard.XUID || ref.Identity == standard.Identity {
		t.Fatal("old client did not get a separate local profile")
	}
	for _, request := range [][]byte{direct, wrap(2, ""), login.EncodeOffline(identity, client, key, false)} {
		got, status := resolveLegacySelfSigned(request)
		if status != offlineVerified || got.DisplayName != "Client" || got.SelfSignedID != self ||
			got.XUID != ref.XUID || got.Identity != ref.Identity || got.PublicKey != login.MarshalPublicKey(&key.PublicKey) {
			t.Fatalf("legacy envelope status %d or mismatched local identity", status)
		}
	}
	if _, status := resolveOfflineLogin(direct); status != 0 {
		t.Fatal("2259 accepted a bare chain")
	}
	wrongKey, _ := ecdsa.GenerateKey(elliptic.P384(), rand.Reader)
	other := login.EncodeOffline(identity, client, wrongKey, true)
	wrongClient := append(append([]byte(nil), direct[:4+outerLen]...), other[4+binary.LittleEndian.Uint32(other):]...)
	damaged := append([]byte(nil), direct...)
	damaged[outerLen-7] ^= 1
	for _, request := range [][]byte{
		wrap(0, ""), wrap(1, ""), wrap(2, "bad"), wrongClient, damaged, direct[:len(direct)-1],
		envelope(`{"chain":["one","two","three"]}`), envelope(`{"chain":["a"],"chain":["a"]}`),
		login.EncodeOffline(identity, login.ClientData{}, key, true),
	} {
		if got, status := resolveLegacySelfSigned(request); status == offlineVerified || got != (offlineLoginResult{}) {
			t.Fatalf("invalid request yielded identity (status %d)", status)
		}
	}
}
