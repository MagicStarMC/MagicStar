package main

import (
	"context"
	"runtime"
	"testing"
)

// Drive the actual reader between two in-memory queues, with no UDP or BDS.
func BenchmarkReceiveBatch(b *testing.B) {
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	e := testEndpoint()
	c := &testConn{guid: 42, ctx: ctx, in: make(chan []byte, 1)}
	if !e.admit(1, c) {
		b.Fatal("admission")
	}
	c.in <- settings
	p := e.claim(1, 0)
	for p == nil {
		runtime.Gosched()
		p = e.claim(1, 0)
	}
	defer e.drop(p.id)
	<-p.queued
	frame := []byte{0xfe, 1}
	c.in <- frame
	<-p.queued
	b.ReportAllocs()
	b.ResetTimer()
	for i := 0; i < b.N; i++ {
		c.in <- frame
		if len(<-p.queued) != len(frame) {
			b.Fatal("missing batch")
		}
	}
}
