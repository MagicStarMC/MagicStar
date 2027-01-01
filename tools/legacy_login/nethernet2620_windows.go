//go:build nethernet2620

package main

/*
#include <stdint.h>
*/
import "C"
import (
	"context"
	"crypto/ecdsa"
	"errors"
	"fmt"
	"io"
	"log/slog"
	"net"
	"net/http"
	"os"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"time"
	"unsafe"

	"github.com/coreos/go-oidc/v3/oidc"
	nn "github.com/df-mc/go-nethernet"
	"github.com/df-mc/go-nethernet/endpoint"
	"github.com/pion/webrtc/v4"
	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/login"
	"github.com/sandertv/gophertunnel/minecraft/service"
	"golang.org/x/sys/windows"
	"magicstar/legacylogin/discovery"
)

// Only allow static stage names through. Library attributes may contain
// candidate addresses, full offers or client authentication material.
type stageLog struct{}

func (stageLog) Enabled(context.Context, slog.Level) bool { return true }
func (stageLog) WithAttrs([]slog.Attr) slog.Handler       { return stageLog{} }
func (stageLog) WithGroup(string) slog.Handler            { return stageLog{} }
func (stageLog) Handle(_ context.Context, r slog.Record) error {
	switch r.Message {
	case "starting ICE transport as controlled", "starting DTLS transport", "starting SCTP transport", "received first candidate", "error handling offer", "error handling signal", "error validating signal":
		fmt.Println("NN2620", r.Message)
	default:
		if r.Level >= slog.LevelError {
			fmt.Println("NN2620 negotiation error")
		}
	}
	return nil
}

const maxBatch = 4 << 20
const queueLimit = 8 << 20

type batchQueue struct {
	frames chan []byte
	size   atomic.Int64
}

func (q *batchQueue) push(b []byte) bool {
	n := int64(len(b))
	if n <= 0 || n > maxBatch {
		return false
	}
	if q.size.Add(n) <= queueLimit {
		select {
		case q.frames <- b:
			return true
		default:
		}
	}
	q.size.Add(-n)
	return false
}
func (q *batchQueue) consumed(b []byte) { q.size.Add(-int64(len(b))) }

type nnPeer struct {
	conn          *nn.Conn
	id            uint64
	claimed       bool // guarded by peersMu
	dead          atomic.Bool
	authenticated atomic.Bool
	in, out       batchQueue
	written       atomic.Int64
	queued        atomic.Int64
}

func (p *nnPeer) close() {
	if p.dead.CompareAndSwap(false, true) {
		go p.conn.Close()
	}
}
func (p *nnPeer) read(r nn.MessageReliability) {
	defer p.close()
	for {
		b, err := p.conn.Receive(r)
		if err != nil || p.dead.Load() || !p.in.push(b) {
			return
		}
	}
}
func (p *nnPeer) write() {
	defer p.close()
	for !p.dead.Load() {
		select {
		case <-p.conn.Context().Done():
			return
		case b := <-p.out.frames:
			p.out.consumed(b)
			n, err := p.conn.Write(b)
			if err != nil || n != len(b) {
				return
			}
			p.written.Add(1)
		}
	}
}

type nnServer struct {
	network  nnNetwork
	data     io.Closer
	cancel   context.CancelFunc
	http     *http.Server
	listener *nn.Listener
	handler  *endpoint.Handler
	verifier atomic.Pointer[oidc.IDTokenVerifier]
	authMu   sync.Mutex
	ctx      context.Context
	status   endpoint.Status
}

var nnHost atomic.Pointer[nnServer]
var nnLifecycle sync.Mutex
var peersMu sync.Mutex
var nnPeers = map[uint64]*nnPeer{}
var nextGeneration uint64

func peerFor(g C.uint64_t) *nnPeer { peersMu.Lock(); defer peersMu.Unlock(); return nnPeers[uint64(g)] }

