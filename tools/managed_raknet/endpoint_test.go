package main

import (
	"bytes"
	"context"
	"encoding/binary"
	"io"
	"net"
	"sync/atomic"
	"testing"
	"time"
)

func TestBindAddress(t *testing.T) {
	for _, host := range []string{"127.0.0.1", "10.1.2.3", "172.31.0.1", "192.168.1.5", "192.0.2.1", "100.64.1.1"} {
		if !validBindAddress(host) {
			t.Fatal(host)
		}
	}
	for _, host := range []string{"", "0.0.0.0", "localhost", "127.0.0.2", "169.254.1.2", "224.0.0.1", "255.255.255.255", "::", "::ffff:127.0.0.1", "10.0.0.1:19132", "10.0.0.1\x00"} {
		if validBindAddress(host) {
			t.Fatal(host)
		}
	}
}

func TestClientIPv4(t *testing.T) {
	for _, ip := range []string{"127.0.0.1", "192.168.0.2", "100.64.0.3", "203.0.113.7", "::ffff:198.51.100.2"} {
		if !validClientIPv4(net.ParseIP(ip)) {
			t.Fatal(ip)
		}
	}
	for _, ip := range []string{"", "0.0.0.0", "169.254.9.9", "224.0.0.1", "255.255.255.255", "::1", "2001:db8::1"} {
		if validClientIPv4(net.ParseIP(ip)) {
			t.Fatal(ip)
		}
	}
}

// Close deliberately doesn't cancel Context. The real RakNet connection
// can also continue to exist after a request to close.
type testConn struct {
	guid   uint64
	ctx    context.Context
	in     chan []byte
	out    chan []byte
	ack    chan int
	closed atomic.Int32
}

func (c *testConn) ClientGUID() uint64       { return c.guid }
func (c *testConn) Context() context.Context { return c.ctx }
func (c *testConn) Close() error             { c.closed.Add(1); return nil }
func (c *testConn) ReadPacket() ([]byte, error) {
	select {
	case b := <-c.in:
		return b, nil
	case <-c.ctx.Done():
		return nil, io.EOF
	}
}
func (c *testConn) Write(b []byte) (int, error) {
	select {
	case c.out <- b:
	case <-c.ctx.Done():
		return 0, io.EOF
	}
	select {
	case n := <-c.ack:
		if n < 0 {
			return 0, io.ErrClosedPipe
		}
		return n, nil
	case <-c.ctx.Done():
		return 0, io.EOF
	}
}

func eventually(t *testing.T, ok func() bool) {
	t.Helper()
	until := time.Now().Add(2 * time.Second)
	for !ok() {
		if time.Now().After(until) {
			t.Fatal("timed out")
		}
		time.Sleep(time.Millisecond)
	}
}

var settings = []byte{0xfe, 6, 0xc1, 1, 0, 0, 8, 0xb1}

func TestAdmissionByProtocol(t *testing.T) {
	legacy := bytes.Clone(settings)
	legacy[7] = 0x91
	single, dual := []uint16{2225}, []uint16{2193, 2225}
	if acceptsSettings(legacy, single) || !acceptsSettings(legacy, dual) ||
		!acceptsSettings(settings, dual) || !acceptsSettings(settings, single) {
		t.Fatal("wrong RakNet admission policy")
	}
	for _, frame := range [][]byte{legacy[:7], append(bytes.Clone(legacy), 0),
		{0xfe, 6, 0xc1, 9, 0, 0, 8, 0x91}, {0xfe, 6, 0xc1, 1, 1, 0, 8, 0x91},
		{0xfe, 6, 0xc1, 1, 0, 0, 8, 0xd3}} {
		if acceptsSettings(frame, dual) {
			t.Fatal("accepted malformed or wrong-lane request")
		}
	}
}

func pending(t *testing.T, e *endpoint) (*peer, *testConn) {
	return pendingGUID(t, e, 42)
}

