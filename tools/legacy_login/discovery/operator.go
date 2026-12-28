package discovery

import (
	"bytes"
	"context"
	"crypto/ecdsa"
	"encoding/base64"
	"encoding/json"
	"errors"
	"net"

	"github.com/df-mc/go-nethernet"
	"github.com/pion/sdp/v3"
)

type operatorIdentity struct {
	key *ecdsa.PrivateKey
}

func dialOwnBDS(ctx context.Context, network, address string) (net.Conn, error) {
	conn, err := (&net.Dialer{}).DialContext(ctx, network, address)
	if err != nil {
		return nil, err
	}
	if !sameProcessPeer(conn) {
		conn.Close()
		return nil, errors.New("NetherNet endpoint does not belong to this BDS")
	}
	return conn, nil
}

// 26.32 predates mandatory operator assertions. Use the official server
// identity format on BDS's own answer. Leave native assertions and all
// transport attributes intact. The client still verifies and pins the key.
// https://github.com/Mojang/bedrock-protocol-docs/blob/main/additional_docs/NetherNetOnboardingGuide.md
func (op *operatorIdentity) signAnswer(raw []byte) ([]byte, error) {
	var session sdp.SessionDescription
	if err := session.Unmarshal(raw); err != nil {
		return nil, err
	}
	desc, err := nethernet.ParseDescription(&session)
	if err != nil {
		return nil, err
	}
	if desc.Identity != nil {
		return raw, nil
	}
	// ParseDescription currently covers a single DTLS fingerprint.
	// Reject ambiguous SDP rather than authenticating only part of it.
	if bytes.Count(raw, []byte("\na=fingerprint:")) != 1 || bytes.Contains(raw, []byte("\na=identity")) ||
		session.MediaDescriptions[0].MediaName.Media != "application" {
		return nil, errors.New("unexpected BDS answer attributes")
	}
	setup, _ := session.MediaDescriptions[0].Attribute("setup")
	at := bytes.Index(raw, []byte("\nm="))
	if at < 0 || (setup != "active" && setup != "passive") {
		return nil, errors.New("expected BDS answer")
	}
	issuer, err := nethernet.ServerIdentity(op.key, "self")
	if err != nil {
		return nil, err
	}
	assertion, err := issuer.Sign(desc)
	if err != nil {
		return nil, err
	}
	body, err := json.Marshal(assertion)
	if err != nil {
		return nil, err
	}
	out := make([]byte, 0, len(raw)+base64.StdEncoding.EncodedLen(len(body))+16)
	out = append(out, raw[:at+1]...)
	out = append(out, "a=identity:"...)
	out = base64.StdEncoding.AppendEncode(out, body)
	if at > 0 && raw[at-1] == '\r' {
		out = append(out, '\r')
	}
	out = append(out, raw[at:]...)
	return out, nil
}
