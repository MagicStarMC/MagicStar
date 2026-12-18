// Only 944 and later have form IDs and a screen-closed request.
package main

import (
	"fmt"
	"strings"

	"github.com/sandertv/gophertunnel/minecraft/protocol"
	"github.com/sandertv/gophertunnel/minecraft/protocol/packet"
)

func init() {
	const formID = uint32(0xdeadc0de)
	notifications["show"] = &packet.ClientBoundDataDrivenUIShowScreen{ScreenID: screenID, FormID: formID}
	notifications["bound"] = &packet.ClientBoundDataDrivenUIShowScreen{
		ScreenID: screenID, FormID: formID, DataInstanceID: protocol.Option(uint32(0x12345678)),
	}
	notifications["close"] = &packet.ClientBoundDataDrivenUICloseScreen{FormID: protocol.Option(formID)}

	// The named constants switch from byte enums to strings in the backend codec.
	for i, closed := range []*packet.ServerBoundDataDrivenScreenClosed{
		{CloseReason: packet.DataDrivenScreenCloseReasonProgrammaticClose},
		{CloseReason: packet.DataDrivenScreenCloseReasonProgrammaticCloseAll},
		{CloseReason: packet.DataDrivenScreenCloseReasonClientCanceled},
		{CloseReason: packet.DataDrivenScreenCloseReasonUserBusy},
		{CloseReason: packet.DataDrivenScreenCloseReasonInvalidForm},
	} {
		switch id := any(&closed.FormID).(type) {
		case *uint32:
			*id = formID
		case *protocol.Optional[uint32]:
			*id = protocol.Option(formID)
		default:
			panic("unknown form ID type")
		}
		requests[fmt.Sprintf("reason-%d", i)] = closed
	}
	if protocol.CurrentProtocol != 2225 {
		requests["no-form"] = &packet.ServerBoundDataDrivenScreenClosed{CloseReason: packet.DataDrivenScreenCloseReasonClientCanceled}
	}
	store := &packet.ClientBoundDataStore{}
	for i, update := range []protocol.DataStoreUpdate{
		{ControlType: protocol.DataStoreControlDouble, DoubleValue: -4.25},
		{ControlType: protocol.DataStoreControlBoolean, BoolValue: true},
		{ControlType: protocol.DataStoreControlString, StringValue: "菜单"},
	} {
		update.DataStoreName, update.Property, update.Path = "settings", "value", strings.Repeat("x", 130)
		update.PropertyUpdateCount, update.PathUpdateCount = 0x12345678, 0xabcd0123
		requests[fmt.Sprintf("update-%d", i)] = &packet.ServerBoundDataStore{Update: update}
		store.Updates = append(store.Updates, protocol.DataStoreChangeEntry{ChangeType: protocol.DataStoreChangeTypeUpdate, Update: update})
	}
	value := protocol.DataStorePropertyValue{Type: protocol.DataStorePropertyTypeMap, MapValue: []protocol.DataStoreMapEntry{
		{Key: "missing", Value: protocol.DataStorePropertyValue{Type: protocol.DataStorePropertyTypeNone}},
		{Key: "enabled", Value: protocol.DataStorePropertyValue{Type: protocol.DataStorePropertyTypeBool, BoolValue: true}},
		{Key: "delta", Value: protocol.DataStorePropertyValue{Type: protocol.DataStorePropertyTypeInt64, Int64Value: -1 << 40}},
		{Key: "name", Value: protocol.DataStorePropertyValue{Type: protocol.DataStorePropertyTypeString, StringValue: "选项"}},
	}}
	store.Updates = append(store.Updates,
		protocol.DataStoreChangeEntry{ChangeType: protocol.DataStoreChangeTypeChange, Change: protocol.DataStoreChange{
			DataStoreName: "settings", Property: "options", UpdateCount: 34567, NewValue: value,
		}},
		protocol.DataStoreChangeEntry{ChangeType: protocol.DataStoreChangeTypeRemoval, Removal: protocol.DataStoreRemoval{DataStoreName: "previous"}},
	)
	notifications["store"] = store
}