func pendingGUID(t *testing.T, e *endpoint, guid uint64) (*peer, *testConn) {
	t.Helper()
	ctx, cancel := context.WithCancel(context.Background())
	t.Cleanup(cancel)
	c := &testConn{guid: guid, ctx: ctx, in: make(chan []byte, 2), out: make(chan []byte, 1), ack: make(chan int, 1)}
	if !e.admit(1, c) {
		t.Fatal("admission")
	}
	e.Lock()
	p := e.peers[len(e.peers)-1]
	e.Unlock()
	t.Cleanup(func() { e.drop(p.id) })
	c.in <- settings
	eventually(t, func() bool { return len(p.queued) == 1 })
	return p, c
}

func TestProtocolSet(t *testing.T) {
	all := supportedProtocols[:]
	lab := append([]uint16{589, 594, 618, 622, 630, 649, 662, 671}, all...)
	for _, protocol := range legacy120 {
		request := bytes.Clone(settings)
		binary.BigEndian.PutUint32(request[4:], uint32(protocol))
		if !validProtocols(2193, lab) || !acceptsSettings(request, lab) || acceptsSettings(request, all) ||
			validProtocols(protocol, lab) || validProtocols(2225, []uint16{2225, protocol, protocol}) {
			t.Fatalf("%d must be explicitly selected and never advertised", protocol)
		}
	}
	if validProtocols(2225, []uint16{2225, 617}) {
		t.Fatal("unexpected adjacent protocol admission")
	}
	for protocol, version := range map[uint16]string{1001: "1.26.32", 2168: "1.26.40", 2193: "1.26.50", 2225: "1.26.60"} {
		if advertisedVersion(protocol) != version || !validProtocols(protocol, []uint16{protocol, 712}) ||
			validProtocols(protocol, []uint16{712}) || validProtocols(protocol, []uint16{protocol, 2259}) {
			t.Fatalf("invalid backend policy for %d", protocol)
		}
	}
	if !validProtocols(2193, all) || !validProtocols(2225, all) || validProtocols(819, all) ||
		validProtocols(2193, []uint16{2225}) ||
		validProtocols(2225, []uint16{2225, 2259}) || validProtocols(2225, []uint16{2225, 2225}) {
		t.Fatal("invalid listener policy")
	}
	for _, protocol := range all {
		frame := bytes.Clone(settings)
		binary.BigEndian.PutUint32(frame[4:], uint32(protocol))
		if !acceptsSettings(frame, all) || acceptsSettings(frame, []uint16{2225}) != (protocol == 2225) {
			t.Fatalf("settings policy %d", protocol)
		}
	}
}

func TestTwoPeers(t *testing.T) {
	e := testEndpoint()
	e.status = serverStatus{online: 2, capacity: 2}
	p, c := pending(t, e)
	if e.admit(1, &testConn{guid: 42}) {
		t.Fatal("duplicate GUID")
	}
	q, d := pendingGUID(t, e, 43)
	if e.admit(1, &testConn{guid: 44}) || e.claim(1, 0) != p || e.claim(1, 0) != q || e.claim(1, 0) != nil {
		t.Fatal("capacity or FIFO")
	}
	if e.status.online != 2 || e.status.capacity != 2 {
		t.Fatal("transport admission changed the BDS roster")
	}
	if e.enqueue(p.id, settings) != 1 || e.enqueue(q.id, settings) != 1 {
		t.Fatal("independent tickets")
	}
	<-c.out
	<-d.out
	d.ack <- len(settings)
	eventually(t, func() bool { return e.completed(q.id) == 1 })
	if e.completed(p.id) != 0 || e.receive(p.id, nil) != -1 || e.receive(q.id, make([]byte, 32)) != len(settings) {
		t.Fatal("read failure crossed connections")
	}
	r, _ := pending(t, e)
	c.ack <- -1
	e.expire(r)
	if e.completed(q.id) != 1 || e.claim(1, 0) != nil || d.closed.Load() != 0 {
		t.Fatal("expiry crossed connections")
	}
	s, f := pending(t, e)
	e.stop(2)
	if e.claim(1, 0) != s || e.enqueue(q.id, settings) != 2 {
		t.Fatal("stale stop or slot reuse")
	}
	e.stop(1)
	e.stop(1)
	if e.completed(q.id) != -1 || e.completed(s.id) != -1 || d.closed.Load() != 1 || f.closed.Load() != 1 || e.admit(1, c) {
		t.Fatal("stop did not revoke both peers")
	}
}

