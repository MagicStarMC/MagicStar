package main

import (
	"encoding/binary"
	"strings"
	"testing"

	"github.com/sandertv/gophertunnel/minecraft/protocol/login"
)

func TestLegacyIdentityFromXUID(t *testing.T) {
	first := legacyIdentityFromXUID("123")
	if first != legacyIdentityFromXUID("123") || len(first) != 36 || first[14] != '3' ||
		!strings.ContainsRune("89ab", rune(first[19])) || first == legacyIdentityFromXUID("124") {
		t.Fatal("legacy identity must be a deterministic RFC 4122 version 3 UUID")
	}
}

func TestPutLegacyIdentityFieldClearsAndTerminates(t *testing.T) {
	field := []byte("stale-data")
	putLegacyIdentityField(field, "new")
	if string(field[:4]) != "new\x00" {
		t.Fatalf("field omitted terminator: %q", field)
	}
	for _, b := range field[4:] {
		if b != 0 {
			t.Fatalf("field retained stale bytes: %q", field)
		}
	}
	putLegacyIdentityField(field, "")
	if field[0] != 0 {
		t.Fatal("empty field was not cleared")
	}
}

func TestLegacyLoginAccount(t *testing.T) {
	account := login.IdentityData{XUID: "123", DisplayName: "Test Player", Identity: "12345678-1234-4123-8123-123456789abc"}
	if !validLegacyAccount(account) {
		t.Fatal("rejected valid account fields")
	}
	for _, xuid := range []string{"", "0", "-1", "+1", "0123", "12a", "18446744073709551616"} {
		bad := account
		bad.XUID = xuid
		if validLegacyAccount(bad) {
			t.Fatal("accepted invalid XUID")
		}
	}
	for _, name := range []string{"", "Test\x00Player", "Test\nPlayer"} {
		bad := account
		bad.DisplayName = name
		if validLegacyAccount(bad) {
			t.Fatal("accepted invalid display name")
		}
	}
	account.Identity = "00000000-0000-0000-0000-000000000000"
	if validLegacyAccount(account) {
		t.Fatal("accepted nil UUID")
	}
}

func TestLegacyLoginRejectsUnverifiedIdentity(t *testing.T) {
	for _, sample := range []struct {
		outer string
		want  int
	}{
		{`{"chain":[]}`, legacyInvalid},
		{`{"chain":[null]}`, legacyInvalid},
		{`{"chain":["a","","c"]}`, legacyInvalid},
		{`{"chain":["a","b","c","d"]}`, legacyInvalid},
		{`{"chain":["a"],"chain":["b"]}`, legacyInvalid},
		{`{"chain":["a"]}{}`, legacyInvalid},
		{`{"chain":["sample"]}`, legacyUnsignedIdentity},
		{`{"chain":["one","two","three"]}`, legacyChainRejected},
		{`{"chain":["one","two","three"],"Token":"sample"}`, legacyInvalid},
		{`{"Token":"sample"}`, legacyInvalid},
	} {
		request := binary.LittleEndian.AppendUint32(nil, uint32(len(sample.outer)))
		request = append(request, sample.outer...)
		request = binary.LittleEndian.AppendUint32(request, 1)
		request = append(request, 'x')
		if got := verifyLegacyLogin(request); got != sample.want {
			t.Fatalf("unexpected legacy result %d, want %d", got, sample.want)
		}
		for n := range request {
			if verifyLegacyLogin(request[:n]) != legacyInvalid {
				t.Fatal("accepted a truncated request")
			}
		}
	}
}
