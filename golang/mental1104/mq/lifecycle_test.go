package mq

import (
	"context"
	"errors"
	"testing"
	"time"
)

// receiptBackend 让两个订阅返回相同后端凭据，记录确认路径及订阅切换。
type receiptBackend struct {
	ack, nack  string
	subscribed bool
	failure    error
}

// Receive 在测试配置错误时返回该错误，否则模拟后端局部编号重复。
func (b *receiptBackend) Receive(context.Context) (BackendMessage, error) {
	return NewBackendMessage(NewMessage([]byte("payload")), "local-1"), b.failure
}

// Acknowledge 记录收到的凭据 id，并传播 ctx 的取消状态。
func (b *receiptBackend) Acknowledge(ctx context.Context, id string) error {
	b.ack = id
	return ctx.Err()
}

// NegativeAcknowledge 记录否认凭据 id，并传播 ctx 的取消状态。
func (b *receiptBackend) NegativeAcknowledge(ctx context.Context, id string) error {
	b.nack = id
	return ctx.Err()
}

// Unsubscribe 取消当前订阅，立即完成。
func (b *receiptBackend) Unsubscribe(context.Context) error { b.subscribed = false; return nil }

// Resubscribe 恢复同一订阅，立即完成。
func (b *receiptBackend) Resubscribe(context.Context) error { b.subscribed = true; return nil }

// Close 释放测试订阅，立即完成。
func (b *receiptBackend) Close(context.Context) error { b.subscribed = false; return nil }

// TestReceiptOwner 验证仅接收该消息的消费者可以提交或否认凭据。
func TestReceiptOwner(t *testing.T) {
	ctx := context.Background()
	a, b := &receiptBackend{subscribed: true}, &receiptBackend{subscribed: true}
	first, err := NewConsumer(a)
	if err != nil {
		t.Fatal(err)
	}
	second, err := NewConsumer(b)
	if err != nil {
		t.Fatal(err)
	}
	// 两个订阅各自取到相同凭据，不能互相提交。
	one, err := first.Receive(ctx)
	if err != nil {
		t.Fatal(err)
	}
	two, err := second.Receive(ctx)
	if err != nil {
		t.Fatal(err)
	}
	if !errors.Is(second.Acknowledge(ctx, one), ErrInvalidMessage) || !errors.Is(first.NegativeAcknowledge(ctx, two), ErrInvalidMessage) || b.ack != "" || a.nack != "" {
		t.Fatal("foreign receipt accepted")
	}
	if err := first.Acknowledge(ctx, CloneMessage(one)); err != nil || a.ack != "local-1" {
		t.Fatalf("ack: %v", err)
	}
	if err := second.NegativeAcknowledge(ctx, two); err != nil || b.nack != "local-1" {
		t.Fatalf("nack: %v", err)
	}
	if first.Unsubscribe(ctx) != nil || a.subscribed || first.Resubscribe(ctx) != nil || !a.subscribed {
		t.Fatal("subscription state")
	}
	if first.Close(ctx) != nil || second.Close(ctx) != nil || a.subscribed || b.subscribed {
		t.Fatal("close")
	}
	if !errors.Is(first.Acknowledge(ctx, one), ErrClosed) {
		t.Fatal("ack after close")
	}
}

// TestStopFinishesDecision 让 handler 在 Stop 触发后才返回，确认已处理消息仍可提交。
func TestStopFinishesDecision(t *testing.T) {
	for _, closeDirectly := range []bool{false, true} {
		ctx, cancel := context.WithTimeout(context.Background(), 3*time.Second)
		defer cancel()
		b := &receiptBackend{}
		c, err := NewConsumer(b)
		if err != nil {
			t.Fatal(err)
		}
		entered := make(chan struct{})
		// handler 观察到本轮停止后，仍对已经处理的消息返回成功决策。
		if err := c.Start(ctx, func(run context.Context, _ Message) (ConsumeAction, error) {
			close(entered)
			<-run.Done()
			return ConsumeAcknowledge, nil
		}); err != nil {
			t.Fatal(err)
		}
		select {
		case <-entered:
		case <-ctx.Done():
			t.Fatal(ctx.Err())
		}
		finish := c.Stop
		if closeDirectly {
			finish = c.Close
		}
		if err := finish(ctx); err != nil || b.ack != "local-1" {
			t.Fatalf("stop: %v, ack=%s", err, b.ack)
		}
		if err := c.Close(ctx); err != nil {
			t.Fatal(err)
		}
	}
}

