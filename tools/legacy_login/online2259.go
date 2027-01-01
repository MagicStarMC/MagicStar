package main

/*
#include <stdint.h>
*/
import "C"

import (
	"bytes"
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rsa"
	"crypto/sha256"
	"encoding/base64"
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"strconv"
	"strings"
	"sync/atomic"
	"time"
	"unicode"
	"unsafe"

	"github.com/coreos/go-oidc/v3/oidc"
	"github.com/go-jose/go-jose/v4"
	"github.com/go-jose/go-jose/v4/jwt"
	"github.com/google/uuid"
	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/login"
	"github.com/sandertv/gophertunnel/minecraft/service"
)

// Offline logins are admitted with a local identity derived only from the
// client's canonical SelfSignedId. The 0x9 prefix puts values above INT64_MAX.
// It is a local convention, not a guarantee against XUID collisions.
const offlineVerified = 4

type offlineLoginResult struct {
	XUID, DisplayName, PublicKey, Identity, SelfSignedID string
}

func offlineIdentity(selfSignedID string) (xuid, identity string) {
	sum := sha256.Sum256([]byte("magicstar-offline-player-v1:" + strings.ToLower(selfSignedID)))
	value := uint64(0x9000000000000000) | (binary.BigEndian.Uint64(sum[:8]) & 0x0fffffffffffffff)
	xuid = strconv.FormatUint(value, 10)
	return xuid, legacyIdentityFromXUID(xuid)
}

func canonicalOfflineID(raw string) (string, bool) {
	if len(raw) >= 9 && strings.EqualFold(raw[:9], "urn:uuid:") {
		raw = raw[9:]
	}
	if strings.HasPrefix(raw, "{") && strings.HasSuffix(raw, "}") {
		raw = raw[1 : len(raw)-1]
	}
	if len(raw) != 32 && len(raw) != 36 {
		return "", false
	}
	id, err := uuid.Parse(raw)
	if err != nil || id == uuid.Nil {
		return "", false
	}
	return id.String(), true
}

// Keep the player-visible name close to the client's claim but within the
// characters a Bedrock player name can carry. Invalid input falls back to a
// deterministic local name so the identity never depends on unverified text.
func offlineDisplayName(tokenName, clientName, selfSignedID string) string {
	sanitize := func(raw string) string {
		var b strings.Builder
		space := false
		for _, r := range strings.TrimSpace(raw) {
			if unicode.IsLetter(r) || unicode.IsDigit(r) {
				b.WriteRune(r)
				space = false
			} else if (r == ' ' || r == '_' || r == '-') && !space && b.Len() > 0 {
				b.WriteByte(' ')
				space = true
			}
		}
		return strings.TrimSpace(b.String())
	}
	for _, candidate := range []string{tokenName, clientName} {
		name := sanitize(candidate)
		if r := []rune(name); len(r) > 15 {
			name = strings.TrimSpace(string(r[:15]))
		}
		r := []rune(name)
		for len(r) > 0 && !unicode.IsLetter(r[0]) {
			r = r[1:]
		}
		name = strings.TrimSpace(string(r))
		if name != "" {
			return name
		}
	}
	xuid, _ := offlineIdentity(selfSignedID)
	return "Offline" + xuid[len(xuid)-4:]
}

// Read only the top-level fields. Reject ambiguity before JSON decoding can
// silently select one of two conflicting identity or time claims.
func offlineFields(payload []byte) (map[string]json.RawMessage, bool) {
	d := json.NewDecoder(bytes.NewReader(payload))
	if first, err := d.Token(); err != nil || first != json.Delim('{') {
		return nil, false
	}
	fields := make(map[string]json.RawMessage)
	for d.More() {
		key, err := d.Token()
		name, ok := key.(string)
		if err != nil || !ok {
			return nil, false
		}
		name = strings.ToLower(name)
		var value json.RawMessage
		if _, seen := fields[name]; seen || d.Decode(&value) != nil {
			return nil, false
		}
		fields[name] = value
	}
	if last, err := d.Token(); err != nil || last != json.Delim('}') {
		return nil, false
	}
	_, err := d.Token()
	return fields, err == io.EOF
}

