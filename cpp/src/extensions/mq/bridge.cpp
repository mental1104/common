#include "mental1104/extensions/mq/bridge.h"

#include <atomic>
#include <future>
#include <utility>

namespace mental1104 {
namespace mq {

/// Producer 与 AsyncProducer 共享的线程安全状态。
///
/// mutex/cv 保护关闭状态和操作计数；backend 的所有权由 shared_ptr
/// 持有，保证异步 completion 在 Producer facade 销毁后仍可安全完成。close
/// 等待同步调用、backend 关闭以及所有已接受 callback 完成派发。
class ProducerState : public std::enable_shared_from_this<ProducerState> {
public:
    explicit ProducerState(const std::shared_ptr<IProducerBackend> &backend)
        : backend(backend),
          closing(false),
          closed(false),
          active_sync(0),
          pending_async(0) {}

    SendResult send(const Message &message) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (closing || closed)
                return SendResult::failure(
                    MQError(closed ? ErrorCode::Closed : ErrorCode::Closing,
                        "send", "producer is closed"));
            ++active_sync;
        }
        SendResult result;
        try {
            result = backend->send(message);
        } catch (...) {
            result =
                SendResult::failure(exception_error("send", std::string()));
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            --active_sync;
        }
        cv.notify_all();
        return result;
    }

    OperationResult send_async(
        Message message, const DeliveryCallback &callback) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (closing || closed)
                return OperationResult::failure(
                    MQError(closed ? ErrorCode::Closed : ErrorCode::Closing,
                        "send_async", "producer is closed"));
            ++pending_async;
        }

        /// 单个异步请求的完成状态。
        struct Completion {
            std::atomic<bool> done;
            std::shared_ptr<ProducerState> state;
            DeliveryCallback callback;

            Completion(const std::shared_ptr<ProducerState> &state,
                const DeliveryCallback &callback)
                : done(false), state(state), callback(callback) {}

            void finish(const SendResult &result) {
                if (done.exchange(true)) return;
                if (callback) {
                    std::shared_ptr<std::promise<void>> started(
                        new std::promise<void>());
                    std::future<void> ready = started->get_future();
                    DeliveryCallback user_callback = callback;
                    std::thread([started, user_callback, result]() {
                        started->set_value();
                        try {
                            user_callback(result);
                        } catch (...) {
                            // 用户 callback 不能破坏 backend callback
                            // 线程或关闭状态。
                        }
                    }).detach();
                    ready.wait();
                }
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    if (state->pending_async > 0) --state->pending_async;
                }
                state->cv.notify_all();
            }
        };

        std::shared_ptr<Completion> completion(
            new Completion(shared_from_this(), callback));
        OperationResult accepted;
        try {
            accepted = backend->send_async(
                message, [completion](const SendResult &result) {
                    completion->finish(result);
                });
        } catch (...) {
            accepted = OperationResult::failure(
                exception_error("send_async", std::string()));
        }
        if (!accepted.ok && !completion->done.exchange(true)) {
            // 同步拒绝不属于“已接受请求”，因此不调用用户 callback。
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (pending_async > 0) --pending_async;
            }
            cv.notify_all();
        } else if (!accepted.ok) {
            // 后端已经同步完成 callback；该请求按已接受成功处理。
            return OperationResult::success();
        }
        return accepted;
    }

    OperationResult close() {
        {
            std::unique_lock<std::mutex> lock(mutex);
            if (closed) return close_result;
            if (closing) {
                cv.wait(lock, [this]() { return closed; });
                return close_result;
            }
            closing = true;
            cv.wait(lock, [this]() { return active_sync == 0; });
        }
        OperationResult backend_result;
        try {
            backend_result = backend->close();
        } catch (...) {
            backend_result = OperationResult::failure(
                exception_error("close", std::string()));
        }
        {
            std::unique_lock<std::mutex> lock(mutex);
            cv.wait(lock, [this]() { return pending_async == 0; });
            close_result = backend_result;
            closed = true;
            closing = false;
        }
        cv.notify_all();
        return backend_result;
    }

    std::shared_ptr<IProducerBackend> backend;
    std::mutex mutex;
    std::condition_variable cv;
    bool closing;
    bool closed;
    std::size_t active_sync;
    std::size_t pending_async;
    OperationResult close_result;
};

Producer::Producer(std::unique_ptr<IProducerBackend> backend)
    : state_(new ProducerState(
          std::shared_ptr<IProducerBackend>(std::move(backend)))) {
    if (!state_->backend)
        throw MQException(MQError(
            ErrorCode::InvalidConfig, "Producer", "backend must not be null"));
}

Producer::Producer(const std::shared_ptr<IProducerBackend> &backend)
    : state_(new ProducerState(backend)) {
    if (!backend)
        throw MQException(MQError(
            ErrorCode::InvalidConfig, "Producer", "backend must not be null"));
}

Producer::~Producer() noexcept {
    if (state_) {
        try {
            state_->close();
        } catch (...) {
        }
    }
}

Producer::Producer(Producer &&other) noexcept
    : state_(std::move(other.state_)) {}

