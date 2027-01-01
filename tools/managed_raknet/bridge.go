//go:build managedrak

package main

/*
#include <stdint.h>
*/
import "C"

import "unsafe"

var loopback endpoint

//export MSListenIPv4
func MSListenIPv4(port, advertised C.uint16_t, protocols *C.uint16_t, count C.int, host *C.char, size C.int) C.uint64_t {
	if port == 0 || protocols == nil || count <= 0 || int(count) > maxListenerProtocols || host == nil || size < 7 || size > 15 {
		return 0
	}
	allowed := make([]uint16, int(count))
	for i, protocol := range unsafe.Slice(protocols, int(count)) {
		allowed[i] = uint16(protocol)
	}
	return C.uint64_t(loopback.startProtocols(C.GoStringN(host, size), uint16(port), uint16(advertised), allowed))
}

//export MSListenProtocol
func MSListenProtocol(port, protocol C.uint16_t) C.uint64_t {
	if port == 0 {
		return 0
	}
	return C.uint64_t(loopback.start(uint16(port), uint16(protocol)))
}

//export MSStop
func MSStop(owner C.uint64_t) { loopback.stop(uint64(owner)) }

//export MSSetOnline
func MSSetOnline(owner C.uint64_t, online C.int) { loopback.setOnline(uint64(owner), int(online)) }

//export MSSetServerStatus
func MSSetServerStatus(owner C.uint64_t, online, capacity, gameType C.int, name *C.char, nameLen C.int, world *C.char, worldLen C.int) {
	if name == nil || nameLen <= 0 || nameLen > 256 || world == nil || worldLen < 0 || worldLen > 256 {
		return
	}
	var mode string
	switch gameType {
	case 0:
		mode = "Survival"
	case 1:
		mode = "Creative"
	case 2:
		mode = "Adventure"
	case 6:
		mode = "Spectator"
	default:
		return
	}
	loopback.setServerStatus(uint64(owner), serverStatus{
		online: int(online), capacity: int(capacity), mode: mode,
		name: C.GoStringN(name, nameLen), world: C.GoStringN(world, worldLen),
	})
}

//export MSClaim
func MSClaim(owner C.uint64_t, guid *C.uint64_t) C.uint64_t {
	return MSClaimExcept(owner, 0, guid)
}

//export MSClaimExcept
func MSClaimExcept(owner, reservedGUID C.uint64_t, guid *C.uint64_t) C.uint64_t {
	if guid == nil {
		return 0
	}
	p := loopback.claim(uint64(owner), uint64(reservedGUID))
	if p == nil {
		return 0
	}
	*guid = C.uint64_t(p.conn.ClientGUID())
	return C.uint64_t(p.id)
}

//export MSClaimAvailable
func MSClaimAvailable(owner C.uint64_t, reserved *C.uint64_t, count C.int, guid *C.uint64_t) C.uint64_t {
	if guid == nil || count < 0 || count > maxManagedPeers || (count > 0 && reserved == nil) {
		return 0
	}
	// Borrow the scheduler's snapshot for this call only.
	p := loopback.claim(uint64(owner), unsafe.Slice((*uint64)(unsafe.Pointer(reserved)), int(count))...)
	if p == nil {
		return 0
	}
	*guid = C.uint64_t(p.conn.ClientGUID())
	return C.uint64_t(p.id)
}

//export MSDrop
func MSDrop(id C.uint64_t) { loopback.drop(uint64(id)) }

//export MSCompleted
func MSCompleted(id C.uint64_t) C.int64_t {
	return C.int64_t(loopback.completed(uint64(id)))
}

//export MSRead
func MSRead(id C.uint64_t, dst unsafe.Pointer, capacity C.int) C.int {
	if dst == nil || capacity < 1 || capacity > maxFrame {
		return -1
	}
	return C.int(loopback.receive(uint64(id), unsafe.Slice((*byte)(dst), int(capacity))))
}

//export MSEnqueue
func MSEnqueue(id C.uint64_t, src unsafe.Pointer, size C.int) C.int64_t {
	if src == nil || size < 2 || size > maxFrame {
		return -1
	}
	return C.int64_t(loopback.enqueue(uint64(id), unsafe.Slice((*byte)(src), int(size))))
}