func TestRosterCapacityAndNativeDrain(t *testing.T) {
	for _, capacity := range []int{1, 3, 8, 16, 32, 100} {
		e := testEndpoint()
		e.status.capacity = capacity
		ids := make([]uint64, capacity)
		for i := range ids {
			ids[i] = uint64(i + 100)
			p, _ := pendingGUID(t, e, ids[i])
			if e.claim(1) != p {
				t.Fatalf("claim %d of %d", i, capacity)
			}
		}
		if e.admit(1, &testConn{guid: 999}) {
			t.Fatal("exceeded BDS capacity")
		}
		first := e.peers[0].id
		e.drop(first)
		next, _ := pendingGUID(t, e, ids[0])
		if e.claim(1, ids...) != nil || e.claim(1, ids[1:]...) != next {
			t.Fatal("GUID still draining or not reclaimed")
		}
		e.drop(first)
		if e.completed(next.id) != 0 {
			t.Fatal("late drop reached replacement")
		}
		e.status.capacity = 1
		if e.admit(1, &testConn{guid: 999}) || len(e.peers) != capacity {
			t.Fatal("shrinking must not evict existing connections")
		}
		e.stop(1)
	}
}

func testEndpoint() *endpoint {
	return &endpoint{owner: 1, serial: 1, protocols: []uint16{2225}}
}

func connected(t *testing.T, e *endpoint) (*peer, *testConn) {
	t.Helper()
	p, c := pending(t, e)
	if e.claim(0, 0) != nil || e.claim(1, 0) != p || e.claim(1, 0) != nil {
		t.Fatal("claim ownership")
	}
	return p, c
}

func TestClaimExpiry(t *testing.T) {
	e := testEndpoint()
	p, c := pending(t, e)
	e.expire(p)
	if e.claim(1, 0) != nil || c.closed.Load() != 1 {
		t.Fatal("unclaimed slot retained")
	}
	q, d := connected(t, e)
	e.expire(p)
	e.expire(q)
	if e.completed(q.id) != 0 || d.closed.Load() != 0 {
		t.Fatal("stale timer cancelled claim")
	}
}

func TestRejoinDuringNativeDrain(t *testing.T) {
	e := testEndpoint()
	old, _ := connected(t, e)
	e.drop(old.id)
	replacement, conn := pendingGUID(t, e, 42)
	if e.claim(1, 42) != nil || e.claim(1, 42) != nil || conn.closed.Load() != 0 {
		t.Fatal("native drain consumed or closed the replacement")
	}
	other, live := pendingGUID(t, e, 43)
	if e.claim(1, 42) != other || e.claim(1, 42) != nil {
		t.Fatal("reserved GUID blocked an unrelated connection")
	}
	e.drop(old.id)
	e.expire(old)
	if e.claim(1, 43) != replacement || replacement.id == old.id {
		t.Fatal("reconnect did not acquire its own generation after drain")
	}
	frame := make([]byte, len(settings))
	if e.receive(replacement.id, frame) != len(frame) || !bytes.Equal(frame, settings) ||
		e.receive(replacement.id, frame) != 0 || e.completed(other.id) != 0 || live.closed.Load() != 0 {
		t.Fatal("reconnect lost settings, duplicated a read or disturbed the other peer")
	}
}

func TestDeferredRejoinStillExpires(t *testing.T) {
	e := testEndpoint()
	p, conn := pending(t, e)
	if e.claim(1, 42) != nil {
		t.Fatal("claimed a reserved GUID")
	}
	e.expire(p)
	if e.claim(1, 0) != nil || conn.closed.Load() != 1 {
		t.Fatal("deferred reconnect outlived admission timeout")
	}
}

