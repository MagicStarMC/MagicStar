//go:build rejoinlab

package main

import (
	"context"
	"fmt"
	"net"
	"sync/atomic"
	"testing"

	"github.com/sandertv/go-raknet"
)

// Drop the first OpenConnectionReply2 on the client side so a successful
// settings exchange requires the actual server DLL to handle a retry.
type rejoinSocket struct {
	net.Conn
	previous net.Addr
	replies  atomic.Int32
}

func (s *rejoinSocket) DialContext(ctx context.Context, network, address string) (net.Conn, error) {
	d := net.Dialer{LocalAddr: s.previous}
	conn, err := d.DialContext(ctx, network, address)
	if err != nil {
		return nil, err
	}
	s.Conn = conn
	return s, nil
}

func (s *rejoinSocket) Read(p []byte) (int, error) {
	for {
		n, err := s.Conn.Read(p)
		if err != nil || n == 0 || p[0] != 0x08 || s.replies.Add(1) != 1 {
			return n, err
		}
	}
}

func TestLabRejoin(t *testing.T) {
	if !*probeLab || !*probePairs {
		t.Skip("requires both slots on an empty isolated server")
	}
	anchor := probeSettings(t, 2225)
	var returning uint64
	var previous net.Addr
	for round := 0; round < 2; round++ {
		for _, protocol := range supportedProtocols {
			if !t.Run(fmt.Sprintf("%d/%d", round, protocol), func(t *testing.T) {
				if returning != 0 {
					raknet.RepeatLastDial()
				}
				var c *raknet.Conn
				if round == 0 {
					c = probeSettings(t, protocol)
				} else {
					socket := &rejoinSocket{previous: previous}
					c = probeSettingsWithDialer(t, protocol, raknet.Dialer{UpstreamDialer: socket})
					if socket.replies.Load() < 2 || c.LocalAddr().String() != previous.String() {
						t.Fatal("did not retry on the previous UDP endpoint")
					}
					t.Logf("%d repeated Reply2 on the same endpoint", protocol)
				}
				previous = c.LocalAddr()
				if returning == 0 {
					returning = c.ClientGUID()
				}
				if returning == 0 || returning == anchor.ClientGUID() || c.ClientGUID() != returning {
					t.Fatal("expected a stable second client distinct from the first")
				}
				if anchor.Context().Err() != nil || c.Context().Err() != nil {
					t.Fatal("lost a transport during rejoin")
				}
			}) {
				t.FailNow()
			}
		}
	}
}
