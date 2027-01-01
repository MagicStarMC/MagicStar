package main

import (
	"bytes"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/rsa"
	"crypto/x509"
	"encoding/base64"
	"encoding/binary"
	"encoding/json"
	"fmt"
	"strconv"
	"strings"
	"testing"
	"time"

	"github.com/go-jose/go-jose/v4"
	"github.com/go-jose/go-jose/v4/jwt"
	"github.com/google/uuid"
	"github.com/sandertv/gophertunnel/minecraft/protocol/login"
)

func uuidParse(s string) (string, error) {
	parsed, err := uuid.Parse(s)
	if err != nil {
		return "", err
	}
	return parsed.String(), nil
}

// selfSigned builds a wire-shaped self-signed login request like the third-party
// Android client: AuthenticationType=2 with an ES384 token signed by the key
// that its own cpk claim names.
func selfSigned(t *testing.T, mode int, selfSignedID, name string, extra map[string]any) ([]byte, *ecdsa.PrivateKey) {
	t.Helper()
	key, err := ecdsa.GenerateKey(elliptic.P384(), rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	keyData := login.MarshalPublicKey(&key.PublicKey)
	sign := func(claims any) string {
		signer, e := jose.NewSigner(jose.SigningKey{Algorithm: jose.ES384, Key: key}, &jose.SignerOptions{ExtraHeaders: map[jose.HeaderKey]any{"x5u": keyData}})
		if e != nil {
			t.Fatal(e)
		}
		token, e := jwt.Signed(signer).Claims(claims).Serialize()
		if e != nil {
			t.Fatal(e)
		}
		return token
	}
	claims := map[string]any{"aud": multiplayerAudience, "cpk": keyData, "xname": name, "xid": ""}
	for k, v := range extra {
		claims[k] = v
	}
	token := sign(claims)
	client := sign(map[string]any{"SelfSignedId": selfSignedID, "displayName": name, "DeviceOS": 1})
	outer, err := json.Marshal(map[string]any{"Certificate": `{"chain":[""]}`, "AuthenticationType": mode, "Token": token})
	if err != nil {
		t.Fatal(err)
	}
	b := binary.LittleEndian.AppendUint32(nil, uint32(len(outer)))
	b = append(b, outer...)
	b = binary.LittleEndian.AppendUint32(b, uint32(len(client)))
	return append(b, client...), key
}

func TestOfflineIdentityDeterministic(t *testing.T) {
	const self = "33A01A05-65C7-4D26-8BF4-000000000001"
	first, err := uuidParse(self)
	if err != nil {
		t.Fatal(err)
	}
	xuid, identity := offlineIdentity(first)
	if xuid != "10799783341309477835" || identity != "36f9f589-9a36-35b5-a2db-4c5655c82b1e" {
		t.Fatalf("offline derivation changed: %s %s", xuid, identity)
	}
	if again, same := offlineIdentity(first); again != xuid || same != identity {
		t.Fatal("offline identity changed")
	}
	xuid2, identity2 := offlineIdentity("33a01a05-65c7-4d26-8bf4-000000000002")
	if xuid2 == xuid || identity2 == identity {
		t.Fatal("different clients share an offline identity")
	}
	value, err := strconv.ParseUint(xuid, 10, 64)
	if err != nil || value < 0x9000000000000000 || value > 0x9fffffffffffffff {
		t.Fatal("offline XUID is outside the local range")
	}
	if len(identity) != 36 {
		t.Fatal("identity is not a UUID")
	}
}

func TestOfflineSelfSignedAccepted(t *testing.T) {
	const self = "33a01a05-65c7-4d26-8bf4-000000000001"
	request, _ := selfSigned(t, 2, strings.ToUpper(self), "MSV040A2259", map[string]any{"xid": "2535000000000001"})
	got, status := resolveOfflineLogin(request)
	if status != offlineVerified {
		t.Fatalf("status = %d", status)
	}
	xuid, identity := offlineIdentity(self)
	if got.XUID != xuid || got.Identity != identity || got.SelfSignedID != self {
		t.Fatal("offline identity does not follow the canonical SelfSignedId")
	}
	if got.XUID == "2535000000000001" {
		t.Fatal("a client-claimed XUID was trusted")
	}
	if got.DisplayName != "MSV040A2259" {
		t.Fatalf("display name = %q", got.DisplayName)
	}
	if again, status := resolveOfflineLogin(request); status != offlineVerified || again != got {
		t.Fatal("repeated verification changed the identity")
	}
}

func TestOfflineRejectsTrustChanges(t *testing.T) {
	const self = "33a01a05-65c7-4d26-8bf4-000000000001"
	if got, status := resolveOfflineLogin(func() []byte { b, _ := selfSigned(t, 0, self, "Player", nil); return b }()); status != 0 || got.XUID != "" {
		t.Fatal("full-auth request selected the offline path")
	}
	if _, status := resolveOfflineLogin(func() []byte { b, _ := selfSigned(t, 1, self, "Player", nil); return b }()); status != 0 {
		t.Fatal("guest request selected the offline path")
	}
	request, _ := selfSigned(t, 2, self, "Player", nil)
	broken := append([]byte(nil), request...)
	broken[len(broken)-1] ^= 1
	if got, status := resolveOfflineLogin(broken); status == offlineVerified || got.XUID != "" {
		t.Fatal("tampered client data accepted")
	}
	_, token, client := onlineEnvelope(request)
	start := bytes.Index(request[4:len(request)-len(client)-4], []byte(token))
	if start < 0 || token == "" {
		t.Fatal("missing token in outer member")
	}
	broken = append([]byte(nil), request...)
	sig := 4 + start + strings.LastIndexByte(token, '.') + 1
	broken[sig] = 'A'
	if request[sig] == 'A' {
		broken[sig] = 'B'
	}
	if _, status := resolveOfflineLogin(broken); status != -32 || !bytes.HasSuffix(broken, client) {
		t.Fatalf("tampered token status = %d", status)
	}
	for _, bad := range []string{"", "not-a-uuid", "00000000-0000-0000-0000-000000000000",
		"[" + self + "]", self + "0", "{" + self, strings.Replace(self, "-", "!", 1), strings.Repeat("c", 4096)} {
		request, _ := selfSigned(t, 2, bad, "Player", nil)
		if got, status := resolveOfflineLogin(request); status == offlineVerified || got.XUID != "" {
			t.Fatalf("invalid SelfSignedId %q accepted with status %d", bad, status)
		}
	}
}

func TestOfflineUUIDSpellings(t *testing.T) {
	const self = "33a01a05-65c7-4d26-8bf4-000000000001"
	compact := strings.ReplaceAll(self, "-", "")
	for _, form := range []string{self, strings.ToUpper(self), compact, "{" + compact + "}", "{" + strings.ToUpper(self) + "}", "URN:UUID:" + self} {
		request, _ := selfSigned(t, 2, form, "Player", nil)
		if id, code := resolveOfflineLogin(request); code != offlineVerified || id.SelfSignedID != self ||
			id.XUID != "10799783341309477835" || id.Identity != "36f9f589-9a36-35b5-a2db-4c5655c82b1e" {
			t.Fatalf("unexpected identity for %q: status %d", form, code)
		}
	}
}

func TestOfflineSignedMembers(t *testing.T) {
	const self = "33a01a05-65c7-4d26-8bf4-000000000001"
	generate := func(curve elliptic.Curve) *ecdsa.PrivateKey {
		key, err := ecdsa.GenerateKey(curve, rand.Reader)
		if err != nil {
			t.Fatal(err)
		}
		return key
	}
	key, other := generate(elliptic.P384()), generate(elliptic.P384())
	p256, p521 := generate(elliptic.P256()), generate(elliptic.P521())
	rsaKey, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		t.Fatal(err)
	}
	rsaBytes, err := x509.MarshalPKIXPublicKey(&rsaKey.PublicKey)
	if err != nil {
		t.Fatal(err)
	}
	cpk := login.MarshalPublicKey(&key.PublicKey)
	sign := func(k *ecdsa.PrivateKey, algorithm jose.SignatureAlgorithm, raw string) string {
		t.Helper()
		signer, err := jose.NewSigner(jose.SigningKey{Algorithm: algorithm, Key: k}, nil)
		if err != nil {
			t.Fatal(err)
		}
		jws, err := signer.Sign([]byte(raw))
		if err != nil {
			t.Fatal(err)
		}
		value, err := jws.CompactSerialize()
		if err != nil {
			t.Fatal(err)
		}
		return value
	}
	signed := func(raw string) string { return sign(key, jose.ES384, raw) }
	claims := fmt.Sprintf(`{"cpk":%q,"xid":123}`, cpk)
	payload := fmt.Sprintf(`{"SelfSignedId":%q}`, self)
	token, client := signed(claims), signed(payload)
	wire := func(outer, body string) []byte {
		b := binary.LittleEndian.AppendUint32(nil, uint32(len(outer)))
		b = append(b, outer...)
		b = binary.LittleEndian.AppendUint32(b, uint32(len(body)))
		return append(b, body...)
	}
	request := func(token, body string) []byte {
		return wire(fmt.Sprintf(`{"AuthenticationType":2,"Token":%q}`, token), body)
	}
	check := func(t *testing.T, b []byte, want int) {
		t.Helper()
		got, status := resolveOfflineLogin(b)
		if status != want || (want != offlineVerified && got != (offlineLoginResult{})) ||
			(want == offlineVerified && got.XUID != "10799783341309477835") {
			t.Fatalf("status = %d, want %d, identity present = %t", status, want, got.XUID != "")
		}
	}
	for _, tc := range []struct {
		name, credential, body string
		want                   int
	}{
		{"missing_optional_claims", token, client, 4},
		{"p256_cpk", signed(fmt.Sprintf(`{"cpk":%q}`, login.MarshalPublicKey(&p256.PublicKey))), client, -31},
		{"p521_cpk", signed(fmt.Sprintf(`{"cpk":%q}`, login.MarshalPublicKey(&p521.PublicKey))), client, -31},
		{"rsa_cpk", signed(fmt.Sprintf(`{"cpk":%q}`, base64.StdEncoding.EncodeToString(rsaBytes))), client, -31},
		{"token_algorithm", sign(p256, jose.ES256, claims), client, -31},
		{"client_algorithm", token, sign(p521, jose.ES512, payload), -5},
		{"wrong_token_key", sign(other, jose.ES384, claims), client, -32},
		{"wrong_client_key", token, sign(other, jose.ES384, payload), -5},
		{"missing_cpk", signed("{}"), client, -31},
		{"long_cpk", signed(fmt.Sprintf(`{"cpk":%q}`, strings.Repeat("A", 256))), client, -31},
		{"duplicate_cpk", signed(fmt.Sprintf(`{"cpk":%q,"cpk":%q}`, cpk, cpk)), client, -31},
		{"swapped", client, token, -31},
		{"wrong_member", token, token, -4},
		{"missing_self", token, signed("{}"), -4},
		{"duplicate_self", token, signed(fmt.Sprintf(`{"SelfSignedId":%q,"selfsignedid":%q}`, self, self)), -4},
		{"malformed_self", token, signed(`{"SelfSignedId":12}`), -4},
	} {
		t.Run(tc.name, func(t *testing.T) { check(t, request(tc.credential, tc.body), tc.want) })
	}
	now := time.Now().Unix()
	for _, tc := range []struct {
		name, claim string
		want        int
	}{
		{"valid_times", fmt.Sprintf(`"nbf":%d,"exp":%d`, now-60, now+60), 4},
		{"valid_audience", fmt.Sprintf(`"aud":%q`, multiplayerAudience), 4},
		{"valid_single_audience", fmt.Sprintf(`"aud":[%q]`, multiplayerAudience), 4},
		{"wrong_audience", `"aud":"wrong"`, -34},
		{"mixed_audience", fmt.Sprintf(`"aud":[%q,"other"]`, multiplayerAudience), -34},
		{"null_audience", `"aud":null`, -34},
		{"expired", fmt.Sprintf(`"exp":%d`, now-60), -35},
		{"null_time", `"exp":null`, -35},
		{"future", fmt.Sprintf(`"nbf":%d`, now+60), -36},
		{"invalid_time", `"nbf":"0"`, -36},
		{"duplicate_exp", fmt.Sprintf(`"exp":0,"exp":%d`, now+60), -31},
	} {
		t.Run(tc.name, func(t *testing.T) {
			check(t, request(signed(fmt.Sprintf(`{"cpk":%q,%s}`, cpk, tc.claim)), client), tc.want)
		})
	}
	check(t, wire(fmt.Sprintf(`{"AuthenticationType":2,"Token":%q,"Token":%q}`, token, token), client), 0)
	check(t, request(strings.Repeat("x", 65537), client), 0)
	check(t, request(token, strings.Repeat("x", 1<<20)), 0)
	b := request(token, client)
	for n := range b {
		check(t, b[:n], 0)
	}
	binary.LittleEndian.PutUint32(b, binary.LittleEndian.Uint32(b)+1)
	check(t, b, 0)
}

func TestOfflineDisplayName(t *testing.T) {
	const self = "33a01a05-65c7-4d26-8bf4-000000000001"
	xuid, _ := offlineIdentity(self)
	if name := offlineDisplayName("  Åsa_Test--Name  ", "", self); name != "Åsa Test Name" {
		t.Fatalf("sanitized name = %q", name)
	}
	if name := offlineDisplayName("123abc", "", self); name != "abc" {
		t.Fatalf("leading digits kept: %q", name)
	}
	if name := offlineDisplayName("", "", self); name != "Offline"+xuid[len(xuid)-4:] {
		t.Fatalf("fallback name = %q", name)
	}
	if name := offlineDisplayName(strings.Repeat("a", 40), "", self); len([]rune(name)) != 15 {
		t.Fatalf("long name = %q", name)
	}
}