func TestCancelledReaderDoesNotBlockRejoin(t *testing.T) {
	e := testEndpoint()
	other, live := pendingGUID(t, e, 43)
	if e.claim(1, 0) != other {
		t.Fatal("missing resident")
	}
	// Model the interval after Context cancellation but before read returns.
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	old := &testConn{ctx: ctx, guid: 42}
	e.Lock()
	e.serial++
	draining := &peer{id: e.serial, conn: old, claimed: true, done: make(chan struct{}), deadline: time.NewTimer(time.Hour)}
	e.peers = append(e.peers, draining)
	e.Unlock()
	next, _ := pending(t, e)
	e.drop(draining.id)
	if old.closed.Load() != 1 || e.claim(1, 43) != next || e.completed(other.id) != 0 || live.closed.Load() != 0 {
		t.Fatal("late reader blocked rejoin or retired the wrong connection")
	}
}

func TestOrderedWrites(t *testing.T) {
	e := testEndpoint()
	p, c := connected(t, e)
	buf := make([]byte, 32)
	if e.receive(p.id, buf) != len(settings) || !bytes.Equal(buf[:len(settings)], settings) || e.receive(p.id, buf) != 0 {
		t.Fatal("original settings")
	}
	frame := []byte{0xfe, 0xfe, 0}
	if e.enqueue(p.id, frame) != 1 {
		t.Fatal("first enqueue")
	}
	clear(frame)
	if e.enqueue(p.id, settings) != 2 || e.completed(p.id) != 0 {
		t.Fatal("blocked writer reported completion")
	}
	if !bytes.Equal(<-c.out, []byte{0xfe, 0xfe, 0}) {
		t.Fatal("borrowed memory")
	}
	c.ack <- 3
	if !bytes.Equal(<-c.out, settings) || e.completed(p.id) != 1 {
		t.Fatal("out of order")
	}
	c.ack <- len(settings)
	eventually(t, func() bool { return e.completed(p.id) == 2 })
}

func TestRetireWhileWriting(t *testing.T) {
	e := testEndpoint()
	p, c := connected(t, e)
	if e.enqueue(p.id, settings) != 1 || e.enqueue(p.id, settings) != 2 {
		t.Fatal("enqueue")
	}
	<-c.out
	e.drop(p.id)
	q, d := connected(t, e)
	c.ack <- -1
	e.drop(p.id)
	if e.completed(p.id) != -1 || e.receive(p.id, make([]byte, 32)) != -1 || e.enqueue(p.id, settings) != -1 {
		t.Fatal("stale generation")
	}
	if e.enqueue(q.id, settings) != 1 || !bytes.Equal(<-d.out, settings) {
		t.Fatal("replacement")
	}
	d.ack <- len(settings)
	eventually(t, func() bool { return e.completed(q.id) == 1 })
	if len(c.out) != 0 || c.closed.Load() != 1 || d.closed.Load() != 0 {
		t.Fatal("late completion crossed generations")
	}
}

func TestWriteFailure(t *testing.T) {
	for _, n := range []int{1, -1} {
		e := testEndpoint()
		p, c := connected(t, e)
		e.enqueue(p.id, settings)
		<-c.out
		c.ack <- n
		eventually(t, func() bool { return e.completed(p.id) == -1 })
		if c.closed.Load() != 1 {
			t.Fatal("write failure did not close exactly once")
		}
	}
}

func TestWriterBudget(t *testing.T) {
	for _, size := range []int{2, maxFrame} {
		e := testEndpoint()
		p, c := connected(t, e)
		frame := make([]byte, size)
		frame[0] = 0xfe
		count := min(maxPendingFrames, maxPendingBytes/size)
		for i := 1; i <= count; i++ {
			if e.enqueue(p.id, frame) != int64(i) {
				t.Fatal("premature overflow")
			}
			if i == 1 {
				<-c.out
			}
		}
		if e.enqueue(p.id, frame) != -1 || e.completed(p.id) != -1 || c.closed.Load() != 1 {
			t.Fatal("missing limit including in-flight write")
		}
	}
}

func TestReadCapacity(t *testing.T) {
	e := testEndpoint()
	p, c := connected(t, e)
	if e.receive(p.id, make([]byte, len(settings)-1)) != -1 || c.closed.Load() != 1 ||
		e.completed(p.id) != -1 {
		t.Fatal("partial read exposed")
	}
}
