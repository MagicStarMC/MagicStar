package main

import (
	"fmt"
	"testing"
	"time"
)

// Time from the beginning of Dial to the validated NetworkSettings reply.
// Leave cleanup outside each sample. Both peers must overlap before close.
func TestLabLatency(t *testing.T) {
	if !*probeLab || !*probePairs {
		t.Skip("requires both slots of an empty loopback lab")
	}
	for round := 0; round < 12; round++ {
		if !t.Run(fmt.Sprint(round), func(t *testing.T) {
			first, second := uint16(2193), uint16(898)
			if round%2 != 0 {
				first, second = second, first
			}
			start := time.Now()
			left := probeSettings(t, first)
			leftTime := time.Since(start)
			start = time.Now()
			right := probeSettings(t, second)
			rightTime := time.Since(start)
			if left.Context().Err() != nil || right.Context().Err() != nil {
				t.Fatal("settings peers did not overlap")
			}
			t.Logf("settings_us first=%d second=%d", leftTime.Microseconds(), rightTime.Microseconds())
		}) {
			t.FailNow()
		}
	}
}