// TestReceiveFailure 验证超时和后端错误均不产生隐式确认。
func TestReceiveFailure(t *testing.T) {
	b := &receiptBackend{}
	c, err := NewConsumer(b)
	if err != nil {
		t.Fatal(err)
	}
	for _, failure := range []error{ErrTimeout, errors.New("offline")} {
		b.failure = failure
		if _, err := c.Receive(context.Background()); !errors.Is(err, failure) || b.ack != "" || b.nack != "" {
			t.Fatalf("receive: %v", err)
		}
	}
	if err := c.Close(context.Background()); err != nil {
		t.Fatal(err)
	}
}

// deliveryBackend 在同步发送期间允许测试控制释放时机，异步路径注入重复完成信号。
type deliveryBackend struct {
	entered, release chan struct{}
	failure          error
	closes           int
}

// Send 等待测试释放本次发送，再返回配置的结果。
func (b *deliveryBackend) Send(context.Context, Message) (SendResult, error) {
	close(b.entered)
	<-b.release
	return SendResult{Err: b.failure}, b.failure
}

// SendAsync 两次报告相同结果，用于验证外层仅向 callback 交付一次。
func (b *deliveryBackend) SendAsync(_ context.Context, _ Message, callback DeliveryCallback) error {
	callback(SendResult{Err: b.failure})
	callback(SendResult{Err: b.failure})
	return nil
}

// Close 记录后端释放次数。
func (b *deliveryBackend) Close(context.Context) error { b.closes++; return nil }

// TestProducerDelivery 验证同步结果、异步成功和失败回调、重入关闭与关闭后的拒绝。
func TestProducerDelivery(t *testing.T) {
	ctx := context.Background()
	for _, failure := range []error{nil, errors.New("unavailable")} {
		b := &deliveryBackend{failure: failure, entered: make(chan struct{}), release: make(chan struct{})}
		p, err := NewProducer(b)
		if err != nil {
			t.Fatal(err)
		}
		close(b.release)
		message := NewMessage([]byte("demo"))
		if result, err := p.Send(ctx, message); !errors.Is(err, failure) || !errors.Is(result.Err, failure) {
			t.Fatalf("send: %v", err)
		}
		var calls int
		// 完成回调可以安全关闭共享的 producer。
		err = p.Async().SendAsync(ctx, message, func(result SendResult) {
			calls++
			if !errors.Is(result.Err, failure) {
				t.Errorf("delivery: %v", result.Err)
			}
			if err := p.Close(ctx); err != nil {
				t.Error(err)
			}
		})
		if err != nil || calls != 1 || p.Close(ctx) != nil || b.closes != 1 {
			t.Fatalf("submit: %v, calls=%d closes=%d", err, calls, b.closes)
		}
		if _, err := p.Send(ctx, message); !errors.Is(err, ErrClosed) {
			t.Fatalf("closed send: %v", err)
		}
		if err := p.Async().SendAsync(ctx, message, nil); !errors.Is(err, ErrClosed) {
			t.Fatalf("closed submit: %v", err)
		}
	}
}

// TestCanceledCloseStillReleases 验证首个等待者取消后，发送结束仍能释放后端。
func TestCanceledCloseStillReleases(t *testing.T) {
	b := &deliveryBackend{entered: make(chan struct{}), release: make(chan struct{})}
	p, err := NewProducer(b)
	if err != nil {
		t.Fatal(err)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Second)
	defer cancel()
	sent := make(chan error, 1)
	// 确保首个 Close 遇到在途的同步发送。
	go func() { _, err := p.Send(ctx, NewMessage([]byte("busy"))); sent <- err }()
	<-b.entered
	first, stop := context.WithCancel(ctx)
	stop()
	err = p.Close(first)
	close(b.release)
	if !errors.Is(err, ErrCanceled) {
		t.Fatalf("canceled wait: %v", err)
	}
	if err := <-sent; err != nil {
		t.Fatal(err)
	}
	if err := p.Close(ctx); err != nil || b.closes != 1 {
		t.Fatalf("final close: %v, closes=%d", err, b.closes)
	}
}