// Retail WebRTC may omit loopback from its candidate list. Restrict both
// sides to addresses actually assigned to this computer, never a LAN subnet.
func localCandidate(ip net.IP) bool {
	if ip.Equal(net.IPv4(127, 0, 0, 1)) {
		return true
	}
	if ip.To4() == nil || !ip.IsPrivate() {
		return false
	}
	addresses, err := net.InterfaceAddrs()
	if err != nil {
		return false
	}
	for _, a := range addresses {
		if n, ok := a.(*net.IPNet); ok && n.IP.Equal(ip) {
			return true
		}
	}
	return false
}

func (s *nnServer) accept() {
	for {
		c, err := s.listener.Accept()
		if err != nil {
			return
		}
		conn := c.(*nn.Conn)
		addr := conn.RemoteAddr().(*nn.Addr)
		id, err := strconv.ParseUint(addr.NetworkID, 10, 64)
		if err != nil || id == 0 || id == ^uint64(0) || strconv.FormatUint(id, 10) != addr.NetworkID || addr.SelectedCandidate == nil || !s.network.permitsPeer(net.ParseIP(addr.SelectedCandidate.Address)) || conn.PublicKey() == nil {
			fmt.Println("NN2620 rejected remote")
			conn.Close()
			continue
		}
		p := &nnPeer{conn: conn}
		p.in.frames = make(chan []byte, 256)
		p.out.frames = make(chan []byte, 256)
		peersMu.Lock()
		busy := len(nnPeers) >= s.status.MaxPlayerCount || nnHost.Load() != s
		for _, old := range nnPeers {
			if old.id == id {
				busy = true
			}
		}
		if busy {
			peersMu.Unlock()
			conn.Close()
			continue
		}
		nextGeneration++
		g := nextGeneration
		p.id = id
		nnPeers[g] = p
		peersMu.Unlock()
		go p.read(nn.MessageReliabilityReliable)
		go p.read(nn.MessageReliabilityUnreliable)
		go p.write()
		time.AfterFunc(20*time.Second, func() {
			if !p.authenticated.Load() {
				p.close()
			}
			peersMu.Lock()
			if !p.claimed && nnPeers[g] == p {
				delete(nnPeers, g)
			}
			peersMu.Unlock()
		})
	}
}

func nnBind(ip net.IP, primary, explicit uint16) (net.Listener, error) {
	port := primary
	if explicit != 0 {
		port = explicit
	}
	if port < 1024 {
		return nil, errors.New("reserved port")
	}
	bind := func(n uint16) (net.Listener, error) {
		return net.ListenTCP("tcp4", &net.TCPAddr{IP: ip, Port: int(n)})
	}
	l, err := bind(port)
	// Windows exclusive TCP listeners report WSAEACCES for a duplicate bind.
	if explicit == 0 && (errors.Is(err, windows.WSAEADDRINUSE) || errors.Is(err, windows.WSAEACCES)) && primary <= 65533 {
		return bind(primary + 2)
	}
	return l, err
}

// Discover the authority on the signaling goroutine. A slow or unavailable
// service must never stall BDS startup, and a failed lookup can be retried.
func (s *nnServer) authority() *oidc.IDTokenVerifier {
	if v := s.verifier.Load(); v != nil {
		return v
	}
	s.authMu.Lock()
	defer s.authMu.Unlock()
	if v := s.verifier.Load(); v != nil {
		return v
	}
	ctx, cancel := context.WithCancel(s.ctx)
	timer := time.AfterFunc(10*time.Second, cancel)
	defer timer.Stop()
	auth, err := service.Discover(ctx, service.ApplicationTypeMinecraftPE, protocol.CurrentVersion)
	env := new(service.AuthorizationEnvironment)
	if err != nil || auth.Environment(env) != nil {
		cancel()
		return nil
	}
	verifier, err := env.VerifierContext(ctx)
	if err != nil || !timer.Stop() || ctx.Err() != nil {
		cancel()
		return nil
	}
	// Keep the key refresh context alive until the listener stops.
	s.verifier.Store(verifier)
	return verifier
}

// The retail client pauses ICE while the player confirms the operator on
// first join. Keep that wait outside the identity and in-game login timers.
func nnTransportContext(parent context.Context, _ *nn.Conn) (context.Context, context.CancelFunc) {
	return context.WithTimeout(parent, 30*time.Second)
}

