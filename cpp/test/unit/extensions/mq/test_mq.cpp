#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <sstream>
#include <string>

#include "mental1104/extensions/mq/kafka.h"
#include "mental1104/extensions/mq/pulsar.h"

namespace {
using namespace mental1104::mq;

std::string env_value(const char *name) {
    const char *value = std::getenv(name);
    return value && value[0] != '\0' ? std::string(value) : std::string();
}

std::string unique_subscription(const std::string &prefix) {
    std::ostringstream value;
    value
        << prefix << "-"
        << std::chrono::high_resolution_clock::now().time_since_epoch().count();
    return value.str();
}

MessagePtr receive_expected(
    Consumer &consumer, const std::string &expected_payload, int attempts) {
    for (int attempt = 0; attempt < attempts; ++attempt) {
        try {
            MessagePtr message = consumer.receive(1000);
            if (record_to_string(message->payload) == expected_payload)
                return message;

            // 测试 topic 可能残留旧消息；确认后继续等待本轮唯一 payload。
            consumer.acknowledge(message);
        } catch (const MQException &error) {
            if (error.error().code != ErrorCode::Timeout) throw;
        }
    }
    return MessagePtr();
}

void expect_async_callback_can_close(
    Producer &producer, const std::string &payload) {
    std::promise<OperationResult> closed;
    std::future<OperationResult> completed = closed.get_future();
    Message message;
    message.payload = make_record(payload);

    OperationResult accepted = producer.async().send_async(
        message, [&producer, &closed](const SendResult &result) {
            closed.set_value(result.ok
                                 ? producer.close()
                                 : OperationResult::failure(result.error));
        });

    ASSERT_TRUE(accepted.ok) << accepted.error.message;
    ASSERT_EQ(std::future_status::ready,
        completed.wait_for(std::chrono::seconds(15)));
    EXPECT_TRUE(completed.get().ok);
    EXPECT_TRUE(producer.close().ok);
}

/// KafkaIntegrationTest 只在 SDK 和真实 Kafka 测试环境完整时运行。
class KafkaIntegrationTest : public ::testing::Test {
protected:
    void SetUp() override {
        if (!kafka_available())
            GTEST_SKIP() << "librdkafka is not available in this build";

        const std::string host = env_value("KAFKA_ADVERTISED_HOST");
        const std::string port = env_value("KAFKA_EXTERNAL_PORT");
        topic_ = env_value("KAFKA_TEST_TOPIC");
        if (host.empty() || port.empty() || topic_.empty()) {
            GTEST_SKIP() << "Kafka integration requires KAFKA_ADVERTISED_HOST, "
                            "KAFKA_EXTERNAL_PORT and KAFKA_TEST_TOPIC";
        }
        bootstrap_servers_ = host + ":" + port;
    }

    KafkaBackendConfig kafka_backend(bool consumer) const {
        KafkaBackendConfig backend;
        backend.options["bootstrap.servers"] = bootstrap_servers_;
        if (consumer) backend.options["auto.offset.reset"] = "earliest";
        return backend;
    }

    std::string bootstrap_servers_;
    std::string topic_;
};

/// PulsarIntegrationTest 只在 SDK 和真实 Pulsar 测试环境完整时运行。
class PulsarIntegrationTest : public ::testing::Test {
protected:
    void SetUp() override {
        if (!pulsar_available())
            GTEST_SKIP() << "pulsar-client-cpp is not available in this build";

        const std::string host = env_value("PULSAR_HOST");
        const std::string port = env_value("PULSAR_BROKER_PORT");
        tenant_ = env_value("PULSAR_TEST_TENANT");
        namespace_ = env_value("PULSAR_TEST_NAMESPACE");
        topic_ = env_value("PULSAR_TEST_TOPIC");
        if (host.empty() || port.empty() || tenant_.empty() ||
            namespace_.empty() || topic_.empty()) {
            GTEST_SKIP() << "Pulsar integration requires PULSAR_HOST, "
                            "PULSAR_BROKER_PORT, PULSAR_TEST_TENANT, "
                            "PULSAR_TEST_NAMESPACE and PULSAR_TEST_TOPIC";
        }
        service_url_ = "pulsar://" + host + ":" + port;
    }