func offlineClaimStatus(fields map[string]json.RawMessage, now time.Time) int {
	if raw, ok := fields["aud"]; ok {
		var audience jwt.Audience
		if json.Unmarshal(raw, &audience) != nil || len(audience) != 1 || audience[0] != multiplayerAudience {
			return -34
		}
	}
	seconds := float64(now.UnixNano()) / 1e9
	if raw, ok := fields["exp"]; ok {
		var exp *float64
		if json.Unmarshal(raw, &exp) != nil || exp == nil || seconds >= *exp {
			return -35
		}
	}
	if raw, ok := fields["nbf"]; ok {
		var nbf *float64
		if json.Unmarshal(raw, &nbf) != nil || nbf == nil || seconds < *nbf {
			return -36
		}
	}
	return 0
}

// The cpk claim is only a candidate verification key. Both signed payloads
// must verify with it. A claimed xid never supplies an account identity.
func resolveOfflineLogin(request []byte) (result offlineLoginResult, status int) {
	defer func() {
		if recover() != nil {
			result = offlineLoginResult{}
			status = -1
		}
	}()
	if len(request) < 9 || len(request) > 1<<20 {
		return result, 0
	}
	pos, token, client := onlineEnvelope(request)
	if pos == 0 {
		return result, 0
	}
	return verifyOfflineCredential(token, client, tokenCredential)
}

type offlineCredentialKind int

const (
	tokenCredential offlineCredentialKind = iota
	chainCredential
)

func verifyOfflineCredential(token string, client []byte, kind offlineCredentialKind) (result offlineLoginResult, status int) {
	algorithms := []jose.SignatureAlgorithm{jose.ES384}
	credential, err := jose.ParseSignedCompact(token, algorithms)
	if err != nil {
		return result, -31
	}
	claims, ok := offlineFields(credential.UnsafePayloadWithoutVerification())
	keyField := "cpk"
	if kind == chainCredential {
		keyField = "identitypublickey"
	}
	var cpk string
	var key ecdsa.PublicKey
	if !ok || json.Unmarshal(claims[keyField], &cpk) != nil || len(cpk) > 255 ||
		login.ParsePublicKey(cpk, &key) != nil || key.Curve != elliptic.P384() {
		return result, -31
	}
	if _, err := credential.Verify(&key); err != nil {
		return result, -32
	}
	if status := offlineClaimStatus(claims, time.Now()); status != 0 {
		return result, status
	}
	signed, err := jose.ParseSignedCompact(string(client), algorithms)
	if err != nil {
		return result, -5
	}
	payload, err := signed.Verify(&key)
	if err != nil {
		return result, -5
	}
	data, ok := offlineFields(payload)
	var rawID, tokenName, clientName string
	if !ok || json.Unmarshal(data["selfsignedid"], &rawID) != nil {
		return result, -4
	}
	selfSigned, ok := canonicalOfflineID(rawID)
	if !ok {
		return result, -4
	}
	if kind == chainCredential {
		extra, valid := offlineFields(claims["extradata"])
		if !valid || json.Unmarshal(extra["displayname"], &tokenName) != nil {
			return result, -4
		}
	} else {
		_ = json.Unmarshal(claims["xname"], &tokenName)
	}
	_ = json.Unmarshal(data["displayname"], &clientName)
	xuid, identity := offlineIdentity(selfSigned)
	result = offlineLoginResult{
		XUID:         xuid,
		DisplayName:  offlineDisplayName(tokenName, clientName, selfSigned),
		PublicKey:    cpk,
		Identity:     identity,
		SelfSignedID: selfSigned,
	}
	if len(result.XUID) > 31 || len(result.DisplayName) == 0 || len(result.DisplayName) > 63 ||
		len(result.PublicKey) > 255 || len(result.Identity) != 36 || len(result.SelfSignedID) != 36 {
		return offlineLoginResult{}, -4
	}
	return result, offlineVerified
}

