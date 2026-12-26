#pragma once

#include <memory>

#include "mental1104/extensions/mq/domain.h"

namespace mental1104 {
namespace mq {

/// 后端私有确认凭据的多态基类。
///
/// 具体 Kafka/Pulsar Receipt 只在对应 backend 源文件中定义；公共 Message 不保存
/// SDK 对象。
class Receipt {
public:
    virtual ~Receipt() {}
};
/// Receipt 的共享所有权类型；从 receive 成功持续到 ack/nack 或 backend 关闭。
typedef std::shared_ptr<Receipt> ReceiptPtr;

/// ConsumerBackend 返回给 Bridge 的消息和私有确认凭据。
struct BackendMessage {
    Message message;
    ReceiptPtr receipt;
};

/// 一次后端 receive 的结果。
struct ReceiveResult {
    bool ok;
    BackendMessage value;
    MQError error;
    static ReceiveResult success(const BackendMessage &value);
    static ReceiveResult failure(const MQError &error);
};

/// Producer Bridge 依赖的后端实现接口。
///
/// 实现负责 SDK 连接和在途请求；close 必须幂等，并等待所有已接受的异步请求
/// 产生最终结果。接口对象通过 unique_ptr/shared_ptr
/// 管理，不使用拥有所有权的裸指针。
class IProducerBackend {
public:
    virtual ~IProducerBackend() {}
    virtual SendResult send(const Message &message) = 0;
    virtual OperationResult send_async(
        const Message &message, const DeliveryCallback &callback) = 0;
    virtual OperationResult close() = 0;
};

/// Consumer Bridge 依赖的后端实现接口。
///
/// SDK Message 只通过 Receipt 在本接口内部流转；Bridge 的工作线程负责
/// start/stop， 后端只提供单次 receive 与确认操作。
class IConsumerBackend {
public:
    virtual ~IConsumerBackend() {}
    virtual ReceiveResult receive(int timeout_millis) = 0;
    virtual OperationResult acknowledge(const ReceiptPtr &receipt) = 0;
    virtual OperationResult negative_acknowledge(const ReceiptPtr &receipt) = 0;
    virtual OperationResult unsubscribe() = 0;
    virtual OperationResult resubscribe() = 0;
    virtual OperationResult close() = 0;
};

}  // namespace mq
}  // namespace mental1104
