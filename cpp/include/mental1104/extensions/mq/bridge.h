#pragma once

#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

#include "mental1104/extensions/mq/backend.h"

namespace mental1104 {
namespace mq {

class AsyncProducer;
class ProducerState;

/// 同步 Producer Bridge。
///
/// Producer 独占或共享一个 IProducerBackend，并可通过 async()
/// 创建共享同一状态的 AsyncProducer。类型不可复制、可移动；析构函数 noexcept
/// 并尽力幂等关闭。
class Producer {
public:
    explicit Producer(std::unique_ptr<IProducerBackend> backend);
    explicit Producer(const std::shared_ptr<IProducerBackend> &backend);
    ~Producer() noexcept;
    Producer(const Producer &) = delete;
    Producer &operator=(const Producer &) = delete;
    Producer(Producer &&other) noexcept;
    Producer &operator=(Producer &&other) noexcept;

    SendResult send(const Message &message);
    void send(const Record &record);
    AsyncProducer async() const;
    void send_async(const Record &record,
        const SendCallback &callback = SendCallback()) const;
    OperationResult close();

private:
    std::shared_ptr<ProducerState> state_;
    friend class AsyncProducer;
};

/// Producer 的异步 facade，不单独创建 SDK client。
///
/// callback 在线程边界外执行，异常被隔离；关闭任一 facade 都会关闭共享状态。
class AsyncProducer {
public:
    AsyncProducer();
    explicit AsyncProducer(const std::shared_ptr<ProducerState> &state);
    OperationResult send_async(
        Message message, const DeliveryCallback &callback) const;
    OperationResult close();

private:
    std::shared_ptr<ProducerState> state_;
};

class ConsumerState;

/// Consumer Bridge，统一管理消费线程、确认和生命周期。
///
/// start 非阻塞并创建一个 Bridge 自有线程；同一 Consumer 的 handler 串行执行。
/// stop 等待当前 receive/handler 并允许重启；close 隐含 stop 且关闭后不可重启。
class Consumer {
public:
    explicit Consumer(std::unique_ptr<IConsumerBackend> backend);
    explicit Consumer(const std::shared_ptr<IConsumerBackend> &backend,
        const MessageListener &listener = MessageListener());
    ~Consumer() noexcept;
    Consumer(const Consumer &) = delete;
    Consumer &operator=(const Consumer &) = delete;
    Consumer(Consumer &&other) noexcept;
    Consumer &operator=(Consumer &&other) noexcept;

    OperationResult start(const MessageHandler &handler);
    OperationResult stop();
    OperationResult close();
    bool running() const;

    MessagePtr receive(int timeout_millis = -1);
    void acknowledge(const MessagePtr &message);
    void negative_acknowledge(const MessagePtr &message);
    void unsubscribe();
    void resubscribe();

private:
    std::shared_ptr<ConsumerState> state_;
};

}  // namespace mq
}  // namespace mental1104
