// BDS owns Bedrock login and encryption.
package main

import (
	"bytes"
	"context"
	"encoding/binary"
	"fmt"
	"io"
	"net"
	"net/netip"
	"slices"
	"strings"
	"sync"
	"time"

	"github.com/sandertv/go-raknet"
)

const (
	maxFrame         = 4 << 20
	maxManagedPeers  = 128 // IngressConnections::Capacity
	maxPendingBytes  = 16 << 20
	maxPendingFrames = 256
	settingsTimeout  = 5 * time.Second
	// RakCloseDrain may need five seconds from the first native loss
	// observation. Leave room for the scheduler on both sides of that drain.
	nativeClaimTimeout = 6 * time.Second
)

type rakConnection interface {
	io.WriteCloser
	Context() context.Context
	ReadPacket() ([]byte, error)
	ClientGUID() uint64
}

type peer struct {
	id                 uint64
	conn               rakConnection
	claimed            bool
	deadline           *time.Timer
	queued             chan []byte
	outbound           chan []byte
	done               chan struct{}
	pendingBytes       int
	submitted, written int64
}

type endpoint struct {
	sync.Mutex
	listener      *raknet.Listener
	advertised    uint16
	status        serverStatus
	owner, serial uint64
	peers         []*peer // admission order
	protocols     []uint16
}

var supportedProtocols = [...]uint16{685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827, 844, 859, 860, 898, 924, 944, 975, 1001, 2168, 2193, 2225}

func (e *endpoint) start(port, protocol uint16) uint64 {
	if protocol == 2225 {
		return e.startProtocols("127.0.0.1", port, protocol, []uint16{2225})
	}
	return e.startProtocols("127.0.0.1", port, protocol, []uint16{2225, protocol})
}

var legacy120 = [...]uint16{589, 594, 618, 622, 630, 649, 662, 671}

const maxListenerProtocols = len(supportedProtocols) + len(legacy120)

func isLegacy120(protocol uint16) bool {
	return slices.Contains(legacy120[:], protocol)
}

func advertisedVersion(protocol uint16) string {
	switch protocol {
	case 1001:
		return "1.26.32"
	case 2168:
		return "1.26.40"
	case 2193:
		return "1.26.50"
	case 2225:
		return "1.26.60"
	}
	return ""
}

func validProtocols(advertised uint16, protocols []uint16) bool {
	if advertisedVersion(advertised) == "" || len(protocols) > maxListenerProtocols ||
		!slices.Contains(protocols, advertised) {
		return false
	}
	for i, protocol := range protocols {
		if (!isLegacy120(protocol) && !slices.Contains(supportedProtocols[:], protocol)) || slices.Contains(protocols[:i], protocol) {
			return false
		}
	}
	return true
}

func validBindAddress(host string) bool {
	ip, err := netip.ParseAddr(host)
	return err == nil && ip.Is4() && (host == "127.0.0.1" || ip.IsGlobalUnicast())
}

// NAT can forward a public client to a private listener. Authentication and
// allow-list checks belong to BDS, independent of the client's address range.
func validClientIPv4(ip net.IP) bool {
	v4 := ip.To4()
	return v4 != nil && (v4.IsLoopback() || v4.IsGlobalUnicast())
}

func (e *endpoint) startProtocols(host string, port, protocol uint16, protocols []uint16) uint64 {
	if !validBindAddress(host) || !validProtocols(protocol, protocols) {
		return 0
	}
	e.Lock()
	defer e.Unlock()
	if e.listener != nil || e.serial == ^uint64(0) {
		return 0
	}
	l, err := raknet.Listen(fmt.Sprintf("%s:%d", host, port))
	if err != nil {
		return 0
	}
	e.protocols = slices.Clone(protocols)
	e.serial++
	e.owner, e.listener = e.serial, l
	// Wait for the level's first snapshot instead of announcing slot capacity.
	e.advertised, e.status = protocol, serverStatus{}
	go e.accept(l, e.owner)
	return e.owner
}

type serverStatus struct {
	online, capacity  int
	name, world, mode string
}

func listField(value string) string {
	return strings.Map(func(r rune) rune {
		if r == ';' || r < ' ' || r == 0x7f {
			return ' '
		}
		return r
	}, value)
}

// The roster is level-wide. BDS enforces the combined limit across transports.
func (e *endpoint) setServerStatus(owner uint64, next serverStatus) {
	e.Lock()
	defer e.Unlock()
	if owner == 0 || owner != e.owner || next.online < 0 || next.capacity <= 0 || next == e.status {
		return
	}
	e.publishStatusLocked(next)
}

