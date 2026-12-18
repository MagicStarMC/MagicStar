// Compiled only in MagicStar's temporary, pinned go-raknet copy.
package raknet

import (
	"context"
	"errors"
	"sync"
	"sync/atomic"

	"github.com/sandertv/go-raknet/internal/message"
)

var errInboxFull = errors.New("managed RakNet receive queue full")

// The UDP dispatcher is shared by all peers. Never wait for an individual
// reader here, and never drop a frame while keeping a reliable stream alive.
type managedInbox struct {
	once   sync.Once
	frames chan []byte
	bytes  atomic.Int64
}

func (q *managedInbox) channel() chan []byte {
	// Do not allocate the full queue for pending transport handshakes.
	q.once.Do(func() { q.frames = make(chan []byte, 4096) })
	return q.frames
}

func (q *managedInbox) offer(frame []byte) error {
	size := int64(len(frame))
	if q.bytes.Add(size) <= 16<<20 {
		select {
		case q.channel() <- frame:
			return nil
		default:
		}
	}
	q.bytes.Add(-size)
	return errInboxFull
}

func (q *managedInbox) Recv(ctx context.Context) ([]byte, bool) {
	if ctx.Err() != nil {
		return nil, false
	}
	select {
	case <-ctx.Done():
		return nil, false
	case frame := <-q.channel():
		q.bytes.Add(-int64(len(frame)))
		return frame, true
	}
}

func (l *Listener) handleRegistered(c *Conn, b []byte) error {
	if b[0]&(bitFlagDatagram|bitFlagACK|bitFlagNACK) == 0 {
		// A new offline probe from the same UDP endpoint does not prove that
		// the previous peer is alive. Only replay a pending, validated reply.
		if b[0] == message.IDOpenConnectionRequest2 && c.closing.Load() == 0 {
			select {
			case <-c.connected:
			default:
				// A stale retry must neither close this peer nor block its IP.
				_ = l.handler.handleOpenConnectionRequest2(b[1:], c.raddr, c)
			}
		}
		return nil
	}
	if err := c.receive(b); err != nil {
		c.closeImmediately()
		if !errors.Is(err, errInboxFull) {
			return err
		}
	}
	return nil
}
