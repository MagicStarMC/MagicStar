// Generate #338 and #300 with the 2259 codec and an independent 924 projection.
package main

import (
	"bytes"
	"os"
	"reflect"

	"github.com/go-gl/mathgl/mgl32"
	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

func main() {
	check(protocol.CurrentProtocol == 2259, "camera codec")
	check((&packet.CameraSpline{}).ID() == 338 && (&packet.CameraInstruction{}).ID() == 300, "camera IDs")
	var samples bytes.Buffer
	record := func(body []byte) {
		check(len(body) > 0 && len(body) < 256, "camera sample size")
		samples.WriteByte(byte(len(body)))
		samples.Write(body)
	}
	roundtrip := func(src, dst packet.Packet) {
		var original, replay bytes.Buffer
		src.Marshal(protocol.NewWriter(&original, 0))
		input := bytes.NewBuffer(original.Bytes())
		dst.Marshal(protocol.NewReader(input, 0, true))
		dst.Marshal(protocol.NewWriter(&replay, 0))
		check(input.Len() == 0 && bytes.Equal(original.Bytes(), replay.Bytes()) &&
			reflect.DeepEqual(src, dst), "camera roundtrip")
		record(original.Bytes())
	}

	points := []mgl32.Vec3{{}, {1, 2, 3}}
	rotation := mgl32.Vec3{0, 45, 0}
	for ease := int32(0); ease < 32; ease++ {
		progressEase := (ease + 2) % 32
		path := protocol.CameraSplineDefinition{
			Name: "magicstar:arc", TotalTime: 1, SplineType: "linear", ControlPoints: points,
			ProgressKeyFrames: []protocol.CameraSplineProgressKeyFrame{{},
				{Value: 1, Time: 1, EaseType: protocol.Option(progressEase)}},
			RotationKeyFrames: []protocol.CameraSplineRotationKeyFrame{
				{Value: rotation, Time: 1, EaseType: protocol.Option(ease)}},
		}
		roundtrip(&packet.CameraSpline{Splines: []protocol.CameraSplineDefinition{path}}, &packet.CameraSpline{})
		curve := protocol.CameraSplineInstruction{
			TotalTime: 1, SplineType: 1, Curve: points, SplineIdentifier: path.Name, LoadFromJson: ease%2 == 0,
			ProgressKeyFrames: []protocol.CameraProgressOption{{Value: 1, Time: 1, EaseType: progressEase}},
			RotationOptions:   []protocol.CameraRotationOption{{Value: rotation, Time: 1, EaseType: ease}},
		}
		fov := protocol.CameraInstructionFieldOfView{FieldOfView: 90, EaseTime: 1, EaseType: ease}
		actor := int64(-42)
		roundtrip(&packet.CameraInstruction{
			FieldOfView: protocol.Option(fov), Spline: protocol.Option(curve),
			AttachToEntity: protocol.Option(actor), DetachFromEntity: protocol.Option(false),
		}, &packet.CameraInstruction{})

		// In 924 the inline rotation list is immediately followed by AttachToEntity.
		var legacy bytes.Buffer
		w := protocol.NewWriter(&legacy, 0)
		legacy.Write([]byte{0, 0, 0, 0, 0, 1})
		fov.Marshal(w)
		if curve.LoadFromJson {
			legacy.WriteByte(0)
		} else {
			legacy.WriteByte(1)
			w.Float32(&curve.TotalTime)
			w.Uint8(&curve.SplineType)
			protocol.FuncSlice(w, &curve.Curve, w.Vec3)
			protocol.Slice(w, &curve.ProgressKeyFrames)
			protocol.Slice(w, &curve.RotationOptions)
		}
		legacy.WriteByte(1)
		w.Int64(&actor)
		legacy.Write([]byte{1, 0})
		record(legacy.Bytes())
	}
	if err := os.WriteFile("2259.camera", samples.Bytes(), 0600); err != nil {
		panic(err)
	}
}
