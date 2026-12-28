package main

/*
#include <stdint.h>
*/
import "C"

import (
	"magicstar/legacylogin/discovery"
	"os"
	"sync"
	"unsafe"
)

// The companion is resident for one BDS process. The HTTP handler sees
// only immutable, copied status JSON, never a pointer into the game.
var announcement struct {
	sync.Mutex
	service *discovery.Discovery
}

//export MSStartDiscoveryV1
func MSStartDiscoveryV1(host C.int, port C.uint16_t, guid C.uint64_t) C.int {
	announcement.Lock()
	defer announcement.Unlock()
	if announcement.service != nil {
		return -1
	}
	raw, err := os.ReadFile("server.properties")
	if err != nil {
		return -1
	}
	props, err := discovery.ReadProperties(raw)
	if err != nil {
		return -1
	}
	service, err := discovery.Open(props, int(host), uint16(port), uint64(guid))
	if err != nil {
		return -1
	}
	if service.Mode() != discovery.Inactive {
		announcement.service = service
	}
	return C.int(service.Mode())
}

//export MSUpdateDiscoveryV1
func MSUpdateDiscoveryV1(input *C.char, size C.int, output *C.char, capacity C.int) C.int {
	if input == nil || size <= 0 || size > 16384 || output == nil || capacity < 0 || capacity > 400 {
		return -1
	}
	announcement.Lock()
	defer announcement.Unlock()
	if announcement.service == nil {
		return -1
	}
	pong, err := announcement.service.Update(unsafe.Slice((*byte)(unsafe.Pointer(input)), int(size)))
	if err != nil || len(pong) > int(capacity) {
		return -1
	}
	copy(unsafe.Slice((*byte)(unsafe.Pointer(output)), int(capacity)), pong)
	return C.int(len(pong))
}

//export MSStopDiscoveryV1
func MSStopDiscoveryV1() {
	announcement.Lock()
	defer announcement.Unlock()
	if announcement.service != nil {
		announcement.service.Close()
		announcement.service = nil
	}
}