func nnOpen(s *nnServer, options nnOptions) int {
	raw, err := os.ReadFile("server.properties")
	if err != nil {
		return -1
	}
	props, err := discovery.ReadProperties(raw)
	if err != nil {
		return -1
	}
	values := map[string]string{}
	for _, line := range strings.Split(strings.TrimPrefix(string(raw), "\ufeff"), "\n") {
		k, v, ok := strings.Cut(strings.TrimSpace(line), "=")
		if !ok {
			continue
		}
		k = strings.TrimSpace(k)
		switch k {
		case "allow-list", "max-players", "level-name", "gamemode":
			if _, dup := values[k]; dup {
				return -1
			}
			values[k] = strings.TrimSpace(v)
		}
	}
	s.network, err = options.network(props, values["allow-list"])
	if err != nil {
		return -1
	}
	maxPlayers, err := strconv.Atoi(values["max-players"])
	if err != nil || maxPlayers < 1 || maxPlayers > 100 {
		return -1
	}
	tcp, err := nnBind(s.network.bind.AsSlice(), props.Port, options.joinPort)
	if err != nil {
		return -2
	}
	defer func() {
		if s.http == nil {
			tcp.Close()
			if s.data != nil {
				s.data.Close()
			}
			if s.handler != nil {
				s.handler.Close()
			}
		}
	}()
	issuer, err := discovery.OperatorIssuer("plugins/MagicStar/config/nethernet-operator.dpapi")
	if err != nil {
		return -3
	}
	logger := slog.New(stageLog{})
	engine := webrtc.SettingEngine{}
	s.data, err = s.network.configure(&engine)
	if err != nil {
		return -4
	}
	s.handler = endpoint.HandlerConfig{Logger: logger}.New()
	s.status = endpoint.Status{ServerName: props.Name, LevelName: values["level-name"], Version: "1.26.70", Protocol: 2259, MaxPlayerCount: maxPlayers, GameType: map[string]int{"creative": 1, "adventure": 2}[values["gamemode"]]}
	s.handler.Status(s.status)
	cfg := nn.ListenConfig{Log: logger, API: webrtc.NewAPI(webrtc.WithSettingEngine(engine)), IssueServerIdentity: issuer,
		ConnContext: nnTransportContext,
		VerifyClientIdentity: func(ctx context.Context, i *nn.RemoteIdentity) (*ecdsa.PublicKey, error) {
			verifier := s.authority()
			if verifier == nil {
				return nil, errors.New("identity service unavailable")
			}
			if _, err := verifier.Verify(ctx, i.Assertion.Token); err != nil {
				fmt.Println("NN2620 token rejected")
				return nil, errors.New("unverified client")
			}
			return i.PublicKey(false)
		}}
	s.listener, err = cfg.Listen(s.handler)
	if err != nil {
		return -5
	}
	slots := make(chan struct{}, 4)
	s.http = &http.Server{ReadTimeout: 8 * time.Second, WriteTimeout: 20 * time.Second, IdleTimeout: 15 * time.Second, MaxHeaderBytes: 8192, Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		select {
		case slots <- struct{}{}:
			defer func() { <-slots }()
		default:
			w.WriteHeader(503)
			return
		}
		r.Body = http.MaxBytesReader(w, r.Body, 128<<10)
		s.handler.ServeHTTP(w, r)
	})}
	nnHost.Store(s)
	go s.accept()
	go s.http.Serve(tcp)
	return tcp.Addr().(*net.TCPAddr).Port
}

//export MSNNStatus
func MSNNStatus(players, maximum C.int) {
	s := nnHost.Load()
	if s == nil || players < 0 || maximum < 1 {
		return
	}
	status := s.status
	status.PlayerCount = int(players)
	status.MaxPlayerCount = int(maximum)
	s.handler.Status(status)
}

func startNN(options nnOptions) int {
	nnLifecycle.Lock()
	defer nnLifecycle.Unlock()
	if nnHost.Load() != nil {
		return -6
	}
	ctx, cancel := context.WithCancel(context.Background())
	s := &nnServer{ctx: ctx, cancel: cancel}
	n := nnOpen(s, options)
	if n < 0 {
		cancel()
	}
	return n
}