const multiplayerAudience = "api://auth-minecraft-services/multiplayer"

type onlineKeys struct {
	verifier *oidc.IDTokenVerifier
	expires  time.Time
}

var activeKeys atomic.Pointer[onlineKeys]
var refreshing atomic.Bool
var retryAfter atomic.Int64

// Only fetch public metadata from discovery, never a URL from a login packet.
func readMetadata(ctx context.Context, url string, dst any) error {
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, url, nil)
	if err != nil || req.URL.Scheme != "https" {
		return errors.New("invalid metadata URL")
	}
	client := http.Client{CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }}
	resp, err := client.Do(req)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return errors.New("metadata unavailable")
	}
	return json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(dst)
}

func discoverOnlineKeys(ctx context.Context) (*oidc.IDTokenVerifier, error) {
	discovery, err := service.Discover(ctx, service.ApplicationTypeMinecraftPE, protocol.CurrentVersion)
	if err != nil {
		return nil, err
	}
	var env service.AuthorizationEnvironment
	if err = discovery.Environment(&env); err != nil {
		return nil, err
	}
	if env.Issuer == nil || env.Issuer.Scheme != "https" {
		return nil, errors.New("missing service issuer")
	}
	issuer := env.Issuer.JoinPath().String()
	var cfg oidc.ProviderConfig
	if err = readMetadata(ctx, env.Issuer.JoinPath("/.well-known/openid-configuration").String(), &cfg); err != nil {
		return nil, err
	}
	if cfg.IssuerURL != issuer {
		return nil, errors.New("unexpected service issuer")
	}
	var keys struct {
		Keys []map[string]json.RawMessage `json:"keys"`
	}
	if err = readMetadata(ctx, cfg.JWKSURL, &keys); err != nil {
		return nil, err
	}
	var trusted oidc.StaticKeySet
	for _, fields := range keys.Keys {
		// As in gophertunnel/service, Microsoft publishes x5t in hex rather
		// than base64url. Preserve the fingerprint for JOSE's certificate check.
		var thumb string
		if json.Unmarshal(fields["x5t"], &thumb) == nil && len(thumb) == 40 {
			raw, err := hex.DecodeString(thumb)
			if err != nil {
				return nil, err
			}
			fields["x5t"], _ = json.Marshal(base64.RawURLEncoding.EncodeToString(raw))
		}
		encoded, err := json.Marshal(fields)
		if err != nil {
			return nil, err
		}
		var k jose.JSONWebKey
		if err := json.Unmarshal(encoded, &k); err != nil {
			return nil, err
		}
		if k.Use != "" && k.Use != "sig" {
			continue
		}
		switch k.Key.(type) {
		case *rsa.PublicKey, *ecdsa.PublicKey:
			trusted.PublicKeys = append(trusted.PublicKeys, k.Key)
		}
	}
	if len(trusted.PublicKeys) == 0 {
		return nil, errors.New("missing service keys")
	}
	return oidc.NewVerifier(issuer, &trusted, &oidc.Config{ClientID: multiplayerAudience, SupportedSigningAlgs: cfg.Algorithms}), nil
}

// No HTTP request may block the native Login handler. A stale or missing
// key set never authorises a change to the original request.
//
//export WarmOnlineKeysV1
func WarmOnlineKeysV1() {
	if time.Now().Unix() < retryAfter.Load() || !refreshing.CompareAndSwap(false, true) {
		return
	}
	go func() {
		defer refreshing.Store(false)
		retryAfter.Store(time.Now().Add(time.Minute).Unix())
		ctx, cancel := context.WithTimeout(context.Background(), 12*time.Second)
		defer cancel()
		if v, err := discoverOnlineKeys(ctx); err == nil {
			activeKeys.Store(&onlineKeys{v, time.Now().Add(30 * time.Minute)})
			retryAfter.Store(time.Now().Add(20 * time.Minute).Unix())
		}
	}()
}

