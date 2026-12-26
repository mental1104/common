#include "mental1104/composition/concurrency/coroutine/coroutine_scheduler.h"

#if M1104_HAS_CXX20
namespace mental1104 {

BasicCoroutineScheduler::BasicCoroutineScheduler(
    IExecutor &executor, std::size_t scheduler_workers)
    : executor_(executor), stopping_(false), pending_(0) {
    this->start(scheduler_workers);
}

BasicCoroutineScheduler::~BasicCoroutineScheduler() { this->stop(); }

void BasicCoroutineScheduler::spawn_task(Task t) {
    {
        std::lock_guard<std::mutex> lock(this->mutex_);
        this->ready_.push(std::move(t));
        ++this->pending_;
    }
}

void BasicCoroutineScheduler::wait_all() {
    using namespace std::chrono_literals;
    while (this->pending_.load(std::memory_order_acquire) > 0) {
        std::this_thread::sleep_for(1ms);
    }
}

void BasicCoroutineScheduler::stop() {
    bool expected = false;
    if (!this->stopping_.compare_exchange_strong(expected, true)) {
        return;  // 已经停过
    }
}

void BasicCoroutineScheduler::start(std::size_t workers) {
    if (workers == 0) workers = 1;
    for (std::size_t i = 0; i < workers; ++i) {
        this->executor_.execute([this] { this->scheduler_loop(); });
    }
}

void BasicCoroutineScheduler::scheduler_loop() {
    using namespace std::chrono_literals;

    while (!this->stopping_.load(std::memory_order_acquire)) {
        Task t;

        {
            std::lock_guard<std::mutex> lock(this->mutex_);
            if (!this->ready_.empty()) {
                t = std::move(this->ready_.front());
                this->ready_.pop();
            }
        }

        if (!t) {
            std::this_thread::sleep_for(1ms);
            continue;
        }

        t.resume();

        if (t.done()) {
            this->pending_.fetch_sub(1, std::memory_order_acq_rel);
        } else {
            std::lock_guard<std::mutex> lock(this->mutex_);
            this->ready_.push(std::move(t));
        }
    }
}

}  // namespace mental1104
#endif
