package mental1104

import (
	"context"
	"errors"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

func TestSingleFlightCoalescesSameKey(t *testing.T) {
	var group SingleFlightGroup[string, string]
	started := make(chan struct{})
	release := make(chan struct{})
	var calls atomic.Int32

	loader := func(context.Context) (string, error) {
		if calls.Add(1) == 1 {
			close(started)
		}
		<-release
		return "value", nil
	}

	const workers = 8
	results := make(chan SingleFlightResult[string], workers)
	errs := make(chan error, workers)
	go func() {
		result, err := group.Do(context.Background(), "product:123", loader)
		results <- result
		errs <- err
	}()
	<-started
	for i := 1; i < workers; i++ {
		go func() {
			result, err := group.Do(context.Background(), "product:123", loader)
			results <- result
			errs <- err
		}()
	}
	time.Sleep(20 * time.Millisecond)
	close(release)

	shared := 0
	for i := 0; i < workers; i++ {
		if err := <-errs; err != nil {
			t.Fatal(err)
		}
		result := <-results
		if result.Value != "value" {
			t.Fatalf("unexpected value: %q", result.Value)
		}
		if result.Shared {
			shared++
		}
	}
	if calls.Load() != 1 {
		t.Fatalf("loader calls = %d, want 1", calls.Load())
	}
	if shared != workers-1 {
		t.Fatalf("shared results = %d, want %d", shared, workers-1)
	}
}

func TestSingleFlightDifferentKeysRunIndependently(t *testing.T) {
	var group SingleFlightGroup[string, int]
	ready := make(chan struct{}, 2)
	release := make(chan struct{})
	var wg sync.WaitGroup
	wg.Add(2)

	for _, item := range []struct {
		key   string
		value int
	}{{"left", 1}, {"right", 2}} {
		item := item
		go func() {
			defer wg.Done()
			result, err := group.Do(context.Background(), item.key, func(context.Context) (int, error) {
				ready <- struct{}{}
				<-release
				return item.value, nil
			})
			if err != nil || result.Value != item.value {
				t.Errorf("key %s: result=%+v err=%v", item.key, result, err)
			}
		}()
	}
	<-ready
	<-ready
	close(release)
	wg.Wait()
}

func TestSingleFlightWaiterCanCancelWithoutStoppingLeader(t *testing.T) {
	var group SingleFlightGroup[string, string]
	started := make(chan struct{})
	release := make(chan struct{})
	leaderDone := make(chan error, 1)

	go func() {
		_, err := group.Do(context.Background(), "key", func(context.Context) (string, error) {
			close(started)
			<-release
			return "ok", nil
		})
		leaderDone <- err
	}()
	<-started

	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	if _, err := group.Do(ctx, "key", func(context.Context) (string, error) {
		t.Fatal("waiter must not run loader")
		return "", nil
	}); !errors.Is(err, context.Canceled) {
		t.Fatalf("got %v, want context.Canceled", err)
	}

	close(release)
	if err := <-leaderDone; err != nil {
		t.Fatal(err)
	}
}

func TestSingleFlightSharesErrorAndRecovers(t *testing.T) {
	var group SingleFlightGroup[string, string]
	started := make(chan struct{})
	release := make(chan struct{})
	var calls atomic.Int32
	loader := func(context.Context) (string, error) {
		if calls.Add(1) == 1 {
			close(started)
		}
		<-release
		return "", errors.New("boom")
	}

	first := make(chan error, 1)
	second := make(chan error, 1)
	go func() {
		_, err := group.Do(context.Background(), "key", loader)
		first <- err
	}()
	<-started
	go func() {
		_, err := group.Do(context.Background(), "key", loader)
		second <- err
	}()
	time.Sleep(20 * time.Millisecond)
	close(release)
	if err := <-first; err == nil || err.Error() != "boom" {
		t.Fatalf("first error = %v", err)
	}
	if err := <-second; err == nil || err.Error() != "boom" {
		t.Fatalf("second error = %v", err)
	}
	if calls.Load() != 1 {
		t.Fatalf("loader calls = %d, want 1", calls.Load())
	}

	result, err := group.Do(context.Background(), "key", func(context.Context) (string, error) {
		return "recovered", nil
	})
	if err != nil || result.Value != "recovered" {
		t.Fatalf("result=%+v err=%v", result, err)
	}
}
