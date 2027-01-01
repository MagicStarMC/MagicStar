package main

import (
	"crypto/sha256"
	"encoding/binary"
	"encoding/json"
	"strconv"
)

// Legacy local accounts must not select a 2259 profile or enter its automatic
// Microsoft account migration table. The same client can move between old versions.
func resolveLegacySelfSigned(request []byte) (result offlineLoginResult, status int) {
	defer func() {
		if recover() != nil {
			result = offlineLoginResult{}
			status = -1
		}
	}()
	if len(request) < 10 || len(request) > 1<<20 {
		return result, 0
	}
	result, status = resolveOfflineLogin(request)
	if status == 0 {
		result, status = legacySelfSignedChain(request)
	}
	if status != offlineVerified {
		return offlineLoginResult{}, status
	}
	sum := sha256.Sum256([]byte("magicstar-legacy-offline-player-v1:" + result.SelfSignedID))
	id := uint64(0xa000000000000000) | (binary.BigEndian.Uint64(sum[:8]) & 0x0fffffffffffffff)
	result.XUID = strconv.FormatUint(id, 10)
	result.Identity = legacyIdentityFromXUID(result.XUID)
	return result, status
}

// A bare chain has no authentication discriminator. Accept only a single
// self-signed entry. Never reinterpret a Full, Guest or token-bearing envelope.
func legacySelfSignedChain(request []byte) (offlineLoginResult, int) {
	var empty offlineLoginResult
	n := int(binary.LittleEndian.Uint32(request))
	if n < 2 || n > 64<<10 || n > len(request)-9 ||
		int(binary.LittleEndian.Uint32(request[4+n:])) != len(request)-8-n {
		return empty, 0
	}
	outer := request[4 : 4+n]
	fields, ok := offlineFields(outer)
	if !ok {
		return empty, 0
	}
	if mode, wrapped := fields["authenticationtype"]; wrapped {
		var cert string
		if string(mode) != "2" || json.Unmarshal(fields["certificate"], &cert) != nil ||
			!(len(fields) == 2 || (len(fields) == 3 && string(fields["token"]) == `""`)) {
			return empty, 0
		}
		outer = []byte(cert)
	}
	if legacyChainLength(outer) != 1 {
		return empty, 0
	}
	var cert struct {
		Chain []string `json:"chain"`
	}
	if json.Unmarshal(outer, &cert) != nil || len(cert.Chain) != 1 {
		return empty, -31
	}
	return verifyOfflineCredential(cert.Chain[0], request[8+n:], chainCredential)
}
