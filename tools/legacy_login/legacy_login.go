package main

import (
	"bytes"
	"crypto/md5"
	"encoding/binary"
	"encoding/json"
	"io"
	"strconv"
	"strings"
	"unicode"

	"github.com/google/uuid"
	"github.com/sandertv/gophertunnel/minecraft/protocol/login"
)

// Fixed ABI codes. Only legacyVerified carries an authenticated identity.
const (
	legacyInvalid = iota
	legacyUnsignedIdentity
	legacyChainRejected
	legacyClientRejected
	legacyVerified
)

type legacyLoginResult struct {
	XUID        string
	DisplayName string
	PublicKey   string
	Identity    string
}

func putLegacyIdentityField(dst []byte, value string) {
	clear(dst)
	if len(dst) != 0 {
		copy(dst[:len(dst)-1], value)
	}
}

// Decode the single permitted member explicitly. Unmarshalling into a map
// would silently discard duplicate chain keys before the format check.
func legacyChainLength(outer []byte) int {
	d := json.NewDecoder(bytes.NewReader(outer))
	if token, err := d.Token(); err != nil || token != json.Delim('{') {
		return 0
	}
	if key, err := d.Token(); err != nil || key != "chain" {
		return 0
	}
	if token, err := d.Token(); err != nil || token != json.Delim('[') {
		return 0
	}
	n := 0
	for d.More() {
		var entry string
		if n == 3 || d.Decode(&entry) != nil || entry == "" {
			return 0
		}
		n++
	}
	if token, err := d.Token(); err != nil || token != json.Delim(']') {
		return 0
	}
	if token, err := d.Token(); err != nil || token != json.Delim('}') {
		return 0
	}
	if _, err := d.Token(); err != io.EOF {
		return 0
	}
	return n
}

func validLegacyAccount(identity login.IdentityData) bool {
	id, err := strconv.ParseUint(identity.XUID, 10, 64)
	return err == nil && id != 0 && strconv.FormatUint(id, 10) == identity.XUID &&
		identity.Validate() == nil && strings.IndexFunc(identity.DisplayName, unicode.IsControl) < 0
}

func legacyIdentityFromXUID(xuid string) string {
	digest := md5.Sum([]byte("pocket-auth-1-xuid:" + xuid))
	id := uuid.UUID(digest)
	id[6] = (id[6] & 0x0f) | 0x30
	id[8] = (id[8] & 0x3f) | 0x80
	return id.String()
}

func resolveLegacyLogin(request []byte) (result legacyLoginResult, status int) {
	// Keep malformed input and library errors inside the Go call. In particular,
	// error text may contain claims and must never cross the DLL boundary.
	defer func() {
		if recover() != nil {
			result = legacyLoginResult{}
			status = legacyInvalid
		}
	}()
	if len(request) < 10 || len(request) > 1<<20 {
		return result, legacyInvalid
	}
	size := int(binary.LittleEndian.Uint32(request))
	if size < 1 || size > 64<<10 || size > len(request)-9 {
		return result, legacyInvalid
	}
	client := request[4+size:]
	if int(binary.LittleEndian.Uint32(client)) != len(client)-4 {
		return result, legacyInvalid
	}
	// login.Parse also supports a modern envelope. Restrict this call to the
	// legacy chain so its unverified OIDC parsing mode is never selected.
	switch legacyChainLength(request[4 : 4+size]) {
	case 1:
		return result, legacyUnsignedIdentity
	case 3:
		// Only a three-entry chain is eligible for online verification.
	default:
		return result, legacyInvalid
	}
	identity, _, auth, err := login.Parse(request, nil)
	if err != nil {
		if strings.HasPrefix(err.Error(), "parse client data:") || strings.HasPrefix(err.Error(), "validate client data:") {
			return result, legacyClientRejected
		}
		return result, legacyChainRejected
	}
	if !auth.XBOXLiveAuthenticated || auth.PublicKey == nil || !validLegacyAccount(identity) {
		return result, legacyChainRejected
	}
	result = legacyLoginResult{
		XUID:        identity.XUID,
		DisplayName: identity.DisplayName,
		PublicKey:   login.MarshalPublicKey(auth.PublicKey),
		Identity:    legacyIdentityFromXUID(identity.XUID),
	}
	if len(result.XUID) > 31 || len(result.DisplayName) > 63 ||
		len(result.PublicKey) > 255 || len(result.Identity) != 36 {
		return legacyLoginResult{}, legacyChainRejected
	}
	return result, legacyVerified
}

func verifyLegacyLogin(request []byte) int {
	_, status := resolveLegacyLogin(request)
	return status
}
