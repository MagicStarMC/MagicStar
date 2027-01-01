//go:build nethernet2620

package main

import (
	"errors"
	"net"
	"net/netip"
	"os"

	"github.com/pion/ice/v4"
	"github.com/pion/webrtc/v4"
	"magicstar/legacylogin/discovery"
)

type nnScope uint8

const (
	loopbackOnly nnScope = iota
	serverInterfaces
)

type nnOptions struct {
	scope              nnScope
	joinPort, dataPort uint16
	publicIP           string
}

type nnNetwork struct {
	bind   netip.Addr
	port   uint16
	public netip.Addr
}

func (o nnOptions) network(props discovery.Properties, allow string) (nnNetwork, error) {
	if !props.Online || props.Transport != "raknet" || (allow != "" && allow != "true" && allow != "false") {
		return nnNetwork{}, errors.New("invalid access policy")
	}
	ip, err := netip.ParseAddr(props.IP)
	if err != nil || !ip.Is4() || props.Port < 1024 {
		return nnNetwork{}, errors.New("invalid server-ip or port")
	}
	n := nnNetwork{bind: ip}
	if o.scope == loopbackOnly && (n.external() || allow != "true") {
		return nnNetwork{}, errors.New("legacy local listener requires allow-list")
	}
	if !n.external() {
		// A missing server-ip is deliberately interpreted as 127.0.0.1,
		// including when a public mapping has been left in an old config.
		if ip.String() != "127.0.0.1" || o.publicIP != "" {
			return nnNetwork{}, errors.New("invalid local listener")
		}
		return n, nil
	}
	if (!ip.IsUnspecified() && !usableIPv4(ip)) || os.Getenv("MAGICSTAR_LOOPBACK_ONLY") == "isolated" {
		return nnNetwork{}, errors.New("external listener not available")
	}
	port := int(o.dataPort)
	if port == 0 {
		port = int(props.Port) + 10
	}
	if port < 1024 || port > 65535 || port == int(props.Port) || port == int(props.PortV6) {
		return nnNetwork{}, errors.New("invalid NetherNet UDP port")
	}
	n.port = uint16(port)
	if o.publicIP != "" {
		n.public, err = netip.ParseAddr(o.publicIP)
		if err != nil || !usableIPv4(n.public) || n.public.IsPrivate() || n.bind.IsUnspecified() {
			return nnNetwork{}, errors.New("use a specific interface and a public IPv4 address for forwarding")
		}
	}
	return n, nil
}

func usableIPv4(ip netip.Addr) bool {
	return ip.Is4() && ip.IsGlobalUnicast() && ip.As4()[0] > 0 && ip.As4()[0] < 224
}

func (n nnNetwork) external() bool { return !n.bind.IsLoopback() }

func (n nnNetwork) gather(ip net.IP) bool {
	if !n.external() {
		return localCandidate(ip)
	}
	addr, ok := netip.AddrFromSlice(ip)
	return ok && usableIPv4(addr.Unmap()) && (n.bind.IsUnspecified() || addr.Unmap() == n.bind)
}

func (n nnNetwork) permitsPeer(ip net.IP) bool {
	if !n.external() {
		return localCandidate(ip)
	}
	addr, ok := netip.AddrFromSlice(ip)
	return ok && usableIPv4(addr.Unmap())
}

// Use the same UDP port for all players. A single interface stays pinned
// through ICE gathering as well as HTTP discovery. Never publish a NAT
// address in place of the original LAN candidate.
func (n nnNetwork) configure(engine *webrtc.SettingEngine) (ice.UDPMux, error) {
	engine.SetNetworkTypes([]webrtc.NetworkType{webrtc.NetworkTypeUDP4})
	engine.SetIncludeLoopbackCandidate(!n.external())
	engine.SetIPFilter(n.gather)
	engine.SetRemoteIPFilter(n.permitsPeer)
	if !n.external() {
		return nil, nil
	}
	engine.SetICEMulticastDNSMode(ice.MulticastDNSModeDisabled)
	if n.public.IsValid() && n.public != n.bind {
		if err := engine.SetICEAddressRewriteRules(webrtc.ICEAddressRewriteRule{
			Local: n.bind.String(), External: []string{n.public.String()},
			AsCandidateType: webrtc.ICECandidateTypeHost, Mode: webrtc.ICEAddressRewriteAppend,
		}); err != nil {
			return nil, err
		}
	}
	mux, err := ice.NewMultiUDPMuxFromPort(int(n.port), ice.UDPMuxFromPortWithNetworks(ice.NetworkTypeUDP4), ice.UDPMuxFromPortWithIPFilter(n.gather))
	if err != nil {
		return nil, err
	}
	if len(mux.GetListenAddresses()) == 0 {
		mux.Close()
		return nil, errors.New("no matching UDP interface")
	}
	engine.SetICEUDPMux(mux)
	return mux, nil
}
