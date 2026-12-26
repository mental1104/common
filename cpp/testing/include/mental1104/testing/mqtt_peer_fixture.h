#pragma once

#include "mental1104/extensions/mqtt/client.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace mental1104 {
namespace testing {

/// 等待一条 MQTT 消息的测试结果。
///
/// status.ok 为 true 时 message 有效；失败时 message 保持默认值。
struct MqttWaitResult {
  mqtt::Result status;
  mqtt::Message message;

  static MqttWaitResult success(const mqtt::Message &message);

  static MqttWaitResult failure(const mqtt::Result &status);

private:
  MqttWaitResult(const mqtt::Result &status, const mqtt::Message &message);
};

/// 可组合的 MQTT 对端测试资产。
///
/// MqttPeerFixture 不继承 ::testing::Test。它通过组合 mqtt::Client 提供两层能力：
/// 1. publish/subscribe/unsubscribe 等 MQTT 原语；
/// 2. wait_message/request 等测试专属等待与请求应答便利接口。
///
/// 收到的消息由 fixture 复制并缓存，wait_message 会消费第一条精确匹配 topic 的消息。
/// request 是顺序测试的便利封装，会按 subscribe(response) -> publish(request)
/// -> wait(response) 执行；并发请求或业务 TID 关联应由调用方使用原语自行表达。
class MqttPeerFixture {
public:
  explicit MqttPeerFixture(const mqtt::ClientOptions &options);

  ~MqttPeerFixture() noexcept;

  MqttPeerFixture(const MqttPeerFixture &) = delete;
  MqttPeerFixture &operator=(const MqttPeerFixture &) = delete;
  MqttPeerFixture(MqttPeerFixture &&) = delete;
  MqttPeerFixture &operator=(MqttPeerFixture &&) = delete;

  mqtt::Result start();

  mqtt::Result stop();

  mqtt::Result publish(const std::string &topic, const std::string &payload,
                       mqtt::QoS qos = mqtt::QoS::AtMostOnce,
                       bool retained = false);

  mqtt::Result subscribe(const std::string &topic_filter,
                         mqtt::QoS qos = mqtt::QoS::AtMostOnce);

  mqtt::Result unsubscribe(const std::string &topic_filter);

  MqttWaitResult wait_message(const std::string &topic,
                              std::chrono::milliseconds timeout);

  MqttWaitResult request(const std::string &request_topic,
                         const std::string &response_topic,
                         const std::string &payload,
                         std::chrono::milliseconds timeout,
                         mqtt::QoS qos = mqtt::QoS::AtMostOnce);

  std::vector<mqtt::Message> received_messages() const;

  void clear_messages();

private:
  void on_message(const mqtt::Message &message);

  mqtt::Client client_;
  mutable std::mutex messages_mutex_;
  std::condition_variable messages_cv_;
  std::deque<mqtt::Message> messages_;

  mutable std::mutex subscriptions_mutex_;
  std::set<std::string> subscriptions_;

  // request 是便利串行路径；加锁避免同一 fixture 的两个 request 相互消费响应。
  std::mutex request_mutex_;
};

} // namespace testing
} // namespace mental1104
