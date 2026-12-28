package discovery

import (
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/x509"
	"errors"
	"io"
	"os"
	"unsafe"

	"golang.org/x/sys/windows"
)

// Only the Windows identity running this BDS should be able to reuse its
// operator key. Never silently replace an existing key on a read or DPAPI
// error: players pin the public key on first connection.
func loadOperatorIdentity(path string) (*operatorIdentity, error) {
	f, err := os.Open(path)
	if errors.Is(err, os.ErrNotExist) {
		return createOperatorIdentity(path)
	}
	if err != nil {
		return nil, err
	}
	defer f.Close()
	const maxBlob = 16 << 10
	sealed, err := io.ReadAll(io.LimitReader(f, maxBlob+1))
	if err != nil || len(sealed) == 0 || len(sealed) > maxBlob {
		return nil, errors.New("invalid operator identity file")
	}
	in := windows.DataBlob{Size: uint32(len(sealed)), Data: &sealed[0]}
	var out windows.DataBlob
	if err := windows.CryptUnprotectData(&in, nil, nil, 0, nil, windows.CRYPTPROTECT_UI_FORBIDDEN, &out); err != nil {
		return nil, err
	}
	defer windows.LocalFree(windows.Handle(unsafe.Pointer(out.Data)))
	der := unsafe.Slice(out.Data, out.Size)
	defer clear(der)
	key, err := x509.ParseECPrivateKey(der)
	if err != nil || key.Curve != elliptic.P384() {
		return nil, errors.New("invalid operator identity")
	}
	return &operatorIdentity{key: key}, nil
}

func createOperatorIdentity(path string) (*operatorIdentity, error) {
	key, err := ecdsa.GenerateKey(elliptic.P384(), rand.Reader)
	if err != nil {
		return nil, err
	}
	der, err := x509.MarshalECPrivateKey(key)
	if err != nil {
		return nil, err
	}
	defer clear(der)
	in := windows.DataBlob{Size: uint32(len(der)), Data: &der[0]}
	var out windows.DataBlob
	if err := windows.CryptProtectData(&in, nil, nil, 0, nil, windows.CRYPTPROTECT_UI_FORBIDDEN, &out); err != nil {
		return nil, err
	}
	defer windows.LocalFree(windows.Handle(unsafe.Pointer(out.Data)))
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0600)
	if err != nil {
		return nil, err
	}
	if _, err = f.Write(unsafe.Slice(out.Data, out.Size)); err == nil {
		err = f.Sync()
	}
	if err = errors.Join(err, f.Close()); err != nil {
		return nil, err
	}
	return &operatorIdentity{key: key}, nil
}
