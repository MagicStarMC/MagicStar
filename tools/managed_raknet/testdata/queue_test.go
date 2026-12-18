package raknet

import (
	"bytes"
	"context"
	"errors"
	"net"
	"testing"
	"time"
)

func TestManagedReceiveBudget(t *testing.T) {
	var q managedInbox
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	frame := make([]byte, 1<<20)
	for i := 0; i < 16; i++ {
		if err := q.offer(frame); err != nil {
			t.Fatal(err)
		}
	}
	if !errors.Is(q.offer([]byte{1}), errInboxFull) {
		t.Fatal("accepted more than 16 MiB")
	}
	if got, ok := q.Recv(ctx); !ok || len(got) != len(frame) {
		t.Fatal("missing first frame")
	}
	if err := q.offer(frame); err != nil {
		t.Fatalf("read or rejected offer leaked capacity: %v", err)
	}
	cancel()
	if _, ok := q.Recv(ctx); ok {
		t.Fatal("delivered buffered frame after close")
	}
}

// Exercise the listener dispatcher entirely in memory. A slow consumer and
// the resident deliberately share an IP, as two players behind a router do.
func TestManagedQueueIsolation(t *testing.T) {
	listener := &Listener{conn: new(reply2Recorder)}
	h := &listenerConnectionHandler{l: listener}
	listener.handler = h
	add := func(port int) *Conn {
		addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: port}
		c := newConn(listener.conn, addr, 1200, h)
		close(c.connected)
		listener.connections.Store(resolve(addr), c)
		t.Cleanup(c.closeImmediately)
		return c
	}
	slow, resident := add(30001), add(30002)
	for i := 0; i < 4096; i++ {
		if err := slow.handlePacket([]byte{0xfe, byte(i)}); err != nil {
			t.Fatalf("receive slot %d: %v", i, err)
		}
	}
	deliver := func(c *Conn) error {
		var datagram bytes.Buffer
		datagram.Write([]byte{bitFlagDatagram, 0, 0, 0})
		frame := packet{reliability: reliabilityReliableOrdered, content: []byte{0xfe, 42}}
		frame.write(&datagram)
		return listener.handle(datagram.Bytes(), c.raddr)
	}
	result := make(chan error, 1)
	go func() { result <- deliver(slow) }()
	select {
	case err := <-result:
		if err != nil {
			t.Fatalf("local backpressure would trigger an address-wide block: %v", err)
		}
	case <-time.After(time.Second):
		// Release the old blocking implementation before reporting failure.
		_, _ = slow.ReadPacket()
		<-result
		t.Fatal("full inbox stopped the shared listener")
	}
	if _, ok := listener.connections.Load(resolve(slow.raddr)); ok || slow.Context().Err() == nil {
		t.Fatal("full inbox left a reliable stream with a missing frame")
	}
	if err := deliver(resident); err != nil {
		t.Fatal(err)
	}
	if got, err := resident.ReadPacket(); err != nil || !bytes.Equal(got, []byte{0xfe, 42}) {
		t.Fatalf("resident: got %x, err=%v", got, err)
	}
}