    PulsarBackendConfig pulsar_backend() const {
        PulsarBackendConfig backend;
        backend.service_url = service_url_;
        return backend;
    }

    std::string service_url_;
    std::string tenant_;
    std::string namespace_;
    std::string topic_;
};

// 离线后端保留实际传入的确认凭据，既能检查归属，也能检查未确认消息的释放。
class TestSubscription final : public IConsumerBackend {
public:
    std::weak_ptr<Receipt> last;
    ReceiptPtr acknowledged;
    ReceiptPtr rejected;
    bool subscribed = true;
    int closes = 0;

    ReceiveResult receive(int timeout) override {
        if (!subscribed || timeout < 0)
            return ReceiveResult::failure(
                MQError(ErrorCode::Backend, "receive", "offline"));
        if (timeout == 0)
            return ReceiveResult::failure(
                MQError(ErrorCode::Timeout, "receive", "empty"));
        BackendMessage item;
        item.message.payload = make_record("data");
        item.receipt = std::make_shared<Receipt>();
        last = item.receipt;
        return ReceiveResult::success(item);
    }
    OperationResult acknowledge(const ReceiptPtr &receipt) override {
        acknowledged = receipt;
        return OperationResult::success();
    }
    OperationResult negative_acknowledge(const ReceiptPtr &receipt) override {
        rejected = receipt;
        return OperationResult::success();
    }
    OperationResult unsubscribe() override {
        subscribed = false;
        return OperationResult::success();
    }
    OperationResult resubscribe() override {
        subscribed = true;
        return OperationResult::success();
    }
    OperationResult close() override {
        ++closes;
        return OperationResult::success();
    }
};

// 离线发送后端可以注入失败和重复通知，验证调用方只收到一个最终结果。
class TestDelivery final : public IProducerBackend {
public:
    bool fail = false;
    int closes = 0;
    SendResult send(const Message &) override {
        return fail ? SendResult::failure("offline")
                    : SendResult::success("sent");
    }
    OperationResult send_async(
        const Message &msg, const DeliveryCallback &callback) override {
        callback(send(msg));
        callback(send(msg));
        return OperationResult::success();
    }
    OperationResult close() override {
        ++closes;
        return OperationResult::success();
    }
};

TEST(MessageQueueBridge, SendsAndSettlesMessages) {
    // 通过公开入口分别观察同步结果和异步交付结果。
    auto delivery = std::make_shared<TestDelivery>();
    Producer producer(delivery);
    Message message;
    message.payload = make_record("data");
    ASSERT_TRUE(producer.send(message).ok);
    auto done = std::make_shared<std::promise<bool>>();
    auto result = done->get_future();
    ASSERT_TRUE(
        producer.async()
            .send_async(message,
                [done](const SendResult &sent) { done->set_value(sent.ok); })
            .ok);
    ASSERT_EQ(
        result.wait_for(std::chrono::seconds(3)), std::future_status::ready);
    EXPECT_TRUE(result.get());
    EXPECT_TRUE(producer.close().ok);
    EXPECT_TRUE(producer.close().ok);
    EXPECT_EQ(1, delivery->closes);
    EXPECT_FALSE(producer.send(message).ok);

    // 确认和否认必须转交各自收到的凭据。
    auto sub = std::make_shared<TestSubscription>();
    Consumer consumer(sub);
    auto first = consumer.receive(100);
    ASSERT_EQ("data", record_to_string(first->payload));
    auto receipt = sub->last.lock();
    consumer.acknowledge(first);
    EXPECT_EQ(receipt, sub->acknowledged);
    EXPECT_THROW(consumer.acknowledge(first), MQException);
    auto next = consumer.receive(100);
    consumer.negative_acknowledge(next);
    EXPECT_EQ(sub->last.lock(), sub->rejected);
    EXPECT_NE(receipt, sub->rejected);
    consumer.unsubscribe();
    EXPECT_FALSE(sub->subscribed);
    consumer.resubscribe();
    EXPECT_TRUE(sub->subscribed);
    EXPECT_TRUE(consumer.close().ok);
    EXPECT_TRUE(consumer.close().ok);
    EXPECT_EQ(1, sub->closes);
}

TEST(MessageQueueBridge, ReportsDeliveryFailureOnce) {
    auto backend = std::make_shared<TestDelivery>();
    backend->fail = true;
    Producer producer(backend);
    Message message;
    ASSERT_FALSE(producer.send(message).ok);
    auto calls = std::make_shared<std::atomic<int>>(0);
    auto done = std::make_shared<std::promise<bool>>();
    auto result = done->get_future();
    ASSERT_TRUE(producer.async()
                    .send_async(message,
                        [calls, done](const SendResult &sent) {
                            ++*calls;
                            done->set_value(sent.ok);
                        })
                    .ok);
    ASSERT_EQ(
        result.wait_for(std::chrono::seconds(3)), std::future_status::ready);
    EXPECT_FALSE(result.get());
    EXPECT_TRUE(producer.close().ok);
    EXPECT_EQ(1, calls->load());
}

TEST(MessageQueueBridge, InvalidatesManualReceipts) {
    auto sub = std::make_shared<TestSubscription>();
    Consumer consumer(sub);
    Consumer other(std::make_shared<TestSubscription>());
    EXPECT_THROW(consumer.receive(0), MQException);
    EXPECT_THROW(consumer.receive(-1), MQException);
    EXPECT_FALSE(sub->acknowledged || sub->rejected);
    auto item = consumer.receive(100);
    EXPECT_THROW(other.acknowledge(item), MQException);
    item.reset();
    EXPECT_TRUE(sub->last.expired());
    auto old = consumer.receive(100);
    consumer.unsubscribe();
    consumer.resubscribe();
    EXPECT_THROW(consumer.acknowledge(old), MQException);
    auto current = consumer.receive(100);
    ASSERT_TRUE(consumer.close().ok);
    EXPECT_THROW(consumer.negative_acknowledge(current), MQException);
    EXPECT_THROW(consumer.resubscribe(), MQException);
    EXPECT_FALSE(sub->acknowledged || sub->rejected);
}

TEST(MessageQueueDomain, BuildsBackendTopicNames) {
    Message message;
    message.topic = "events";
    message.key = make_record("key");
    message.payload = make_record("payload");
    message.headers["trace"] = "1";

    EXPECT_EQ("payload", record_to_string(message.payload));
    EXPECT_EQ("tenant.namespace.events",
        build_kafka_topic("tenant", "namespace", "events"));
    EXPECT_EQ("persistent://tenant/namespace/events",
        build_pulsar_topic("tenant", "namespace", "events"));
}

TEST_F(KafkaIntegrationTest, ProducesConsumesAndAcknowledges) {
    KafkaBackendConfig producer_backend = this->kafka_backend(false);
    KafkaBackendConfig consumer_backend = this->kafka_backend(true);

    ProducerConfig producer_config;
    producer_config.topic.topic = this->topic_;
    ConsumerConfig consumer_config;
    consumer_config.topic.topic = this->topic_;
    consumer_config.subscription = unique_subscription("common-cpp-kafka");

    Consumer consumer(
        create_kafka_consumer_backend(consumer_config, consumer_backend));
    Producer producer(
        create_kafka_producer_backend(producer_config, producer_backend));

    const std::string payload = unique_subscription("kafka-payload");
    Message message;
    message.payload = make_record(payload);
    message.headers["source"] = "common-cpp-test";

    SendResult sent = producer.send(message);
    ASSERT_TRUE(sent.ok) << sent.error.message;

    MessagePtr received = receive_expected(consumer, payload, 15);
    ASSERT_TRUE(static_cast<bool>(received));
    EXPECT_EQ("common-cpp-test", received->headers["source"]);
    consumer.acknowledge(received);

    EXPECT_TRUE(producer.close().ok);
    EXPECT_TRUE(consumer.close().ok);
}

TEST_F(KafkaIntegrationTest, AsyncCallbackMayCloseProducer) {
    KafkaBackendConfig backend = this->kafka_backend(false);
    ProducerConfig config;
    config.topic.topic = this->topic_;
    Producer producer(create_kafka_producer_backend(config, backend));

    expect_async_callback_can_close(
        producer, unique_subscription("kafka-async-close"));
}

TEST_F(PulsarIntegrationTest, ProducesConsumesAndAcknowledges) {
    PulsarBackendConfig producer_backend = this->pulsar_backend();
    PulsarBackendConfig consumer_backend = this->pulsar_backend();

    ProducerConfig producer_config;
    producer_config.topic.tenant = this->tenant_;
    producer_config.topic.namespace_name = this->namespace_;
    producer_config.topic.topic = this->topic_;
    ConsumerConfig consumer_config;
    consumer_config.topic = producer_config.topic;
    consumer_config.subscription = unique_subscription("common-cpp-pulsar");

    Consumer consumer(
        create_pulsar_consumer_backend(consumer_config, consumer_backend));
    Producer producer(
        create_pulsar_producer_backend(producer_config, producer_backend));

    const std::string payload = unique_subscription("pulsar-payload");
    Message message;
    message.payload = make_record(payload);
    message.headers["source"] = "common-cpp-test";

    SendResult sent = producer.send(message);
    ASSERT_TRUE(sent.ok) << sent.error.message;

    MessagePtr received = receive_expected(consumer, payload, 15);
    ASSERT_TRUE(static_cast<bool>(received));
    EXPECT_EQ("common-cpp-test", received->headers["source"]);
    consumer.acknowledge(received);

    EXPECT_TRUE(producer.close().ok);
    EXPECT_TRUE(consumer.close().ok);
}

TEST_F(PulsarIntegrationTest, AsyncCallbackMayCloseProducer) {
    PulsarBackendConfig backend = this->pulsar_backend();
    ProducerConfig config;
    config.topic.tenant = this->tenant_;
    config.topic.namespace_name = this->namespace_;
    config.topic.topic = this->topic_;
    Producer producer(create_pulsar_producer_backend(config, backend));

    expect_async_callback_can_close(
        producer, unique_subscription("pulsar-async-close"));
}

TEST(MessageQueueAvailability, MissingSdkFailsWithUnifiedError) {
    if (!kafka_available()) {
        ProducerConfig config;
        KafkaBackendConfig backend;
        EXPECT_THROW(
            create_kafka_producer_backend(config, backend), MQException);
    }
    if (!pulsar_available()) {
        ProducerConfig config;
        PulsarBackendConfig backend;
        EXPECT_THROW(
            create_pulsar_producer_backend(config, backend), MQException);
    }
}

TEST(MessageQueueAvailability, KafkaSdkRejectsUnknownOptionWithoutBroker) {
    if (!kafka_available())
        GTEST_SKIP() << "librdkafka is not available in this build";
    ProducerConfig config;
    config.topic.topic = "sdk-config-test";
    KafkaBackendConfig backend;
    backend.options["common.invalid.sdk.option"] = "invalid";
    try {
        auto producer = create_kafka_producer_backend(config, backend);
        FAIL() << "librdkafka accepted an unknown configuration option";
    } catch (const MQException &error) {
        EXPECT_EQ(ErrorCode::InvalidConfig, error.error().code);
        EXPECT_EQ("kafka_config", error.error().operation);
        EXPECT_EQ("kafka", error.error().backend);
    }
}

TEST(MessageQueueAvailability, PulsarSdkRejectsInvalidTopicWithoutBroker) {
    if (!pulsar_available())
        GTEST_SKIP() << "pulsar-client-cpp is not available in this build";
    ProducerConfig config;
    // SDK 的租户名校验拒绝空格，公共地址拼接层只要求字段非空。
    config.topic.tenant = "invalid tenant";
    config.topic.namespace_name = "sdk-test";
    config.topic.topic = "sdk-config-test";
    PulsarBackendConfig backend;
    backend.service_url = "pulsar://127.0.0.1:1";
    try {
        auto producer = create_pulsar_producer_backend(config, backend);
        FAIL() << "Pulsar accepted an invalid topic";
    } catch (const MQException &error) {
        EXPECT_EQ(ErrorCode::Backend, error.error().code);
        EXPECT_EQ("create_producer", error.error().operation);
        EXPECT_EQ("pulsar", error.error().backend);
    }
}

}  // namespace
