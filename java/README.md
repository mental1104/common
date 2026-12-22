# Java 工具库

## 核心与扩展

在仓库根目录运行 `mvn -f java/pom.xml package` 生成 `com.mental1104:mental1104-core:0.1.0`，包含 JDK 实现的 Contains、CipherAlgorithm 和 Encryption。需要 JNA 文件操作或 Flink 时使用 `mvn -f java/flink-datastream-demo/pom.xml package`。演示包已经包含核心类，应用只选其中一种产物。

当前 Java 项目位于 [./flink-datastream-demo/](./flink-datastream-demo/)。可调用 API 索引、Flink 运行说明和维护规则见 [./flink-datastream-demo/README.md](./flink-datastream-demo/README.md)。

## 维护规则

新增公共 Java 工具类、公共静态方法、可复用 Flink 作业、示例或 CLI 入口时，必须在同一次变更中更新 `java/flink-datastream-demo/README.md`。
