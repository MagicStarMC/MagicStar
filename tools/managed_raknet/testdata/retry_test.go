package raknet

import (
	"bytes"
	"context"
	"net"
	"sync/atomic"
	"testing"
	"time"

	"github.com/sandertv/go-raknet/internal/message"
)

type dropFirstReply2 struct {
	net.PacketConn
	replies atomic.Int32
}

func (d *dropFirstReply2) ListenPacket(network, address string) (net.PacketConn, error) {
	conn, err := net.ListenPacket(network, address)
	d.PacketConn = conn
	return d, err
}

func (d *dropFirstReply2) WriteTo(p []byte, addr net.Addr) (int, error) {
	if p[0] == message.IDOpenConnectionReply2 && d.replies.Add(1) == 1 {
		return len(p), nil
	}
	return d.PacketConn.WriteTo(p, addr)
}

func TestManagedHandshakeRetry(t *testing.T) {
	loss := new(dropFirstReply2)
	listener, err := (ListenConfig{UpstreamPacketListener: loss}).Listen("127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer listener.Close()
	ctx, cancel := context.WithTimeout(context.Background(), 4*time.Second)
	defer cancel()
	defer context.AfterFunc(ctx, func() { listener.Close() })()
	client, err := DialContext(ctx, listener.Addr().String())
	if err != nil {
		t.Fatalf("dial after losing first Reply2 (sent=%d): %v", loss.replies.Load(), err)
	}
	defer client.closeImmediately()
	accepted, err := listener.Accept()
	if err != nil {
		t.Fatal(err)
	}
	server := accepted.(*Conn)
	defer server.closeImmediately()
	if loss.replies.Load() < 2 || server.ClientGUID() == 0 || server.ClientGUID() != client.ClientGUID() {
		t.Fatalf("replies=%d server GUID=%x client GUID=%x", loss.replies.Load(), server.ClientGUID(), client.ClientGUID())
	}
	// RakNet does not implement SetReadDeadline.
	exchange := func(from, to *Conn, payload string) {
		t.Helper()
		defer context.AfterFunc(ctx, to.closeImmediately)()
		if _, err := from.Write([]byte(payload)); err != nil {
			t.Fatal(err)
		}
		if got, err := to.ReadPacket(); err != nil || string(got) != payload {
			t.Fatalf("want %q, got %q, err=%v", payload, got, err)
		}
	}
	exchange(client, server, "request")
	exchange(server, client, "response")
	select {
	case extra := <-listener.incoming:
		t.Fatalf("unexpected second accept for GUID %x", extra.ClientGUID())
	default:
	}
}

type reply2Recorder struct {
	net.PacketConn
	replies [][]byte
}

func (r *reply2Recorder) WriteTo(p []byte, _ net.Addr) (int, error) {
	if p[0] == message.IDOpenConnectionReply2 {
		r.replies = append(r.replies, bytes.Clone(p))
	}
	return len(p), nil
}

func TestManagedPendingIdentity(t *testing.T) {
	wire := new(reply2Recorder)
	listener := &Listener{conn: wire, id: 42}
	h := &listenerConnectionHandler{l: listener, cookieSalt: new(atomic.Uint64), previousSalt: new(atomic.Uint64)}
	listener.handler = h
	h.cookieSalt.Store(1)
	h.previousSalt.Store(2)
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 30000}
	req := message.OpenConnectionRequest2{
		ServerAddress:     resolve(&net.UDPAddr{IP: addr.IP, Port: 19132}),
		ServerHasSecurity: true,
		Cookie:            h.cookie(addr, h.cookieSalt.Load()),
		ClientGUID:        -123,
		MTU:               1200,
	}
	conn := newConn(wire, addr, req.MTU, h)
	defer conn.closeImmediately()
	conn.clientGUID = uint64(req.ClientGUID)
	listener.connections.Store(resolve(addr), conn)
	check := func(name string, from net.Addr, packet message.OpenConnectionRequest2, want []byte) {
		t.Helper()
		wire.replies = nil
		before := conn.lastActivity.Load()
		b, err := packet.MarshalBinary()
		if err != nil {
			t.Fatal(err)
		}
		err = listener.handle(b, from)
		if want == nil {
			if len(wire.replies) != 0 {
				t.Errorf("%s: unexpected Reply2", name)
			}
		} else if err != nil || len(wire.replies) != 1 || !bytes.Equal(wire.replies[0], want) {
			t.Errorf("%s: want one matching Reply2, got %x, err=%v", name, wire.replies, err)
		}
		if current, _ := listener.connections.Load(resolve(addr)); current != conn || conn.closing.Load() != 0 {
			t.Fatalf("%s: replaced or closed the connection", name)
		}
		if conn.ClientGUID() != uint64(req.ClientGUID) || conn.mtu != req.MTU {
			t.Fatalf("%s: changed GUID or MTU", name)
		}
		if conn.lastActivity.Load() != before {
			t.Errorf("%s: offline retry refreshed lastActivity", name)
		}
	}
	reply, _ := (&message.OpenConnectionReply2{ServerGUID: listener.id, ClientAddress: resolve(addr), MTU: req.MTU}).MarshalBinary()
	check("pending", addr, req, reply)
	wrongGUID, wrongMTU, wrongCookie := req, req, req
	wrongGUID.ClientGUID--
	wrongMTU.MTU--
	wrongCookie.Cookie++
	check("changed GUID", addr, wrongGUID, nil)
	check("changed MTU", addr, wrongMTU, nil)
	check("invalid cookie", addr, wrongCookie, nil)
	check("other endpoint", &net.UDPAddr{IP: addr.IP, Port: addr.Port + 1}, req, nil)
	h.previousSalt.Store(h.cookieSalt.Load())
	h.cookieSalt.Store(3)
	check("pending after cookie rotation", addr, req, reply)
	h.previousSalt.Store(h.cookieSalt.Load())
	h.cookieSalt.Store(4)
	check("expired cookie", addr, req, nil)
	req.Cookie = h.cookie(addr, h.cookieSalt.Load())
	close(conn.connected)
	check("connected", addr, req, nil)
	before := conn.lastActivity.Load()
	probe, err := (&message.OpenConnectionRequest1{MTU: req.MTU}).MarshalBinary()
	if err != nil {
		t.Fatal(err)
	}
	if err := listener.handle(probe, addr); err != nil || conn.lastActivity.Load() != before {
		t.Fatalf("new probe kept departed endpoint alive: %v", err)
	}
	conn.closeImmediately()
	next, err := req.MarshalBinary()
	if err != nil {
		t.Fatal(err)
	}
	if err := listener.handle(next, addr); err != nil {
		t.Fatal(err)
	}
	current, ok := listener.connections.Load(resolve(addr))
	if !ok || current == conn {
		t.Fatal("new handshake did not acquire the retired address")
	}
	defer current.(*Conn).closeImmediately()
	h.close(conn)
	if active, _ := listener.connections.Load(resolve(addr)); active != current {
		t.Fatal("late close removed the replacement")
	}
}
