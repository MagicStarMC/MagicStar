package main

/*
#include <stdint.h>
typedef struct {
    char xuid[32], name[64], key[256], uuid[37];
} LegacyIdentity;
*/
import "C"
import "unsafe"

//export VerifyLegacyLoginV1
func VerifyLegacyLoginV1(input *C.char, length C.uint32_t, out *C.LegacyIdentity) C.int {
	if out == nil || input == nil || length > 1<<20 {
		return legacyInvalid
	}
	*out = C.LegacyIdentity{}
	identity, status := resolveLegacyLogin(unsafe.Slice((*byte)(unsafe.Pointer(input)), int(length)))
	if status != legacyVerified {
		return C.int(status)
	}
	putLegacyIdentityField(unsafe.Slice((*byte)(unsafe.Pointer(&out.xuid[0])), len(out.xuid)), identity.XUID)
	putLegacyIdentityField(unsafe.Slice((*byte)(unsafe.Pointer(&out.name[0])), len(out.name)), identity.DisplayName)
	putLegacyIdentityField(unsafe.Slice((*byte)(unsafe.Pointer(&out.key[0])), len(out.key)), identity.PublicKey)
	putLegacyIdentityField(unsafe.Slice((*byte)(unsafe.Pointer(&out.uuid[0])), len(out.uuid)), identity.Identity)
	return legacyVerified
}
func main() {}