Producer &Producer::operator=(Producer &&other) noexcept {
    if (this != &other) {
        if (state_) {
            try {
                state_->close();
            } catch (...) {
            }
        }
        state_ = std::move(other.state_);
    }
    return *this;
}

SendResult Producer::send(const Message &message) {
    return state_ ? state_->send(message)
                  : SendResult::failure(MQError(
                        ErrorCode::Closed, "send", "producer has no backend"));
}

void Producer::send(const Record &record) {
    Message message;
    message.payload = record;
    SendResult result = send(message);
    if (!result.ok) throw MQException(result.error);
}

AsyncProducer Producer::async() const { return AsyncProducer(state_); }

void Producer::send_async(
    const Record &record, const SendCallback &callback) const {
    Message message;
    message.payload = record;
    OperationResult result = async().send_async(message, callback);
    if (!result.ok) throw MQException(result.error);
}

OperationResult Producer::close() {
    return state_ ? state_->close() : OperationResult::success();
}

AsyncProducer::AsyncProducer() {}

AsyncProducer::AsyncProducer(const std::shared_ptr<ProducerState> &state)
    : state_(state) {}

OperationResult AsyncProducer::send_async(
    Message message, const DeliveryCallback &callback) const {
    return state_ ? state_->send_async(message, callback)
                  : OperationResult::failure(MQError(ErrorCode::Closed,
                        "send_async", "producer has no backend"));
}

OperationResult AsyncProducer::close() {
    return state_ ? state_->close() : OperationResult::success();
}

/// Consumer Bridge 的共享线程与确认状态。
///
/// worker 只由 start 创建，stop/close 负责 join；handler 在 worker 中串行执行。
/// 手动 receive 使用 receipts 将 MessagePtr 映射为 backend 私有 Receipt。
class ConsumerState : public std::enable_shared_from_this<ConsumerState> {
public:
    explicit ConsumerState(const std::shared_ptr<IConsumerBackend> &backend,
        const MessageListener &listener)
        : backend(backend),
          listener(listener),
          running(false),
          stopping(false),
          closed(false) {}

    ~ConsumerState() {
        try {
            close();
        } catch (...) {
        }
    }

    OperationResult start(const MessageHandler &handler) {
        std::lock_guard<std::mutex> lock(mutex);
        if (closed)
            return OperationResult::failure(
                MQError(ErrorCode::Closed, "start", "consumer is closed"));
        if (running)
            return OperationResult::failure(MQError(ErrorCode::AlreadyStarted,
                "start", "consumer is already running"));
        if (!handler)
            return OperationResult::failure(MQError(ErrorCode::InvalidConfig,
                "start", "handler must not be empty"));
        if (worker.joinable()) worker.join();
        current_handler = handler;
        stopping = false;
        running = true;
        std::shared_ptr<ConsumerState> self = shared_from_this();
        worker = std::thread([self]() { self->run_loop(); });
        return OperationResult::success();
    }

