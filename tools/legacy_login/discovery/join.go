package discovery

import (
	"bytes"
	"context"
	"io"
	"log"
	"net"
	"net/http"
	"net/netip"
	"runtime"
	"strconv"
	"strings"
	"sync/atomic"
	"time"
)

const maxSDP = 64 << 10

type joinServer struct {
	listener  net.Listener
	server    *http.Server
	upstream  string
	transport *http.Transport
	status    atomic.Pointer[[]byte]
	slots     chan struct{}
	identity  *operatorIdentity
}

func listen(ip netip.Addr, port, upstream uint16, identity *operatorIdentity) (*joinServer, error) {
	network := "tcp4"
	if ip.Is6() {
		network = "tcp6"
	}
	l, err := net.Listen(network, netip.AddrPortFrom(ip, port).String())
	if err != nil {
		return nil, err
	}
	// A wildcard BDS bind is reached over loopback. Never use an
	// address, proxy, redirect or header supplied by the requesting client.
	if ip.IsUnspecified() {
		if ip.Is6() {
			ip = netip.IPv6Loopback()
		} else {
			ip = netip.MustParseAddr("127.0.0.1")
		}
	}
	j := &joinServer{
		listener: l, upstream: "http://" + netip.AddrPortFrom(ip, upstream).String(),
		transport: &http.Transport{DisableKeepAlives: true, MaxResponseHeaderBytes: 8192},
		slots:     make(chan struct{}, 32),
		identity:  identity,
	}
	// All supported Windows hosts must own the upstream connection,
	// including those that already provide their own operator identity.
	if runtime.GOOS == "windows" || identity != nil {
		j.transport.DialContext = dialOwnBDS
	}
	j.server = &http.Server{
		Handler: j, ReadHeaderTimeout: 3 * time.Second, ReadTimeout: 6 * time.Second,
		WriteTimeout: 20 * time.Second, MaxHeaderBytes: 8192, ErrorLog: log.New(io.Discard, "", 0),
	}
	j.server.SetKeepAlivesEnabled(false)
	go j.server.Serve(l)
	return j, nil
}

func (j *joinServer) close() {
	j.server.Close()
	// Close also covers a simultaneous stop before Serve registers l.
	j.listener.Close()
	j.transport.CloseIdleConnections()
}

func (j *joinServer) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	// 26.70 adds version/platform query fields. Old BDS compares the
	// complete request target and returns an empty or missing status.
	if r.URL.IsAbs() || r.URL.RawPath != "" || len(r.TransferEncoding) != 0 {
		w.WriteHeader(http.StatusBadRequest)
		return
	}
	if r.Method == http.MethodGet && r.URL.Path == "/v1/join" && r.ContentLength == 0 {
		status := j.status.Load()
		if status == nil {
			w.WriteHeader(http.StatusServiceUnavailable)
			return
		}
		w.Header().Set("Content-Type", "application/json")
		w.Header().Set("Cache-Control", "no-store")
		w.Write(*status)
		return
	}
	id, ok := strings.CutPrefix(r.URL.Path, "/v1/join/")
	if !ok || r.Method != http.MethodPost || len(id) > 20 {
		w.WriteHeader(http.StatusNotFound)
		return
	}
	if _, err := strconv.ParseUint(id, 10, 64); err != nil {
		w.WriteHeader(http.StatusBadRequest)
		return
	}
	if r.ContentLength <= 0 || r.ContentLength > maxSDP {
		w.WriteHeader(http.StatusRequestEntityTooLarge)
		return
	}
	select {
	case j.slots <- struct{}{}:
		defer func() { <-j.slots }()
	default:
		w.WriteHeader(http.StatusServiceUnavailable)
		return
	}
	offer, err := io.ReadAll(io.LimitReader(r.Body, maxSDP+1))
	if err != nil || int64(len(offer)) != r.ContentLength {
		w.WriteHeader(http.StatusBadRequest)
		return
	}
	ctx, cancel := context.WithTimeout(r.Context(), 12*time.Second)
	defer cancel()
	req, err := http.NewRequestWithContext(ctx, http.MethodPost, j.upstream+"/v1/join/"+id, bytes.NewReader(offer))
	if err != nil {
		w.WriteHeader(http.StatusBadGateway)
		return
	}
	req.Header.Set("Content-Type", "application/sdp")
	response, err := j.transport.RoundTrip(req)
	if err != nil {
		w.WriteHeader(http.StatusBadGateway)
		return
	}
	defer response.Body.Close()
	answer, err := io.ReadAll(io.LimitReader(response.Body, maxSDP+1))
	if err != nil || len(answer) > maxSDP || response.StatusCode >= 300 && response.StatusCode < 400 {
		w.WriteHeader(http.StatusBadGateway)
		return
	}
	// Never sign a client offer, a negotiation error or a response from
	// another process. The application connection stays entirely in BDS.
	if j.identity != nil && response.StatusCode == http.StatusOK && bytes.HasPrefix(answer, []byte("v=0")) {
		answer, err = j.identity.signAnswer(answer)
		if err != nil || len(answer) > maxSDP {
			w.WriteHeader(http.StatusBadGateway)
			return
		}
	}
	w.Header().Set("Content-Type", response.Header.Get("Content-Type"))
	w.WriteHeader(response.StatusCode)
	w.Write(answer)
}
