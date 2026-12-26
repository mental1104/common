#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>

namespace mental1104 {
namespace mqtt {

/// MQTT QoS 等级。
///
/// 类型直接表达 MQTT 协议的三个合法等级，避免调用方通过裸整数传入无效值。
enum class QoS {
    AtMostOnce = 0,
    AtLeastOnce = 1,
    ExactlyOnce = 2,
};

/// MQTT 客户端操作错误类型。
enum class ErrorCode {
    None,
    InvalidArgument,
    Unavailable,
    NotConnected,
    Backend,
    Timeout,
};

/// MQTT 客户端操作结果。
///
/// Result 使用值语义返回稳定错误信息，不把 libmosquitto
/// 的错误码泄漏到公共接口。
struct Result {
    bool ok;
    ErrorCode code;
    std::string message;

    static Result success();

    static Result failure(ErrorCode code, const std::string &message);

private:
    Result(
        bool ok_value, ErrorCode code_value, const std::string &message_value);
};

/// MQTT 客户端连接参数。
struct ClientOptions {
    std::string host;
    int port;
    std::string client_id;
    int keep_alive_seconds;
    bool clean_session;
    std::chrono::milliseconds connect_timeout;

    ClientOptions();
};

/// 一条已经从 broker 接收并复制到本地存储的 MQTT 消息。
struct Message {
    std::string topic;
    std::string payload;
    QoS qos;
    bool retained;

    Message();
};

/// MQTT 消息回调。
///
/// 回调由客户端网络线程触发；需要跨线程保存消息时可直接复制 Message。
typedef std::function<void(const Message &)> MessageHandler;

bool available();

/// 面向业务和测试公共复用的 MQTT 原语客户端。
///
/// Client 只负责连接、发布、订阅、取消订阅和消息回调，不提供等待消息、
/// 请求应答、断言或故障注入等测试语义。底层 SDK 被隐藏在实现文件中。
///
/// Client 不可复制和移动，避免网络线程 callback 持有的 userdata 在对象迁移时
/// 出现生命周期歧义。析构会尽力断开连接并回收网络线程。
class Client {
public:
    explicit Client(const ClientOptions &options);

    ~Client() noexcept;

    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;
    Client(Client &&) = delete;
    Client &operator=(Client &&) = delete;

    Result connect();

    Result disconnect();

    Result publish(const std::string &topic, const std::string &payload,
        QoS qos = QoS::AtMostOnce, bool retained = false);

    Result subscribe(
        const std::string &topic_filter, QoS qos = QoS::AtMostOnce);

    Result unsubscribe(const std::string &topic_filter);

    void set_message_handler(const MessageHandler &handler);

    bool connected() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace mqtt
}  // namespace mental1104