// Reject duplicate, unknown and ambiguous fields. InputOffset points just
// past the single digit, so no reserialisation of signed data is needed.
func onlineEnvelope(request []byte) (int, string, []byte) {
	if len(request) < 9 {
		return 0, "", nil
	}
	n := int(binary.LittleEndian.Uint32(request))
	if n < 2 || n > 65536 || n > len(request)-9 {
		return 0, "", nil
	}
	client := request[8+n:]
	if int(binary.LittleEndian.Uint32(request[4+n:])) != len(client) {
		return 0, "", nil
	}
	d := json.NewDecoder(bytes.NewReader(request[4 : 4+n]))
	d.UseNumber()
	if t, e := d.Token(); e != nil || t != json.Delim('{') {
		return 0, "", nil
	}
	var pos int
	var token string
	seen := map[string]bool{}
	for d.More() {
		k, e := d.Token()
		name, ok := k.(string)
		if e != nil || !ok || seen[name] {
			return 0, "", nil
		}
		seen[name] = true
		val, e := d.Token()
		if e != nil {
			return 0, "", nil
		}
		switch name {
		case "AuthenticationType":
			if val != json.Number("2") {
				return 0, "", nil
			}
			pos = 4 + int(d.InputOffset())
		case "Token":
			token, _ = val.(string)
		case "Certificate":
			if _, ok := val.(string); !ok {
				return 0, "", nil
			}
		default:
			return 0, "", nil
		}
	}
	if t, e := d.Token(); e != nil || t != json.Delim('}') {
		return 0, "", nil
	}
	if _, e := d.Token(); e != io.EOF || token == "" || pos == 0 {
		return 0, "", nil
	}
	return pos, token, client
}

// OIDC errors may contain client claims. Only return fixed categories.
// Unrecognised errors (including changes in library wording) still fail closed.
func onlineTokenFailure(err error) int {
	var expired *oidc.TokenExpiredError
	message := err.Error()
	switch {
	case errors.As(err, &expired):
		return -35
	case strings.HasPrefix(message, "oidc: malformed jwt:"):
		return -31
	case strings.HasPrefix(message, "failed to verify signature:"):
		return -32
	case strings.HasPrefix(message, "oidc: id token issued by a different provider"):
		return -33
	case strings.HasPrefix(message, "oidc: expected audience"):
		return -34
	case strings.HasPrefix(message, "oidc: current time "):
		return -36
	default:
		return -3
	}
}

func verifyOnlineRequest(request []byte, verifier *oidc.IDTokenVerifier) int {
	pos, token, client := onlineEnvelope(request)
	if pos == 0 {
		return 0
	}
	if verifier == nil {
		return -2
	}
	id, err := verifier.Verify(context.Background(), token)
	if err != nil {
		return onlineTokenFailure(err)
	}
	var claims struct {
		XUID string `json:"xid"`
		Key  string `json:"cpk"`
		Name string `json:"xname"`
	}
	if id.Claims(&claims) != nil || !validLegacyAccount(login.IdentityData{XUID: claims.XUID, DisplayName: claims.Name, Identity: legacyIdentityFromXUID(claims.XUID)}) {
		return -4
	}
	var key ecdsa.PublicKey
	if login.ParsePublicKey(claims.Key, &key) != nil || key.Curve != elliptic.P384() {
		return -4
	}
	signed, err := jwt.ParseSigned(string(client), []jose.SignatureAlgorithm{jose.ES384})
	if err != nil {
		return -5
	}
	var payload struct{}
	if signed.Claims(&key, &payload) != nil {
		return -5
	}
	return pos
}

//export VerifyOnlineLoginV1
func VerifyOnlineLoginV1(input *C.char, length C.uint32_t) (status C.int) {
	if input == nil || length > 1<<20 {
		return 0
	}
	defer func() {
		if recover() != nil {
			status = -1
		}
	}()
	WarmOnlineKeysV1()
	var v *oidc.IDTokenVerifier
	if keys := activeKeys.Load(); keys != nil && time.Now().Before(keys.expires) {
		v = keys.verifier
	}
	return C.int(verifyOnlineRequest(unsafe.Slice((*byte)(unsafe.Pointer(input)), int(length)), v))
}
