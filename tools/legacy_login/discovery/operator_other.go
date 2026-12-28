//go:build !windows

package discovery

import (
	"errors"
	"net"
)

func loadOperatorIdentity(string) (*operatorIdentity, error) {
	return nil, errors.New("26.32 operator identity requires Windows DPAPI")
}

func sameProcessPeer(net.Conn) bool { return false }