func (e *endpoint) setOnline(owner uint64, online int) {
	e.Lock()
	defer e.Unlock()
	if owner != 0 && owner == e.owner && online >= 0 && online != e.status.online {
		next := e.status
		next.online = online
		e.publishStatusLocked(next)
	}
}

func (e *endpoint) publishStatusLocked(next serverStatus) {
	version := advertisedVersion(e.advertised)
	l := e.listener
	bound := l.Addr().(*net.UDPAddr).Port
	// The field after the mode is the discovery flag, not a numeric game type.
	l.PongData([]byte(fmt.Sprintf("MCPE;%s;%d;%s;%d;%d;%d;%s;%s;1;%d;%d;",
		listField(next.name), e.advertised, version, next.online, next.capacity, l.ID(),
		listField(next.world), next.mode, bound, bound)))
	e.status = next
}

func (e *endpoint) accept(l *raknet.Listener, owner uint64) {
	for {
		c, err := l.Accept()
		if err != nil {
			e.stop(owner)
			return
		}
		conn, ok := c.(rakConnection)
		remote, udp := c.RemoteAddr().(*net.UDPAddr)
		if !ok || !udp || !validClientIPv4(remote.IP) || !e.admit(owner, conn) {
			c.Close()
		}
	}
}

func (e *endpoint) admit(owner uint64, conn rakConnection) bool {
	e.Lock()
	defer e.Unlock()
	guid := conn.ClientGUID()
	if owner == 0 || e.owner != owner || guid == 0 || guid == ^uint64(0) || e.serial == ^uint64(0) {
		return false
	}
	// Context cancellation may beat the reader's deferred drop. Retire only
	// completed transports, leaving live duplicates and native ownership alone.
	for i := len(e.peers) - 1; i >= 0; i-- {
		active := e.peers[i]
		if active.conn.Context().Err() != nil {
			e.retireLocked(active)
		} else if active.conn.ClientGUID() == guid {
			return false
		}
	}
	limit := e.status.capacity
	if limit == 0 {
		// Bound admission before the first BDS status snapshot.
		limit = 2
	}
	if len(e.peers) >= min(limit, maxManagedPeers) {
		return false
	}
	e.serial++
	p := &peer{id: e.serial, conn: conn, queued: make(chan []byte, 8),
		outbound: make(chan []byte, maxPendingFrames), done: make(chan struct{})}
	e.peers = append(e.peers, p)
	p.deadline = time.AfterFunc(settingsTimeout, func() { e.expire(p) })
	go e.read(p, e.protocols)
	go e.write(p)
	return true
}

func (e *endpoint) expire(p *peer) {
	e.Lock()
	defer e.Unlock()
	if slices.Contains(e.peers, p) && !p.claimed {
		e.retireLocked(p)
	}
}

func acceptsSettings(frame []byte, protocols []uint16) bool {
	if len(frame) != 8 || !bytes.Equal(frame[:4], []byte{0xfe, 6, 0xc1, 1}) {
		return false
	}
	protocol := binary.BigEndian.Uint32(frame[4:])
	return protocol <= 0xffff && slices.Contains(protocols, uint16(protocol))
}

func (e *endpoint) queueSettings(p *peer, frame []byte) bool {
	e.Lock()
	defer e.Unlock()
	// If the old AfterFunc is already firing, it owns expiry. Resetting a
	// running callback could retire this peer after a successful handoff.
	if !slices.Contains(e.peers, p) || !p.deadline.Stop() {
		return false
	}
	p.deadline.Reset(nativeClaimTimeout)
	p.queued <- frame // First and only producer, with an empty buffered queue.
	return true
}

func (e *endpoint) read(p *peer, protocols []uint16) {
	defer e.drop(p.id)
	var followup *time.Timer
	first := true
	for {
		frame, err := p.conn.ReadPacket()
		if followup != nil {
			if !followup.Stop() {
				return
			}
			followup = nil
		}
		if err != nil || len(frame) < 2 || len(frame) > maxFrame || frame[0] != 0xfe {
			return
		}
		if first {
			if !acceptsSettings(frame, protocols) || !e.queueSettings(p, frame) {
				return
			}
			first = false
			// RakNet keepalives do not advance Bedrock login. Bound the wait
			// for the next batch without reading login data or timing gameplay.
			followup = time.AfterFunc(time.Minute, func() { e.drop(p.id) })
			defer followup.Stop()
			continue
		}
		if !p.queueBatch(frame) {
			return
		}
	}
}