    void run_loop() {
        for (;;) {
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (stopping || closed) break;
            }
            ReceiveResult received;
            try {
                received = backend->receive(100);
            } catch (...) {
                received = ReceiveResult::failure(
                    exception_error("receive", std::string()));
            }
            if (!received.ok) {
                if (received.error.code == ErrorCode::Timeout ||
                    received.error.code == ErrorCode::Canceled)
                    continue;
                std::lock_guard<std::mutex> lock(mutex);
                last_error = received.error;
                break;
            }

            HandlerResult handled;
            try {
                handled = current_handler(received.value.message);
            } catch (const std::exception &e) {
                handled = HandlerResult::failure(
                    MQError(ErrorCode::Handler, "handler", e.what()));
            } catch (...) {
                handled = HandlerResult::failure(MQError(ErrorCode::Handler,
                    "handler", "handler threw an unknown exception"));
            }

            OperationResult action = OperationResult::success();
            if (!handled.error.empty() ||
                handled.action == ConsumeAction::NegativeAcknowledge)
                action = backend->negative_acknowledge(received.value.receipt);
            else if (handled.action == ConsumeAction::Acknowledge)
                action = backend->acknowledge(received.value.receipt);
            if (!action.ok) {
                std::lock_guard<std::mutex> lock(mutex);
                last_error = action.error;
            }
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            running = false;
            stopping = false;
        }
        cv.notify_all();
    }

    OperationResult stop() {
        std::thread joiner;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!running && !worker.joinable())
                return OperationResult::success();
            stopping = true;
            if (worker.joinable()) joiner = std::move(worker);
        }
        if (joiner.joinable()) {
            if (joiner.get_id() == std::this_thread::get_id()) {
                joiner.detach();
                return OperationResult::success();
            }
            joiner.join();
        }
        return OperationResult::success();
    }

    OperationResult close() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (closed) return close_result;
            closed = true;
            receipts.clear();
            stopping = true;
        }
        stop();
        OperationResult result;
        try {
            result = backend->close();
        } catch (...) {
            result = OperationResult::failure(
                exception_error("close", std::string()));
        }
        std::lock_guard<std::mutex> lock(mutex);
        close_result = result;
        return result;
    }

    void change_subscription(bool subscribe) {
        std::lock_guard<std::mutex> lock(mutex);
        if (closed || running)
            throw MQException(
                MQError(closed ? ErrorCode::Closed : ErrorCode::AlreadyStarted,
                    "subscription", "consumer is closed or running"));
        OperationResult result =
            subscribe ? backend->resubscribe() : backend->unsubscribe();
        if (!result.ok) throw MQException(result.error);
        // 只有成功切换订阅才让旧凭据失效，正在返回的旧消息也不能重新登记。
        ++subscription;
        receipts.clear();
    }

    MessagePtr receive_manual(int timeout_millis) {
        std::size_t current;
        {
            std::lock_guard<std::mutex> lock(mutex);
            current = subscription;
            if (closed)
                throw MQException(MQError(
                    ErrorCode::Closed, "receive", "consumer is closed"));
            if (running)
                throw MQException(MQError(ErrorCode::AlreadyStarted, "receive",
                    "manual receive is unavailable while consumer is started"));
        }
        ReceiveResult result = backend->receive(timeout_millis);
        if (!result.ok) throw MQException(result.error);
        // 消息可能比消费者活得更久。最后一个句柄释放时同步移除未提交的凭据。
        std::weak_ptr<ConsumerState> owner = shared_from_this();
        MessagePtr message(
            new Message(result.value.message), [owner](Message *item) {
                if (auto state = owner.lock()) {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    state->receipts.erase(item);
                }
                delete item;
            });
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (closed || subscription != current)
                throw MQException(MQError(
                    ErrorCode::Canceled, "receive", "subscription changed"));
            receipts[message.get()] = result.value.receipt;
        }
        if (listener) listener(message);
        return message;
    }

    ReceiptPtr take_receipt(const MessagePtr &message) {
        if (!message)
            throw MQException(MQError(ErrorCode::InvalidMessage, "receipt",
                "message must not be null"));
        std::lock_guard<std::mutex> lock(mutex);
        if (closed)
            throw MQException(
                MQError(ErrorCode::Closed, "receipt", "consumer is closed"));
        std::map<const Message *, ReceiptPtr>::iterator it =
            receipts.find(message.get());
        if (it == receipts.end())
            throw MQException(MQError(ErrorCode::InvalidMessage, "receipt",
                "message does not belong to this consumer"));
        ReceiptPtr receipt = it->second;
        receipts.erase(it);
        return receipt;
    }

    std::shared_ptr<IConsumerBackend> backend;
    MessageListener listener;
    MessageHandler current_handler;
    mutable std::mutex mutex;
    std::condition_variable cv;
    std::thread worker;
    bool running;
    bool stopping;
    bool closed;
    MQError last_error;
    OperationResult close_result;
    std::size_t subscription = 0;
    std::map<const Message *, ReceiptPtr> receipts;
};

Consumer::Consumer(std::unique_ptr<IConsumerBackend> backend)
    : state_(new ConsumerState(
          std::shared_ptr<IConsumerBackend>(std::move(backend)),
          MessageListener())) {
    if (!state_->backend)
        throw MQException(MQError(
            ErrorCode::InvalidConfig, "Consumer", "backend must not be null"));
}

Consumer::Consumer(const std::shared_ptr<IConsumerBackend> &backend,
    const MessageListener &listener)
    : state_(new ConsumerState(backend, listener)) {
    if (!backend)
        throw MQException(MQError(
            ErrorCode::InvalidConfig, "Consumer", "backend must not be null"));
}

Consumer::~Consumer() noexcept {
    if (state_) {
        try {
            state_->close();
        } catch (...) {
        }
    }
}

Consumer::Consumer(Consumer &&other) noexcept
    : state_(std::move(other.state_)) {}

Consumer &Consumer::operator=(Consumer &&other) noexcept {
    if (this != &other) {
        if (state_) {
            try {
                state_->close();
            } catch (...) {
            }
        }
        state_ = std::move(other.state_);
    }
    return *this;
}

OperationResult Consumer::start(const MessageHandler &handler) {
    return state_ ? state_->start(handler)
                  : OperationResult::failure(MQError(
                        ErrorCode::Closed, "start", "consumer has no backend"));
}

OperationResult Consumer::stop() {
    return state_ ? state_->stop() : OperationResult::success();
}

OperationResult Consumer::close() {
    return state_ ? state_->close() : OperationResult::success();
}

bool Consumer::running() const {
    if (!state_) return false;
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->running;
}

MessagePtr Consumer::receive(int timeout_millis) {
    return state_->receive_manual(timeout_millis);
}

void Consumer::acknowledge(const MessagePtr &message) {
    OperationResult result =
        state_->backend->acknowledge(state_->take_receipt(message));
    if (!result.ok) throw MQException(result.error);
}

void Consumer::negative_acknowledge(const MessagePtr &message) {
    OperationResult result =
        state_->backend->negative_acknowledge(state_->take_receipt(message));
    if (!result.ok) throw MQException(result.error);
}

void Consumer::unsubscribe() { state_->change_subscription(false); }

void Consumer::resubscribe() { state_->change_subscription(true); }

}  // namespace mq
}  // namespace mental1104
