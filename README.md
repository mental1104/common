# common

## 仓库说明

`common` 是一个多语言工具库和可复用代码片段仓库。它在同一工作区中维护 Python、C++、Go、Rust、.NET 和 Java 的小型可复用能力，并通过 `./dev` 命令封装常见的构建、测试、覆盖率、格式化和安装流程。

此 README 是面向调用方用法文档的导航入口，不展开每个函数或类。C++ 用法以测试文件首例为入口，其他语言的详细用法由各语言 README 维护。

各语言默认提供标准库核心，平台能力与第三方封装按需启用。各语言 README 列出对应安装方式，开发测试命令会额外准备测试和扩展依赖。

C++ 默认构建 `mental1104::core`，安装后用 `find_package(mental1104Core CONFIG REQUIRED)` 加载。完整共享库及开发测试使用 `-DM1104_BUILD_EXTENSIONS=ON` 或 `./dev build-cpp`。仓库根目录用 `cmake -S . -B build` 配置，接着运行 `cmake --build build` 和 `ctest --test-dir build`。

C++ 的 [mDNS 接口](./cpp/test/unit/platform/network/mdns_consumer.cc) 尚未接入 Avahi 或 Bonjour。即使服务信息完整，`Publish` 也会返回 `false`，`FindByKey` 返回空结果，`Stop` 可重复调用。

C++ [消息队列用例](./cpp/test/unit/extensions/mq/test_mq.cpp) 展示同步发送、异步回调和消费确认。扩展构建通过 `M1104_ENABLE_KAFKA` 和 `M1104_ENABLE_PULSAR` 分别查找 librdkafka 与 pulsar-client-cpp。真实测试需先准备 Kafka 主题和 Pulsar 命名空间。回调在独立线程中执行，捕获的对象须保持有效，跨线程访问需要同步。

CMake 构建目标和安装包兼容原头文件路径。直接使用源码目录 `-Icpp/include` 的调用方需改用分层路径，参见 [核心消费测试](./cpp/test/unit/linkage/core_consumer.cc)。使用原 C++ 共享库的调用方需要用匹配的头文件重新编译。普通线程池不再继承 async_simple 的执行器，第三方调度通过组合接入。使用 Boost 和 async_simple 协程池时分别包含 `mental1104/extensions/concurrency/mn/boost_mn_coroutine_pool.h` 和 `mental1104/extensions/concurrency/mn/async_simple_mn_coroutine_pool.h`。

NAS 工作区统一使用独立部署的 `code-server` 作为开发环境，在其终端进入仓库根目录运行 `./dev`；开发服务的镜像与部署配置由仓库外维护。

## 语言索引

| 语言 | 路径 | 内容 |
|---|---|---|
| Python | [./python/](./python/) | 包工具，涵盖序列化、文件、应用辅助、异步 / 并发、DB/Redis/Mongo 作用域、MQ connector、ASGI/FastAPI 上下文、i18n、绘图、环境检查和可复用脚本。 |
| C++ | [./cpp/](./cpp/) | `cpp/include/mental1104` 下的公共头文件，涵盖容器、缓存、日志、JSON 视图、RAII 包装器、并发辅助工具、随机键、语义基类型、stacktrace C API、Redis 锁和网络 / 事件工具。 |
| Go | [./golang/](./golang/) | `github.com/mental1104/common/golang`，包含可复用包含判断辅助函数，以及可运行示例和实验命令。 |
| Rust | [./rust/](./rust/) | `mental1104` crate，包含集合包含判断辅助函数、已排序切片包装器、prelude 导出和通用错误 / 结果别名。 |
| .NET | [./dotnet/](./dotnet/) | `Mental1104` 库工具，目前聚焦可执行文件校验。 |
| Java | [./java/](./java/) | 基于 Maven 的 Flink 演示，以及可复用 Java 包含判断辅助工具。 |

## 开发镜像

Dockerfile、预装插件和系统配置、开发依赖 Compose 已迁往 [mental1104/visitor](https://github.com/mental1104/visitor/tree/main/images/development)。common 保留公共代码与语言构建、测试和安装命令。

common 可作为 visitor 的 `common/` 子模块，或独立检出。原 `./dev build-docker`、`push-docker`、`setup-docker`、`clean-docker` 和 `run-docker` 会自动识别父级或平级 visitor；其他路径可设置 `VISITOR_ROOT=/absolute/path/to/visitor`。Flink 的 Docker 命令也使用 visitor 中的集群配置。未检出 visitor 时，普通语言命令仍可独立使用。

## 文档规则

新增公共函数、类、结构体、枚举、interface、trait、可复用方法、脚本、CLI 入口或包级工具时，C++ 同步维护相邻注释和测试首例，其他语言更新对应语言 README。具体归属见 [AGENTS.md](./AGENTS.md)。

每个新条目必须包含：

1. 类别
2. 名称
3. 简短用途
4. 导入 / include / 包路径
5. 最小用法示例
6. 备注或限制

Python 条目还必须包含 REPL 用法。如果某个符号在代码中是公开的，但预期稳定性不明确，请将其记录为候选项，并在备注中加入 `待复核`。

旧版小写 [readme.md](./readme.md) 保留历史 dev 命令和覆盖率细节。请将此 `README.md` 作为能力索引入口。
