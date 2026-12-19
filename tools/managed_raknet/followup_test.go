//go:build go1.25

//go:debug asynctimerchan=0

package main

import (
	"bytes"
	"context"
	"testing"
	"testing/synctest"
	"time"
)

func TestRejoinAtNativeDrainBoundary(t *testing.T) {
	synctest.Test(t, func(t *testing.T) {
		e := testEndpoint()
		resident, live := connected(t, e)
		old, departing := pendingGUID(t, e, 43)
		if e.claim(1, 0) != old {
			t.Fatal("missing departing player")
		}
		// Asking the transport to close is not evidence that it has finished.
		departing.Close()
		if e.admit(1, &testConn{guid: 43}) || e.admit(1, &testConn{guid: 44}) {
			t.Fatal("a pending close displaced a live peer")
		}
		e.drop(old.id)
		next, client := pendingGUID(t, e, 43)
		if e.claim(1, 43) != nil {
			t.Fatal("native route still owned")
		}
		// The first native loss observation lags the Go close by 100 ms.
		// BDS finishes draining just inside its own five-second interval.
		time.Sleep(5090 * time.Millisecond)
		synctest.Wait()
		if e.claim(1, 42) != next || next.id == old.id || client.closed.Load() != 0 {
			t.Fatal("valid settings expired during native drain")
		}
		e.drop(old.id)
		buf := make([]byte, len(settings))
		if e.receive(next.id, buf) != len(buf) || !bytes.Equal(buf, settings) || e.receive(next.id, buf) != 0 {
			t.Fatal("replacement must receive exactly its original settings")
		}
		time.Sleep(2 * time.Second)
		synctest.Wait()
		for _, p := range []*peer{resident, next} {
			if e.enqueue(p.id, settings) != 1 {
				t.Fatal("stale timeout reached an attached player")
			}
		}
		for _, c := range []*testConn{live, client} {
			if !bytes.Equal(<-c.out, settings) || c.closed.Load() != 0 {
				t.Fatal("wrong settings reply or closed transport")
			}
			c.ack <- len(settings)
		}
		synctest.Wait()
		if e.completed(resident.id) != 1 || e.completed(next.id) != 1 {
			t.Fatal("independent completions lost after rejoin")
		}
	})
}

func TestSettingsAndClaimHaveSeparateDeadlines(t *testing.T) {
	synctest.Test(t, func(t *testing.T) {
		e := testEndpoint()
		ctx, cancel := context.WithCancel(context.Background())
		defer cancel()
		silent := &testConn{ctx: ctx, guid: 41}
		valid := &testConn{ctx: ctx, guid: 42, in: make(chan []byte, 2)}
		if !e.admit(1, silent) || !e.admit(1, valid) {
			t.Fatal("admission")
		}
		time.Sleep(4900 * time.Millisecond)
		valid.in <- settings
		synctest.Wait()
		time.Sleep(200 * time.Millisecond)
		synctest.Wait()
		if silent.closed.Load() != 1 || valid.closed.Load() != 0 {
			t.Fatal("silent and validated peers shared the first-packet cutoff")
		}
		time.Sleep(5 * time.Second)
		valid.in <- []byte{0xfe, 1}
		synctest.Wait()
		if e.claim(1, 42) != nil || valid.closed.Load() != 0 {
			t.Fatal("reservation lost during handoff")
		}
		time.Sleep(time.Second)
		synctest.Wait()
		if e.claim(1, 0) != nil || valid.closed.Load() != 1 {
			t.Fatal("additional traffic extended the claim deadline")
		}
	})
}

func TestClaimSkipsExpiryAlreadyInFlight(t *testing.T) {
	synctest.Test(t, func(t *testing.T) {
		e := testEndpoint()
		expired, old := pending(t, e)
		ready, live := pendingGUID(t, e, 43)
		firing, release := make(chan struct{}), make(chan struct{})
		e.Lock()
		expired.deadline.Stop()
		expired.deadline = time.AfterFunc(time.Second, func() {
			close(firing)
			<-release // Model the timer callback waiting for the endpoint lock.
			e.expire(expired)
		})
		e.Unlock()
		<-firing
		got := e.claim(1, 0)
		close(release)
		synctest.Wait()
		if got != ready || old.closed.Load() != 1 || live.closed.Load() != 0 || e.claim(1, 0) != nil {
			t.Fatal("an already firing expiry yielded its slot to a late claim")
		}
	})
}

func TestReceiveQueuePressure(t *testing.T) {
	synctest.Test(t, func(t *testing.T) {
		e := testEndpoint()
		p, client := connected(t, e)
		if e.receive(p.id, make([]byte, 16)) != len(settings) {
			t.Fatal("settings")
		}
		for i := 0; i <= cap(p.queued); i++ {
			client.in <- []byte{0xfe, byte(i)}
		}
		synctest.Wait()
		time.Sleep(4 * time.Second)
		buf := make([]byte, 2)
		for i := 0; i <= cap(p.queued); i++ {
			synctest.Wait()
			if e.receive(p.id, buf) != len(buf) || buf[1] != byte(i) {
				t.Fatal("lost or reordered a queued batch", i)
			}
		}
		time.Sleep(2 * time.Second)
		if e.completed(p.id) < 0 {
			t.Fatal("drained queue was retired")
		}
		for i := 0; i <= cap(p.queued); i++ {
			client.in <- []byte{0xfe, byte(i)}
		}
		synctest.Wait()
		time.Sleep(5 * time.Second)
		synctest.Wait()
		if e.completed(p.id) != -1 || client.closed.Load() != 1 {
			t.Fatal("stalled queue must close once")
		}
	})
}

func TestSettingsOnlyTimeout(t *testing.T) {
	synctest.Test(t, func(t *testing.T) {
		e := testEndpoint()
		idle, stalled := connected(t, e)
		active, client := pendingGUID(t, e, 43)
		if e.claim(1, 0) != active {
			t.Fatal("missing second slot")
		}
		for _, p := range []*peer{idle, active} {
			if e.receive(p.id, make([]byte, 32)) != len(settings) {
				t.Fatal("missing settings")
			}
		}
		time.Sleep(59 * time.Second)
		synctest.Wait()
		if e.completed(idle.id) != 0 || e.completed(active.id) != 0 {
			t.Fatal("premature timeout")
		}
		client.in <- []byte{0xfe, 1, 0}
		synctest.Wait()
		if e.receive(active.id, make([]byte, 32)) != 3 {
			t.Fatal("second batch was not delivered")
		}
		time.Sleep(2 * time.Second)
		synctest.Wait()
		if e.completed(idle.id) != -1 || stalled.closed.Load() != 1 {
			t.Fatal("settings-only slot not released")
		}
		next, replacement := connected(t, e)
		replacement.in <- []byte{0xfe, 1, 0}
		synctest.Wait()
		time.Sleep(2 * time.Minute)
		synctest.Wait()
		if e.completed(next.id) != 0 || e.completed(active.id) != 0 {
			t.Fatal("continued traffic was subject to the first-batch timeout")
		}
	})
}
