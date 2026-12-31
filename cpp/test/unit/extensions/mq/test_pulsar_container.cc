#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <string>

#include "mental1104/extensions/container/cli_runtime.h"
#include "mental1104/extensions/mq/pulsar.h"

namespace {
using namespace mental1104::container;
using namespace mental1104::mq;
using namespace std::chrono_literals;

TEST(PulsarContainer, ProducesConsumesAcknowledgesAndRemovesBroker) {
    ASSERT_TRUE(pulsar_available()) << "Build with pulsar-client-cpp";
    const char* backend = std::getenv("M1104_CONTAINER_RUNTIME");
    auto runtime = make_cli_runtime(backend ? backend : "docker");

    // Broker lookup 会返回通告端口，宿主和容器使用相同的回环端口。
    ContainerSpec broker;
    const char* image = std::getenv("M1104_PULSAR_IMAGE");
    broker.image = image ? image : "apachepulsar/pulsar:3.2.0";
    broker.command = {"bin/pulsar", "standalone", "-nss",
        "--advertised-address", "127.0.0.1"};
    broker.port = 6650;
    broker.memory_mib = 4096;
    broker.ready_command = {"bin/pulsar-admin", "brokers", "healthcheck"};

    // 拉取镜像、创建并启动独立容器，等待 broker 真正可用。
    ContainerEnvironment env(*runtime);
    const auto endpoint = env.start(broker, 180s);
    PulsarBackendConfig backend_config;
    backend_config.service_url =
        "pulsar://" + endpoint.host + ":" + std::to_string(endpoint.port);

    // 先建立订阅，再发送一条带来源标记的消息。
    ProducerConfig writer;
    writer.topic.tenant = "public";
    writer.topic.namespace_name = "default";
    writer.topic.topic = "common-roundtrip";
    ConsumerConfig reader;
    reader.topic = writer.topic;
    reader.subscription = "common-subscription";
    Consumer consumer(create_pulsar_consumer_backend(reader, backend_config));
    Producer producer(create_pulsar_producer_backend(writer, backend_config));
    Message message;
    message.payload = make_record("hello pulsar");
    message.headers["source"] = "common-cpp-test";
    const auto sent = producer.send(message);
    ASSERT_TRUE(sent.ok) << sent.error.message;

    // 校验收到的消息并确认消费，先关闭客户端，再释放容器。
    auto received = consumer.receive(15000);
    ASSERT_TRUE(received);
    EXPECT_EQ("hello pulsar", record_to_string(received->payload));
    EXPECT_EQ("common-cpp-test", received->headers.at("source"));
    consumer.acknowledge(received);
    EXPECT_TRUE(producer.close().ok);
    EXPECT_TRUE(consumer.close().ok);
    env.close();
}
}  // namespace
