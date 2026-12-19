package main

import (
	"bytes"
	"net"
	"testing"
	"time"

	"github.com/sandertv/go-raknet"
)

// Only the test listener sees TEST-NET-3. All datagrams stay on loopback.
type forwardedClient struct{ net.PacketConn }

func (f *forwardedClient) ListenPacket(network, address string) (net.PacketConn, error) {
	conn, err := net.ListenPacket(network, address)
	if err != nil {
		return nil, err
	}
	f.PacketConn = conn
	return f, nil
}

func (f *forwardedClient) ReadFrom(buf []byte) (int, net.Addr, error) {
	n, source, err := f.PacketConn.ReadFrom(buf)
	if err != nil {
		return n, source, err
	}
	return n, &net.UDPAddr{IP: net.IPv4(203, 0, 113, 7), Port: source.(*net.UDPAddr).Port}, nil
}

func (f *forwardedClient) WriteTo(buf []byte, target net.Addr) (int, error) {
	return f.PacketConn.WriteTo(buf, &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: target.(*net.UDPAddr).Port})
}

func TestForwardedClientSettings(t *testing.T) {
	if !*probeLab {
		t.Skip("requires a loopback UDP socket")
	}
	listener, err := (raknet.ListenConfig{UpstreamPacketListener: new(forwardedClient)}).Listen("127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	e := testEndpoint()
	e.listener = listener
	defer e.stop(1)
	go e.accept(listener, 1)
	c, err := raknet.DialTimeout(listener.Addr().String(), 3*time.Second)
	if err != nil {
		t.Fatal(err)
	}
	defer c.Close()
	if _, err := c.Write(settings); err != nil {
		t.Fatal(err)
	}
	var accepted *peer
	eventually(t, func() bool {
		accepted = e.claim(1, 0)
		return accepted != nil
	})
	frame := make([]byte, len(settings))
	if e.receive(accepted.id, frame) != len(frame) || !bytes.Equal(frame, settings) {
		t.Fatal("forwarded client lost its settings")
	}
}
