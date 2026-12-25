package main

import (
	"bytes"
	"encoding/binary"
	"math"

	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

func take(r *bytes.Reader, n int) []byte {
	if n < 0 || n > r.Len() {
		panic("short packet")
	}
	b := make([]byte, n)
	if n > 0 {
		_, _ = r.Read(b)
	}
	return b
}
func readI(r *bytes.Reader) int64 {
	value, err := binary.ReadVarint(r)
	if err != nil || value < math.MinInt32 || value > math.MaxInt32 {
		panic("invalid signed integer")
	}
	return value
}

func (s *session) terrain(payload []byte, count uint32) []byte {
	if count > 24 {
		panic("invalid terrain height")
	}
	r := bytes.NewReader(payload)
	out := make([]byte, 0, len(payload))
	for i := uint32(0); i < count; i++ {
		header := take(r, 3)
		if header[0] != 9 || header[1] > 8 {
			panic("unsupported storage")
		}
		out = append(out, header...)
		for layer := byte(0); layer < header[1]; layer++ {
			mode, err := r.ReadByte()
			bits := int(mode >> 1)
			if err != nil || mode&1 == 0 || bits > 16 {
				panic("unsupported palette")
			}
			out = append(out, mode)
			size := int64(1)
			if bits != 0 {
				perWord := 32 / bits
				out = append(out, take(r, 4*((4096+perWord-1)/perWord))...)
				size = readI(r)
				if size < 1 || size > 4096 || size > 1<<bits {
					panic("invalid palette length")
				}
				out = binary.AppendVarint(out, size)
			}
			for n := int64(0); n < size; n++ {
				target := s.block(uint32(readI(r)))
				out = binary.AppendVarint(out, int64(int32(target)))
			}
		}
	}
	return append(out, payload[len(payload)-r.Len():]...)
}

func movement(m *packet.PlayerAuthInput, flags uint64) packet.Packet {
	if m.InputMode > 4 || m.PlayMode > 8 || m.InteractionModel > 2 || flags>>48 != 0 {
		return nil
	}
	values := []float32{m.Pitch, m.Yaw, m.HeadYaw}
	values = append(values, m.Position[:]...)
	values = append(values, m.Delta[:]...)
	values = append(values, m.MoveVector[:]...)
	values = append(values, m.AnalogueMoveVector[:]...)
	for _, n := range values {
		if math.IsNaN(float64(n)) || math.IsInf(float64(n), 0) {
			return nil
		}
	}
	// NorthJump is deprecated in 898. Preserve the actual held jump input.
	if flags&(1<<packet.InputFlagNorthJump) != 0 {
		flags &^= 1 << packet.InputFlagNorthJump
		flags |= 1 << packet.InputFlagJumping
	}
	m.InputData = protocol.NewBitset(packet.PlayerAuthInputBitsetSize)
	for bit := 0; bit < 48; bit++ {
		if flags&(1<<bit) != 0 {
			m.InputData.Set(bit)
		}
	}
	m.InteractPitch, m.InteractYaw = m.Pitch, m.Yaw
	pitch, yaw := float64(m.Pitch)*math.Pi/180, float64(m.Yaw)*math.Pi/180
	m.CameraOrientation = [3]float32{float32(-math.Cos(pitch) * math.Sin(yaw)), float32(-math.Sin(pitch)), float32(math.Cos(pitch) * math.Cos(yaw))}
	m.RawMoveVector = m.MoveVector
	return m
}
