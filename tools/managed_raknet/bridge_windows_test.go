//go:build windows && managedrak

package main

import (
	"bytes"
	"encoding/binary"
	"net"
	"os"
	"path/filepath"
	"runtime"
	"syscall"
	"testing"
	"time"
	"unsafe"

	"github.com/sandertv/go-raknet"
)

// Cross the actual C ABI. The TCP control socket is not a NetherNet client.
func TestLoopbackDLL(t *testing.T) {
	path := os.Getenv("MSRAK_DLL")
	if path == "" {
		t.Skip("set MSRAK_DLL to the absolute path of the built transport")
	}
	if !filepath.IsAbs(path) {
		t.Fatal("expected absolute DLL path")
	}
	dll, err := syscall.LoadDLL(path)
	if err != nil {
		t.Fatal(err)
	}
	// Go shared libraries must remain loaded until process exit.
	call := func(name string, args ...uintptr) uintptr {
		v, _, _ := dll.MustFindProc(name).Call(args...)
		return v
	}
	tcp, err := net.Listen("tcp4", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer tcp.Close()
	addr := tcp.Addr().String()
	port := uintptr(tcp.Addr().(*net.TCPAddr).Port)
	busy, err := net.ListenPacket("udp4", addr)
	if err != nil {
		t.Fatal(err)
	}
	if call("MSListenProtocol", port, 2225) != 0 {
		t.Fatal("occupied port accepted")
	}
	busy.Close()
	var stale, oldOwner uintptr
	// Test the actual DLL with the same sets passed by the native listener.
	// An older transport can have all exports and still reject the full set.
	for round, extra := range [][]uint16{nil, nil, {671}, legacy120[:]} {
		if call("MSListenProtocol", port, 2259) != 0 {
			t.Fatal("NetherNet protocol advertised on RakNet")
		}
		var owner uintptr
		if round == 0 {
			owner = call("MSListenProtocol", port, 2225)
		} else {
			allowed := append([]uint16(nil), supportedProtocols[:]...)
			allowed = append(allowed, extra...)
			var pin runtime.Pinner
			pin.Pin(&allowed[0])
			ptr := uintptr(unsafe.Pointer(&allowed[0]))
			host := []byte("127.0.0.1")
			pin.Pin(&host[0])
			listen := func(p, count uintptr) uintptr {
				return call("MSListenIPv4", port, 2193, p, count, uintptr(unsafe.Pointer(&host[0])), uintptr(len(host)))
			}
			if listen(ptr, 1) != 0 || listen(0, 1) != 0 {
				t.Fatal("invalid protocol set")
			}
			owner = listen(ptr, uintptr(len(allowed)))
			clear(allowed[:])
			pin.Unpin()
		}
		if owner == 0 || owner == oldOwner || call("MSListenProtocol", port, 2225) != 0 {
			t.Fatalf("listener ownership failed for round %d, extra protocols %v", round, extra)
		}
		defer call("MSStop", owner)
		call("MSStop", oldOwner)
		setStatus := func(token, online, capacity, mode uintptr) {
			server, level := []byte("Test;世界"), []byte("Map\nOne")
			var pin runtime.Pinner
			pin.Pin(&server[0])
			pin.Pin(&level[0])
			defer pin.Unpin()
			call("MSSetServerStatus", token, online, capacity, mode,
				uintptr(unsafe.Pointer(&server[0])), uintptr(len(server)),
				uintptr(unsafe.Pointer(&level[0])), uintptr(len(level)))
			clear(server)
			clear(level)
		}
		checkOnline := func(want, capacity, mode string) {
			t.Helper()
			pong, err := raknet.PingTimeout(addr, 3*time.Second)
			fields := bytes.Split(pong, []byte(";"))
			if err != nil || len(fields) != 13 || string(fields[1]) != "Test 世界" ||
				string(fields[4]) != want || string(fields[5]) != capacity || string(fields[7]) != "Map One" ||
				string(fields[8]) != mode || string(fields[9]) != "1" {
				t.Fatalf("expected %s/%s %s, got %q (%v)", want, capacity, mode, pong, err)
			}
		}
		// Both active players can be on NetherNet. No RakNet slot has been claimed.
		setStatus(owner, 2, 10, 1)
		checkOnline("2", "10", "Creative")
		setStatus(owner, 1, 10, 2)
		checkOnline("1", "10", "Adventure")
		setStatus(owner, 3, 10, 2)
		setStatus(oldOwner, 0, 5, 0)
		call("MSSetOnline", oldOwner, 2)
		setStatus(owner, 0, 0, 1)
		checkOnline("3", "10", "Adventure")
		call("MSSetOnline", owner, 0)
		checkOnline("0", "10", "Adventure")
		call("MSSetOnline", owner, 4)
		checkOnline("4", "10", "Adventure")
		setStatus(owner, 4, 12, 0)
		checkOnline("4", "12", "Survival")
		if round == 0 {
			setStatus(owner, 0, 32, 0)
			checkManagedRoster(t, addr, owner, call)
			setStatus(owner, 4, 12, 0)
		}
		for i := -1; i < 2+len(extra); i++ {
			c, err := raknet.DialTimeout(addr, 4*time.Second)
			if err != nil {
				t.Fatal(err)
			}
			defer c.Close()
			var guid uint64
			var pinned runtime.Pinner
			pinned.Pin(&guid)
			defer pinned.Unpin()
			claim := func(o uintptr) uintptr { return call("MSClaim", o, uintptr(unsafe.Pointer(&guid))) }
			if claim(owner) != 0 {
				t.Fatal("claim before settings")
			}
			settings := []byte{0xfe, 6, 0xc1, 1, 0, 0, 8, 0xb1}
			if i < 0 {
				denied := [...]uint32{2193, 671, 622, 617}
				binary.BigEndian.PutUint32(settings[4:], denied[round])
			} else if i == 0 && round != 0 {
				binary.BigEndian.PutUint32(settings[4:], 2193)
			} else if i >= 2 {
				binary.BigEndian.PutUint32(settings[4:], uint32(extra[i-2]))
			}
			if _, err = c.Write(settings); err != nil {
				t.Fatal(err)
			}
			if i < 0 {
				select {
				case <-c.Context().Done():
				case <-time.After(5 * time.Second):
					t.Fatal("unexpected protocol retained")
				}
				if claim(owner) != 0 {
					t.Fatal("wrong protocol admitted")
				}
				continue
			}
			deadline := time.Now().Add(3 * time.Second)
			var id uintptr
			for id == 0 && time.Now().Before(deadline) {
				if claim(oldOwner) != 0 {
					t.Fatal("stale claim")
				}
				if call("MSClaimExcept", owner, uintptr(c.ClientGUID()), uintptr(unsafe.Pointer(&guid))) != 0 || guid != 0 {
					t.Fatal("reserved GUID was consumed during native drain")
				}
				if i == 0 {
					id = claim(owner)
				} else {
					id = call("MSClaimExcept", owner, uintptr(c.ClientGUID()^1), uintptr(unsafe.Pointer(&guid)))
				}
				time.Sleep(time.Millisecond)
			}
			if id == 0 || id == stale || claim(owner) != 0 || guid == 0 || guid != c.ClientGUID() {
				t.Fatal("wrong peer")
			}
			checkOnline("4", "12", "Survival")
			call("MSDrop", stale)
			if int64(call("MSCompleted", stale)) != -1 || call("MSCompleted", id) != 0 {
				t.Fatal("stale ownership")
			}
			buf := make([]byte, 65536)
			pinned.Pin(&buf[0])
			ptr := uintptr(unsafe.Pointer(&buf[0]))
			if int32(call("MSRead", stale, ptr, uintptr(len(buf)))) != -1 {
				t.Fatal("stale read")
			}
			for index, packet := range [][]byte{settings, append([]byte{0xfe}, bytes.Repeat([]byte{0, 0xff, 17}, 8000)...)} {
				if index > 0 {
					if _, err = c.Write(packet); err != nil {
						t.Fatal(err)
					}
				}
				deadline = time.Now().Add(3 * time.Second)
				var n int32
				for n == 0 && time.Now().Before(deadline) {
					n = int32(call("MSRead", id, ptr, uintptr(len(buf))))
					time.Sleep(time.Millisecond)
				}
				if int(n) != len(packet) || !bytes.Equal(buf[:n], packet) {
					t.Fatalf("inbound length %d", n)
				}
				if index == 0 {
					n = int32(copy(buf, []byte{0xfe, 12, 0x8f, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0}))
				} else {
					buf[1] ^= 0x55
				}
				ticket := uintptr(index + 1)
				if int64(call("MSEnqueue", stale, ptr, uintptr(n))) != -1 || call("MSEnqueue", id, ptr, uintptr(n)) != ticket {
					t.Fatal("write routing")
				}
				want := bytes.Clone(buf[:n])
				clear(buf[:n])
				got, err := c.ReadPacket()
				if err != nil || !bytes.Equal(want, got) || (index == 0 && !validSettingsReply(got)) {
					t.Fatal("return path")
				}
				deadline = time.Now().Add(time.Second)
				for call("MSCompleted", id) != ticket {
					if time.Now().After(deadline) {
						t.Fatal("write completion missing")
					}
					time.Sleep(time.Millisecond)
				}
			}
			if i == 0 {
				call("MSDrop", id)
			}
			c.Close()
			deadline = time.Now().Add(5 * time.Second)
			for int64(call("MSCompleted", id)) >= 0 && time.Now().Before(deadline) {
				time.Sleep(time.Millisecond)
			}
			if int64(call("MSCompleted", id)) != -1 {
				t.Fatal("peer not retired")
			}
			stale = id
		}
		call("MSStop", owner)
		oldOwner = owner
	}
	control, err := net.DialTimeout("tcp4", addr, time.Second)
	if err != nil {
		t.Fatal(err)
	}
	control.Close()
}

func checkManagedRoster(t *testing.T, addr string, owner uintptr, call func(string, ...uintptr) uintptr) {
	var pin runtime.Pinner
	defer pin.Unpin()
	var guid uint64
	var reserved [32]uint64
	pin.Pin(&guid)
	pin.Pin(&reserved[0])
	claim := func(n int) uintptr {
		return call("MSClaimAvailable", owner, uintptr(unsafe.Pointer(&reserved[0])), uintptr(n), uintptr(unsafe.Pointer(&guid)))
	}
	var ids [32]uintptr
	for i := range ids {
		c, err := raknet.DialTimeout(addr, 2*time.Second)
		if err != nil {
			t.Fatal(err)
		}
		defer c.Close()
		reserved[i] = c.ClientGUID()
		if _, err := c.Write(settings); err != nil {
			t.Fatal(err)
		}
		eventually(t, func() bool {
			if claim(i+1) != 0 {
				t.Fatal("claimed a reserved route")
			}
			ids[i] = claim(i)
			return ids[i] != 0
		})
		if guid != reserved[i] {
			t.Fatal("wrong GUID")
		}
		for _, id := range ids[:i+1] {
			if call("MSCompleted", id) != 0 {
				t.Fatalf("lost survivor at %d", i+1)
			}
		}
	}
	for _, id := range ids {
		call("MSDrop", id)
		if int64(call("MSCompleted", id)) != -1 {
			t.Fatal("slot retained after drop")
		}
	}
}
