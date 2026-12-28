package discovery

import (
	"encoding/binary"
	"net"
	"net/netip"
	"unsafe"

	"golang.org/x/sys/windows"
)

var getExtendedTCPTable = windows.NewLazySystemDLL("iphlpapi.dll").NewProc("GetExtendedTcpTable")

// Authorize the accepted socket, not just the listening port: an unrelated
// local process could have bound that port before BDS started. Match the
// reverse tuple of this exact connection before sending the offer.
func sameProcessPeer(conn net.Conn) bool {
	client := conn.LocalAddr().(*net.TCPAddr).AddrPort()
	server := conn.RemoteAddr().(*net.TCPAddr).AddrPort()
	family := uintptr(windows.AF_INET)
	if server.Addr().Is6() {
		family = windows.AF_INET6
	}
	const tcpTableOwnerPIDConnections = 4
	buf := make([]byte, 32<<10)
	for attempt := 0; attempt < 3; attempt++ {
		size := uint32(len(buf))
		status, _, _ := getExtendedTCPTable.Call(uintptr(unsafe.Pointer(&buf[0])), uintptr(unsafe.Pointer(&size)), 0,
			family, tcpTableOwnerPIDConnections, 0)
		if status == 0 {
			return ownsConnection(buf, server, client, windows.GetCurrentProcessId())
		}
		if status != uintptr(windows.ERROR_INSUFFICIENT_BUFFER) || size > 16<<20 {
			return false
		}
		buf = make([]byte, size+4096)
	}
	return false
}

func ownsConnection(table []byte, server, client netip.AddrPort, pid uint32) bool {
	// Windows MIB_TCPROW_OWNER_PID and MIB_TCP6ROW_OWNER_PID use DWORD
	// alignment. Ports use the first two bytes in network order.
	rowSize, local, remote, width, scope := 24, 4, 12, 4, 0
	if server.Addr().Is6() {
		rowSize, local, remote, width, scope = 56, 0, 24, 16, 4
	}
	if len(table) < 4 || int(binary.LittleEndian.Uint32(table)) > (len(table)-4)/rowSize {
		return false
	}
	endpoint := func(row []byte, offset int) netip.AddrPort {
		ip, _ := netip.AddrFromSlice(row[offset : offset+width])
		port := binary.BigEndian.Uint16(row[offset+width+scope:])
		return netip.AddrPortFrom(ip, port)
	}
	for i := range int(binary.LittleEndian.Uint32(table)) {
		row := table[4+i*rowSize:][:rowSize]
		if binary.LittleEndian.Uint32(row[rowSize-4:]) == pid &&
			endpoint(row, local) == server && endpoint(row, remote) == client {
			return true
		}
	}
	return false
}
