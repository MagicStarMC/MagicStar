package main

import (
	"encoding/binary"
	"encoding/json"
	"testing"

	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

func TestDecodePlayStatus(t *testing.T) {
	tests := []struct {
		name    string
		payload []byte
		want    int32
		valid   bool
	}{
		{name: "success", payload: playStatusPayload(0), want: 0, valid: true},
		{name: "client reject", payload: playStatusPayload(1), want: 1, valid: true},
		{name: "server reject", payload: playStatusPayload(2), want: 2, valid: true},
		{name: "other", payload: playStatusPayload(7), want: 7, valid: true},
		{name: "negative", payload: playStatusPayload(-1), want: -1, valid: true},
		{name: "empty", payload: nil, valid: false},
		{name: "short", payload: []byte{0, 0, 1}, valid: false},
		{name: "long", payload: []byte{0, 0, 0, 1, 0}, valid: false},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			got, valid := decodePlayStatus(tt.payload)
			if got != tt.want || valid != tt.valid {
				t.Fatalf("decodePlayStatus() = (%d, %v), want (%d, %v)", got, valid, tt.want, tt.valid)
			}
		})
	}
}

func TestExpectedVersionReject(t *testing.T) {
	request := observedRequestNetworkSettings
	tests := []struct {
		name     string
		bits     uint32
		accepted bool
		status   *playStatusObservation
		want     bool
	}{
		{name: "client reject", bits: request, status: observedStatus(packet.PlayStatusLoginFailedClient), want: true},
		{name: "server reject", bits: request, status: observedStatus(packet.PlayStatusLoginFailedServer), want: true},
		{name: "accepted", bits: request, accepted: true, status: observedStatus(packet.PlayStatusLoginFailedClient)},
		{name: "no request", status: observedStatus(packet.PlayStatusLoginFailedClient)},
		{name: "no status", bits: request},
		{name: "malformed", bits: request, status: &playStatusObservation{}},
		{name: "authentication stage", bits: request | observedLogin, status: observedStatus(packet.PlayStatusLoginFailedClient)},
		{name: "success", bits: request, status: observedStatus(packet.PlayStatusLoginSuccess)},
		{name: "other", bits: request, status: observedStatus(7)},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			if got := expectedVersionReject(tt.bits, tt.accepted, tt.status); got != tt.want {
				t.Fatalf("expectedVersionReject() = %v, want %v", got, tt.want)
			}
		})
	}
}

func TestClassify(t *testing.T) {
	tests := []struct {
		name        string
		bits        uint32
		accepted    bool
		status      *playStatusObservation
		wantOutcome string
		wantStage   string
	}{
		{name: "accepted", accepted: true, wantOutcome: "accepted", wantStage: "connected"},
		{name: "client version reject", bits: observedPlayStatus, status: observedStatus(1), wantOutcome: "version_rejected", wantStage: "play_status"},
		{name: "server version reject", bits: observedPlayStatus, status: observedStatus(2), wantOutcome: "version_rejected", wantStage: "play_status"},
		{name: "unexpected", bits: observedPlayStatus, status: observedStatus(7), wantOutcome: "unexpected_play_status", wantStage: "play_status"},
		{name: "malformed", bits: observedPlayStatus, status: &playStatusObservation{}, wantOutcome: "malformed_play_status", wantStage: "play_status"},
		{name: "login", bits: observedLogin, wantOutcome: "login_failed", wantStage: "login"},
		{name: "network settings only", bits: observedNetworkSettings, wantOutcome: "login_not_sent", wantStage: "network_settings"},
		{name: "request only", bits: observedRequestNetworkSettings, wantOutcome: "version_rejected_or_closed", wantStage: "request_network_settings"},
		{name: "transport", wantOutcome: "transport_failed", wantStage: "raknet"},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			outcome, stage, _ := classify(tt.bits, tt.accepted, tt.status)
			if outcome != tt.wantOutcome || stage != tt.wantStage {
				t.Fatalf("classify() = (%q, %q), want (%q, %q)", outcome, stage, tt.wantOutcome, tt.wantStage)
			}
		})
	}
}

func TestReportJSONIncludesZeroPlayStatus(t *testing.T) {
	status := int32(0)
	data, err := json.Marshal(report{PlayStatus: &status})
	if err != nil {
		t.Fatal(err)
	}
	var decoded map[string]any
	if err := json.Unmarshal(data, &decoded); err != nil {
		t.Fatal(err)
	}
	if got, ok := decoded["play_status"]; !ok || got != float64(0) {
		t.Fatalf("play_status = %#v, present = %v; JSON: %s", got, ok, data)
	}
}

func playStatusPayload(status int32) []byte {
	payload := make([]byte, 4)
	binary.BigEndian.PutUint32(payload, uint32(status))
	return payload
}

func observedStatus(status int32) *playStatusObservation {
	return &playStatusObservation{status: status, valid: true}
}