func (p *peer) queueBatch(frame []byte) bool {
	cancelled := p.conn.Context().Done()
	select {
	case <-p.done:
		return false
	case <-cancelled:
		return false
	case p.queued <- frame:
		return true
	default:
	}
	// Only a backed-up native reader needs a timer. Stop it immediately when
	// the queue drains, even on runtimes with asynchronous timer channels.
	timeout := time.NewTimer(5 * time.Second)
	defer timeout.Stop()
	select {
	case p.queued <- frame:
		return true
	case <-p.done:
	case <-cancelled:
	case <-timeout.C:
	}
	return false
}

func (e *endpoint) claim(owner uint64, reserved ...uint64) *peer {
	e.Lock()
	defer e.Unlock()
	if owner != e.owner {
		return nil
	}
	for _, p := range e.peers {
		// Native teardown can outlive the UDP connection. A reconnect must
		// keep its settings and admission deadline until that route is gone.
		if !p.claimed && len(p.queued) != 0 && p.conn.Context().Err() == nil && !slices.Contains(reserved, p.conn.ClientGUID()) {
			// An expiry callback may already be waiting for this lock.
			if !p.deadline.Stop() {
				continue
			}
			p.claimed = true
			return p
		}
	}
	return nil
}

func (e *endpoint) peerLocked(id uint64) *peer {
	for _, p := range e.peers {
		if p.id == id {
			return p
		}
	}
	return nil
}

func (e *endpoint) claimedLocked(id uint64) *peer {
	p := e.peerLocked(id)
	if p == nil || !p.claimed || p.conn.Context().Err() != nil {
		return nil
	}
	return p
}

func (e *endpoint) receive(id uint64, dst []byte) int {
	e.Lock()
	defer e.Unlock()
	p := e.claimedLocked(id)
	if p == nil {
		return -1
	}
	select {
	case frame := <-p.queued:
		if len(frame) > len(dst) {
			e.retireLocked(p)
			return -1
		}
		return copy(dst, frame)
	default:
		return 0
	}
}

// The caller owns frame only until this call returns. Count the in-flight
// write against both limits, and never wait for the UDP writer on a BDS thread.
func (e *endpoint) enqueue(id uint64, frame []byte) int64 {
	if len(frame) < 2 || len(frame) > maxFrame || frame[0] != 0xfe {
		return -1
	}
	e.Lock()
	defer e.Unlock()
	p := e.claimedLocked(id)
	if p == nil {
		return -1
	}
	if p.pendingBytes+len(frame) > maxPendingBytes || p.submitted-p.written >= maxPendingFrames {
		e.retireLocked(p)
		return -1
	}
	p.pendingBytes += len(frame)
	p.submitted++
	p.outbound <- bytes.Clone(frame)
	return p.submitted
}

func (e *endpoint) write(p *peer) {
	for {
		select {
		case <-p.done:
			return
		case frame := <-p.outbound:
			if e.completed(p.id) < 0 {
				return
			}
			n, err := p.conn.Write(frame)
			e.Lock()
			if !slices.Contains(e.peers, p) {
				e.Unlock()
				return
			}
			if err != nil || n != len(frame) {
				e.retireLocked(p)
				e.Unlock()
				return
			}
			p.pendingBytes -= n
			p.written++
			e.Unlock()
		}
	}
}

func (e *endpoint) completed(id uint64) int64 {
	e.Lock()
	defer e.Unlock()
	if p := e.claimedLocked(id); p != nil {
		return p.written
	}
	return -1
}

func (e *endpoint) retireLocked(p *peer) {
	i := slices.Index(e.peers, p)
	e.peers = slices.Delete(e.peers, i, i+1)
	p.deadline.Stop()
	close(p.done)
	// The pinned RakNet Close only sets a timestamp. Its Context stays
	// live until teardown, so it cannot serve as our revocation signal.
	p.conn.Close()
}

func (e *endpoint) drop(id uint64) {
	e.Lock()
	defer e.Unlock()
	if p := e.peerLocked(id); p != nil {
		e.retireLocked(p)
	}
}

func (e *endpoint) stop(owner uint64) {
	e.Lock()
	if owner == 0 || owner != e.owner {
		e.Unlock()
		return
	}
	l := e.listener
	e.listener, e.owner = nil, 0
	for len(e.peers) != 0 {
		e.retireLocked(e.peers[0])
	}
	e.Unlock()
	if l != nil {
		l.Close()
	}
}

func main() {}
