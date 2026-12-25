package main

import (
	"bytes"
	legacy "magicstar/legacy/p622/protocol"
	old "magicstar/legacy/p622/protocol/packet"
)

// Synthetic inputs are decoded by the server at startup, never dispatched.
func inputSample(index int) []byte {
	s := session{catalogue: profiles[622], actor: 5}
	input := &old.PlayerAuthInput{InputMode: old.InputModeMouse, InteractionModel: old.InteractionModelCrosshair, Tick: 987, Position: [3]float32{1, 65, 3}, MoveVector: [2]float32{0, 1}, InputData: old.InputFlagUp}
	switch index {
	case 0:
		input.InteractionModel = old.InteractionModelTouch
	case 1:
	case 2:
		input.InteractionModel = old.InteractionModelClassic
	case 3:
		input.InputData |= old.InputFlagPerformBlockActions
		input.BlockActions = []legacy.PlayerBlockAction{{Action: legacy.PlayerActionStartBreak, BlockPos: legacy.BlockPos{1, 63, 3}, Face: 1}}
	case 4:
		input.InputData |= old.InputFlagPerformItemInteraction
		input.ItemInteractionData = legacy.UseItemTransactionData{BlockFace: 1, BlockPosition: legacy.BlockPos{1, 63, 3}, Position: input.Position}
	case 5:
		input.InputData |= old.InputFlagPerformItemStackRequest
		take := &legacy.TakeStackRequestAction{}
		take.Count = 1
		take.Source = legacy.StackRequestSlotInfo{ContainerID: legacy.ContainerInventory, Slot: 1, StackNetworkID: 7}
		take.Destination = legacy.StackRequestSlotInfo{ContainerID: legacy.ContainerCursor}
		input.ItemStackRequest = legacy.ItemStackRequest{RequestID: -7, Actions: []legacy.StackRequestAction{take}}
	default:
		return nil
	}
	var buf bytes.Buffer
	input.Marshal(legacy.NewWriter(&buf, 0))
	wire, code := s.incoming(input.ID(), buf.Bytes())
	if code != 0 {
		return nil
	}
	return wire
}