//export MSNNStartV1
func MSNNStartV1(port C.uint16_t) C.int {
	return C.int(startNN(nnOptions{joinPort: uint16(port)}))
}

//export MSNNStartV2
func MSNNStartV2(port, dataPort C.uint16_t, address *C.char, size C.int, boundData *C.uint16_t) C.int {
	if boundData == nil || size < 0 || size > 15 || (size != 0 && address == nil) {
		return -1
	}
	*boundData = 0
	n := startNN(nnOptions{scope: serverInterfaces, joinPort: uint16(port), dataPort: uint16(dataPort), publicIP: C.GoStringN(address, size)})
	if n > 0 {
		if active := nnHost.Load(); active != nil {
			*boundData = C.uint16_t(active.network.port)
		}
	}
	return C.int(n)
}

//export MSNNStop
func MSNNStop() {
	nnLifecycle.Lock()
	defer nnLifecycle.Unlock()
	s := nnHost.Swap(nil)
	if s == nil {
		return
	}
	s.cancel()
	s.http.Close()
	s.listener.Close()
	s.handler.Close()
	if s.data != nil {
		s.data.Close()
	}
	peersMu.Lock()
	for g, p := range nnPeers {
		p.close()
		delete(nnPeers, g)
	}
	peersMu.Unlock()
}

//export MSNNClaim
func MSNNClaim(id *C.uint64_t) C.uint64_t {
	peersMu.Lock()
	defer peersMu.Unlock()
	for g, p := range nnPeers {
		if p.claimed {
			continue
		}
		if p.dead.Load() {
			delete(nnPeers, g)
			continue
		}
		p.claimed = true
		*id = C.uint64_t(p.id)
		return C.uint64_t(g)
	}
	return 0
}

//export MSNNDrop
func MSNNDrop(g C.uint64_t) {
	peersMu.Lock()
	defer peersMu.Unlock()
	if p := nnPeers[uint64(g)]; p != nil {
		delete(nnPeers, uint64(g))
		p.close()
	}
}

//export MSNNRead
func MSNNRead(g C.uint64_t, dst unsafe.Pointer, capacity C.int) C.int {
	p := peerFor(g)
	if p == nil || p.dead.Load() {
		return -1
	}
	select {
	case b := <-p.in.frames:
		p.in.consumed(b)
		if len(b) > int(capacity) {
			p.close()
			return -1
		}
		return C.int(copy(unsafe.Slice((*byte)(dst), int(capacity)), b))
	default:
		return 0
	}
}

//export MSNNWrite
func MSNNWrite(g C.uint64_t, src unsafe.Pointer, n C.int) C.int64_t {
	p := peerFor(g)
	if p == nil || p.dead.Load() {
		return -1
	}
	if n <= 0 || n > maxBatch || !p.out.push(C.GoBytes(src, n)) {
		p.close()
		return -1
	}
	return C.int64_t(p.queued.Add(1))
}

//export MSNNSent
func MSNNSent(g C.uint64_t) C.int64_t {
	p := peerFor(g)
	if p == nil || p.dead.Load() {
		return -1
	}
	return C.int64_t(p.written.Load())
}

//export MSNNLogin
func MSNNLogin(g C.uint64_t, src unsafe.Pointer, n C.int) (ok C.int) {
	defer func() {
		if recover() != nil {
			ok = 0
		}
	}()
	p := peerFor(g)
	s := nnHost.Load()
	if p == nil || s == nil || p.dead.Load() || n <= 0 || n > maxBatch {
		return 0
	}
	verifier := s.verifier.Load()
	if verifier == nil {
		return 0
	}
	_, _, res, err := login.Parse(C.GoBytes(src, n), verifier)
	if err != nil || !res.XBOXLiveAuthenticated || res.PublicKey == nil || !res.PublicKey.Equal(p.conn.PublicKey()) || !p.authenticated.CompareAndSwap(false, true) {
		return 0
	}
	return 1
}
