#include "mental1104/extensions/web/drogon_server.h"

#include <drogon/HttpAppFramework.h>
#include <drogon/HttpFilter.h>
#include <drogon/WebSocketController.h>
#include <trantor/net/TcpClient.h>

#include <algorithm>
#include <atomic>
#include <future>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

#include "mental1104/foundation/std/environment/platform_support.h"

#if M1104_OS_LINUX
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace mental1104 {
namespace web {
namespace detail {
namespace {
/// 进程单例后端只允许运行一次，避免已注册路由及事件循环状态被误用。
std::atomic<bool> runtime_claimed{false};

#if M1104_OS_LINUX
/// 为 Drogon 的多个 SO_REUSEPORT 监听器预留同一个临时端口。
/// 只绑定、不 listen；在 SDK 全部绑定完成前持有端口，不接收业务连接。
class ListenerReservation {
public:
    explicit ListenerReservation(int family)
        : fd_(::socket(family, SOCK_STREAM | SOCK_CLOEXEC, 0)) {
        if (this->fd_ < 0)
            throw std::runtime_error("cannot reserve listener socket");
    }

    ~ListenerReservation() { ::close(this->fd_); }
    ListenerReservation(const ListenerReservation &) = delete;
    ListenerReservation &operator=(const ListenerReservation &) = delete;

    std::uint16_t bind(const trantor::InetAddress &address) {
        const int enabled = 1;
        if (::setsockopt(this->fd_, SOL_SOCKET, SO_REUSEPORT, &enabled,
                sizeof(enabled)) != 0)
            throw std::runtime_error("cannot enable listener port sharing");
        const socklen_t length =
            address.isIpV6() ? sizeof(sockaddr_in6) : sizeof(sockaddr_in);
        if (::bind(this->fd_, address.getSockAddr(), length) != 0)
            throw std::runtime_error("cannot reserve listener port");
        sockaddr_in6 bound{};
        socklen_t bound_length = sizeof(bound);
        if (::getsockname(this->fd_, reinterpret_cast<sockaddr *>(&bound),
                &bound_length) != 0)
            throw std::runtime_error("cannot query reserved listener port");
        trantor::InetAddress actual;
        actual.setSockAddrInet6(bound);
        return actual.toPort();
    }

private:
    int fd_;
};
#endif

/// 全部异步提交与会话共享的停止标志，不保存 Server 或 SDK 所有权。
struct Runtime {
    std::atomic<bool> stopping{false};
    std::atomic<bool> sdk_running{false};
    std::atomic<bool> quit_submitted{false};
};

/// 管理 SDK 强制创建的上传缓存目录，不在应用工作目录留下 uploads 树。
class UploadWorkspace {
public:
    UploadWorkspace() {
        const auto prefix =
            "mental1104-web-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count());
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            auto candidate = std::filesystem::temp_directory_path() /
                             (prefix + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate)) {
                this->path_ = std::move(candidate);
                return;
            }
        }
        throw std::runtime_error("cannot create web upload workspace");
    }

    ~UploadWorkspace() noexcept {
        try {
            std::error_code ignored;
            std::filesystem::remove_all(this->path_, ignored);
        } catch (...) {
            // error_code 重载仍可能因资源分配失败抛异常，析构不能向外传播。
        }
    }

    UploadWorkspace(const UploadWorkspace &) = delete;
    UploadWorkspace &operator=(const UploadWorkspace &) = delete;

    const std::filesystem::path &path() const { return this->path_; }

private:
    std::filesystem::path path_;
};

drogon::HttpMethod native_method(Method method) {
    switch (method) {
        case Method::Get:
            return drogon::Get;
        case Method::Head:
            return drogon::Head;
        case Method::Post:
            return drogon::Post;
        case Method::Put:
            return drogon::Put;
        case Method::Delete:
            return drogon::Delete;
        case Method::Patch:
            return drogon::Patch;
        case Method::Options:
            return drogon::Options;
    }
    throw std::invalid_argument("invalid HTTP method");
}

Request snapshot(const drogon::HttpRequestPtr &request) {
    Request result;
    switch (request->method()) {
        case drogon::Get:
            result.method = Method::Get;
            break;
        case drogon::Head:
            result.method = Method::Head;
            break;
        case drogon::Post:
            result.method = Method::Post;
            break;
        case drogon::Put:
            result.method = Method::Put;
            break;
        case drogon::Delete:
            result.method = Method::Delete;
            break;
        case drogon::Patch:
            result.method = Method::Patch;
            break;
        case drogon::Options:
            result.method = Method::Options;
            break;
        default:
            throw std::invalid_argument("unsupported HTTP method");
    }
    result.path = request->path();
    result.query = request->query();
    result.body = std::string(request->body());
    result.peer_address = request->peerAddr().toIp();
    for (const auto &field : request->headers()) {
        result.headers.push_back({field.first, field.second});
    }
    return result;
}

drogon::HttpResponsePtr error_response(Status status) {
    auto result = drogon::HttpResponse::newHttpResponse();
    result->setStatusCode(static_cast<drogon::HttpStatusCode>(status));
    return result;
}

void send_error(
    const std::function<void(const drogon::HttpResponsePtr &)> &callback,
    Status status) noexcept {
    try {
        callback(error_response(status));
    } catch (...) {
    }
}

void close_connection(
    const drogon::WebSocketConnectionPtr &connection) noexcept {
    try {
        connection->forceClose();
    } catch (...) {
    }
}

std::string literal_pattern(const std::string &path) {
    std::string result = "^";
    for (const char value : path) {
        if (std::string("\\.^$|()[]{}*+?").find(value) != std::string::npos) {
            result += '\\';
        }
        result += value;
    }
    return result + "$";
}

drogon::HttpResponsePtr ranged_file_response(
    const FileBody &file, std::size_t size, const std::string &range) {
    const auto selected = parse_range(range, size);
    if (!selected) {
        auto result = error_response(Status::RangeNotSatisfiable);
        result->addHeader("content-range", "bytes */" + std::to_string(size));
        return result;
    }
    return drogon::HttpResponse::newFileResponse(file.path.string(),
        selected->offset, selected->length, true, file.download_name);
}

drogon::HttpResponsePtr full_file_response(
    const FileBody &file, Status status) {
    auto result = drogon::HttpResponse::newFileResponse(
        file.path.string(), file.download_name);
    if (result->statusCode() == drogon::k200OK) {
        result->setStatusCode(static_cast<drogon::HttpStatusCode>(status));
    }
    return result;
}

drogon::HttpResponsePtr file_response(
    const FileBody &file, Status status, const Request &request) {
    const auto size = response_file_size(file);
    if (!size) return {};
    const auto range = single_range_request(request, status);
    auto result = range ? ranged_file_response(file, *size, *range)
                        : full_file_response(file, status);
    result->addHeader("accept-ranges", "bytes");
    return result;
}

drogon::HttpResponsePtr response_body(
    Response &response, const Request &request) {
    if (const auto *file = std::get_if<FileBody>(&response.body)) {
        return file_response(*file, response.status, request);
    }
    auto result = drogon::HttpResponse::newHttpResponse();
    result->setStatusCode(static_cast<drogon::HttpStatusCode>(response.status));
    result->setBody(std::move(std::get<std::string>(response.body)));
    return result;
}

void apply_response_headers(
    drogon::HttpResponse &result, const std::vector<Header> &headers) {
    for (const auto &field : headers) {
        if (field.name == "content-type") {
            result.setContentTypeString(field.value);
            continue;
        }
        result.addHeader(field.name, field.value);
    }
}

drogon::HttpResponsePtr native_response(
    Response response, const Request &request) {
    if (!is_valid_response_status(response.status)) {
        throw std::invalid_argument("response status must be in 200..599");
    }
    const auto headers = response_headers(response.headers);
    auto result = response_body(response, request);
    // 保留文件预检查失败时直接回复 404 的契约；SDK
    // 打开文件后的错误仍附加业务头。
    if (!result) return error_response(Status::NotFound);
    apply_response_headers(*result, headers);
    return result;
}

/// 共享的一次性响应状态；未完成的最后一个引用释放时兜底返回 500。
struct ReplyState {
    std::atomic<bool> submitted{false};
    std::shared_ptr<Runtime> runtime;
    Request metadata;
    std::function<void(const drogon::HttpResponsePtr &)> callback;

    ReplyState(std::shared_ptr<Runtime> owner, Request request,
        std::function<void(const drogon::HttpResponsePtr &)> send)
        : runtime(std::move(owner)),
          metadata(std::move(request)),
          callback(std::move(send)) {}

    ~ReplyState() {
        if (!this->submitted.exchange(true) &&
            !this->runtime->stopping.load()) {
            try {
                this->callback(error_response(Status::InternalServerError));
            } catch (...) {
            }
        }
    }

    bool submit(Response response) noexcept try {
        if (this->submitted.exchange(true) || this->runtime->stopping.load())
            return false;
        drogon::HttpResponsePtr result;
        try {
            result = native_response(std::move(response), this->metadata);
        } catch (...) {
            result = error_response(Status::InternalServerError);
        }
        this->callback(result);
        return true;
    } catch (...) {
        // 包含 SDK 提交和兜底响应构造失败，异步业务线程不需要捕获异常。
        return false;
    }
};

void dispatch(const HttpHandler &handler,
    const std::shared_ptr<Runtime> &runtime,
    const drogon::HttpRequestPtr &request,
    std::function<void(const drogon::HttpResponsePtr &)> callback) {
    try {
        auto value = snapshot(request);
        Request metadata;
        metadata.method = value.method;
        metadata.headers = value.headers;
        auto state = std::make_shared<ReplyState>(
            runtime, std::move(metadata), callback);
        // HTTP 回调可复制此句柄交给任意执行器，原子门保证响应只发送一次。
        Respond respond = [state](Response response) {
            return state->submit(std::move(response));
        };
        try {
            handler(std::move(value), respond);
        } catch (...) {
            Response failure;
            failure.status = Status::InternalServerError;
            respond(std::move(failure));
        }
    } catch (...) {
        // 快照和提交状态创建同样属于适配器边界；尽力回复，失败也不穿透 SDK。
        send_error(callback, Status::InternalServerError);
    }
}

/// SDK 连接的弱引用适配器，互斥保护关闭顺序，不构成连接与上下文的循环所有权。
class DrogonSession final : public WebSocketSession {
public:
    DrogonSession(const drogon::WebSocketConnectionPtr &connection,
        std::shared_ptr<Runtime> runtime, std::size_t limit)
        : connection_(connection),
          runtime_(std::move(runtime)),
          limit_(limit) {}

    SendResult send(const Message &message) noexcept override try {
        std::lock_guard<std::mutex> lock(this->mutex_);
        const auto connection = this->connection_.lock();
        if (this->closing_ || this->runtime_->stopping.load() || !connection ||
            !connection->connected()) {
            return SendResult::Closed;
        }
        if (message.data.size() > this->limit_) return SendResult::TooLarge;
        connection->send(
            message.data, message.type == MessageType::Text
                              ? drogon::WebSocketMessageType::Text
                              : drogon::WebSocketMessageType::Binary);
        return SendResult::Accepted;
    } catch (...) {
        return SendResult::Failed;
    }

    void close() noexcept override try {
        std::lock_guard<std::mutex> lock(this->mutex_);
        if (this->closing_) return;
        this->closing_ = true;
        // 停止后 SDK 事件循环可能已经释放，保留的公共句柄不得再调度网络操作。
        if (this->runtime_->stopping.load()) return;
        if (const auto connection = this->connection_.lock())
            connection->shutdown();
    } catch (...) {
        // 关闭为尽力操作，SDK 异常不能进入持有会话的业务线程。
    }

private:
    std::weak_ptr<drogon::WebSocketConnection> connection_;
    std::shared_ptr<Runtime> runtime_;
    std::size_t limit_;
    std::mutex mutex_;
    bool closing_{false};
};

/// 字面路径到不可变 WebSocket 回调的映射，启动后不再修改。
using SocketRoutes = std::map<std::string, WebSocketHandler>;

/// SDK 连接私有上下文，只保留公共会话及本路由回调。
struct SocketContext {
    std::shared_ptr<WebSocketSession> session;
    WebSocketHandler handler;
};

}  // namespace

/// 握手过滤器在升级前执行应用鉴权；运行时注册，不自动创建全局实例。
class HandshakeFilter final
    : public drogon::HttpFilter<HandshakeFilter, false> {
public:
    explicit HandshakeFilter(std::shared_ptr<const SocketRoutes> routes)
        : routes_(std::move(routes)) {}

    void doFilter(const drogon::HttpRequestPtr &request,
        drogon::FilterCallback &&reject,
        drogon::FilterChainCallback &&accept) noexcept override {
        try {
            const auto found = this->routes_->find(request->path());
            if (found == this->routes_->end()) {
                send_error(reject, Status::NotFound);
                return;
            }
            if (found->second.handshake) {
                const auto value = snapshot(request);
                auto denial = found->second.handshake(value);
                if (denial) {
                    reject(native_response(std::move(*denial), value));
                    return;
                }
            }
            accept();
        } catch (...) {
            send_error(reject, Status::InternalServerError);
            return;
        }
    }

private:
    std::shared_ptr<const SocketRoutes> routes_;
};

/// 单个私有 SDK 控制器分派所有字面 WebSocket 路由，不向应用暴露反射机制。
class SocketController final
    : public drogon::WebSocketController<SocketController, false> {
public:
    SocketController(std::shared_ptr<const SocketRoutes> routes,
        std::shared_ptr<Runtime> runtime, std::size_t limit)
        : routes_(std::move(routes)),
          runtime_(std::move(runtime)),
          limit_(limit) {}

    static void initPathRouting() {}

    void handleNewConnection(const drogon::HttpRequestPtr &request,
        const drogon::WebSocketConnectionPtr &connection) noexcept override {
        try {
            const auto found = this->routes_->find(request->path());
            if (found == this->routes_->end()) {
                close_connection(connection);
                return;
            }
            auto context = std::make_shared<SocketContext>();
            context->session = std::make_shared<DrogonSession>(
                connection, this->runtime_, this->limit_);
            context->handler = found->second;
            connection->setContext(context);
            if (context->handler.opened)
                context->handler.opened(snapshot(request), context->session);
        } catch (...) {
            close_connection(connection);
        }
    }

    void handleNewMessage(const drogon::WebSocketConnectionPtr &connection,
        std::string &&data,
        const drogon::WebSocketMessageType &type) noexcept override {
        if (type != drogon::WebSocketMessageType::Text &&
            type != drogon::WebSocketMessageType::Binary)
            return;
        try {
            const auto context = connection->getContext<SocketContext>();
            if (context && !this->runtime_->stopping.load()) {
                context->handler.message(context->session,
                    Message{type == drogon::WebSocketMessageType::Text
                                ? MessageType::Text
                                : MessageType::Binary,
                        std::move(data)});
            }
        } catch (...) {
            close_connection(connection);
        }
    }

    void handleConnectionClosed(
        const drogon::WebSocketConnectionPtr &connection) noexcept override {
        try {
            const auto context = connection->getContext<SocketContext>();
            if (context && context->handler.closed)
                context->handler.closed(context->session);
            connection->clearContext();
        } catch (...) {
            connection->clearContext();
        }
    }

private:
    std::shared_ptr<const SocketRoutes> routes_;
    std::shared_ptr<Runtime> runtime_;
    std::size_t limit_;
};

/// Drogon 仅实现 SDK 运行钩子，配置与生命周期约束由 Server 固定。
class DrogonServer final : public Server {
public:
    explicit DrogonServer(const ServerOptions &options) : Server(options) {}

    ~DrogonServer() override { this->shutdown(); }

protected:
    void do_configure(const Configuration &configuration) override {
        this->claim_runtime();
        this->configure_options(configuration.options);
        this->configure_listener(configuration.options.listener);
        this->register_http_routes(configuration.http_routes);
        this->register_websocket_routes(configuration.websocket_routes,
            configuration.options.max_websocket_message_bytes);
    }

    Endpoint do_listen() override {
        auto startup = std::make_shared<Startup>();
        auto ready = startup->ready.get_future();
        const auto runtime = this->runtime_;
        drogon::app().registerBeginningAdvice([runtime, startup] {
            runtime->sdk_running.store(true);
            try {
                // Linux 每个 I/O 线程均有监听记录；它们必须绑定同一公共地址。
                const auto listeners = drogon::app().getListeners();
                if (listeners.empty())
                    throw std::runtime_error("backend has no listener");
                const auto &address = listeners.front();
                if (!std::all_of(listeners.begin(), listeners.end(),
                        [&address](const trantor::InetAddress &entry) {
                            return entry.toIpPort() == address.toIpPort();
                        }))
                    throw std::runtime_error("backend listeners disagree");
                startup->ready.set_value(
                    Endpoint{address.toIp(), address.toPort()});
                startup->announced = true;
            } catch (...) {
                // SDK 的就绪回调可能由事件线程执行，不能依赖 run_sdk 的外层
                // catch。
                startup->announced = true;
                try {
                    startup->ready.set_exception(std::current_exception());
                } catch (...) {
                }
            }
        });
        this->sdk_thread_ =
            std::thread([this, startup] { this->run_sdk(startup); });
        const auto endpoint = ready.get();
        this->wait_for_listener(endpoint);
#if M1104_OS_LINUX
        this->listener_reservation_.reset();
#endif
        return endpoint;
    }

    void do_run_event_loop() override {
        this->sdk_thread_.join();
        if (this->sdk_failure_) std::rethrow_exception(this->sdk_failure_);
    }

    void do_cleanup() noexcept override {
        this->runtime_->stopping.store(true);
        if (this->sdk_thread_.joinable()) {
            this->stop_sdk();
            this->sdk_thread_.join();
        }
        this->uploads_.reset();
#if M1104_OS_LINUX
        this->listener_reservation_.reset();
#endif
    }

    void do_request_stop() noexcept override {
        this->runtime_->stopping.store(true);
        this->stop_sdk();
    }

    bool do_is_io_thread() const noexcept override try {
        return drogon::app().getLoop()->isInLoopThread() ||
               drogon::app().getCurrentThreadIndex() !=
                   std::numeric_limits<std::size_t>::max();
    } catch (...) {
        // 无法确定调用上下文时拒绝等待，避免把 SDK 查询异常变为进程终止。
        return true;
    }

private:
    static void wait_for_listener(const Endpoint &endpoint) {
        auto address = endpoint.address;
        if (address == "0.0.0.0") address = "127.0.0.1";
        if (address == "::") address = "::1";
        const auto connected = std::make_shared<std::promise<void>>();
        auto ready = connected->get_future();
        auto probe =
            std::make_shared<trantor::TcpClient>(drogon::app().getLoop(),
                trantor::InetAddress(address, endpoint.port,
                    address.find(':') != std::string::npos),
                "web-listener-readiness");
        // 管理线程等待真实连接结果；探测成功后关闭连接，不触发业务 handler。
        const std::weak_ptr<trantor::TcpClient> weak_probe = probe;
        probe->setConnectionCallback(
            [connected, weak_probe](
                const trantor::TcpConnectionPtr &connection) {
                if (!connection->connected()) return;
                if (const auto client = weak_probe.lock()) client->stop();
                connection->forceClose();
                connected->set_value();
            });
        // Trantor enableRetry 只控制断线重连，不重试首次连接失败。
        // 使用事件循环定时器重试未 listen 的端口；弱引用确保超时销毁后失效。
        probe->setConnectionErrorCallback([weak_probe] {
            drogon::app().getLoop()->runAfter(0.01, [weak_probe] {
                if (const auto client = weak_probe.lock()) client->connect();
            });
        });
        probe->connect();
        const auto status = ready.wait_for(std::chrono::seconds(5));
        probe->stop();
        if (status != std::future_status::ready)
            throw std::runtime_error("listener readiness timed out");
        ready.get();
    }

    static void claim_runtime() {
        if (runtime_claimed.exchange(true))
            throw std::logic_error(
                "Drogon runtime can only start once per process");
    }

    void configure_options(const ServerOptions &options) {
        // 公共配置保留 chrono 单位；SDK 边界显式转换，兼容仅接收 size_t
        // 的头文件。 基类已拒绝负数，这里避免较窄 size_t 平台发生截断。
        if (static_cast<std::uintmax_t>(options.idle_timeout.count()) >
            std::numeric_limits<std::size_t>::max()) {
            throw std::invalid_argument("idle timeout exceeds backend range");
        }
        this->uploads_ = std::make_unique<UploadWorkspace>();
        auto &app = drogon::app();
        app.disableSigtermHandling()
            .setUploadPath(this->uploads_->path().string())
            .setThreadNum(options.io_threads)
            .setClientMaxBodySize(options.max_body_bytes)
            .setClientMaxMemoryBodySize(options.max_body_bytes)
            .setClientMaxWebSocketMessageSize(
                options.max_websocket_message_bytes)
            .setIdleConnectionTimeout(
                static_cast<std::size_t>(options.idle_timeout.count()))
            .setFileTypes({});
    }

    void configure_listener(const Listener &listener) {
        auto &app = drogon::app();
        if (listener.tls && !app.supportSSL())
            throw std::runtime_error("Drogon has no TLS support");
        auto port = listener.port;
#if M1104_OS_LINUX
        // Drogon 1.8 在 Linux 为每个 I/O 线程分别 bind；直接传零会得到
        // 不同端口。持续保留绑定，再让所有 SDK 监听器共享同一实际端口。
        if (port == 0) {
            const trantor::InetAddress address(listener.address, 0,
                listener.address.find(':') != std::string::npos);
            this->listener_reservation_ =
                std::make_unique<ListenerReservation>(address.family());
            port = this->listener_reservation_->bind(address);
            app.enableReusePort(true);
        }
#endif
        app.addListener(listener.address, port, listener.tls.has_value(),
            listener.tls ? listener.tls->certificate.string() : "",
            listener.tls ? listener.tls->private_key.string() : "");
    }

    void register_http_routes(const std::vector<HttpRoute> &routes) {
        auto &app = drogon::app();
        for (const auto &route : routes) {
            const auto handler = route.handler;
            const auto runtime = this->runtime_;
            const auto path = route.path;
            const auto method = native_method(route.method);
            // 显式再比较路径，保证框架的大小写匹配策略不会改变公共契约。
            app.registerHandlerViaRegex(literal_pattern(path),
                [handler, runtime, path, method](
                    const drogon::HttpRequestPtr &request,
                    std::function<void(const drogon::HttpResponsePtr &)>
                        &&callback) {
                    if (request->path() != path) {
                        send_error(callback, Status::NotFound);
                        return;
                    }
                    // SDK 已将 HEAD 归一为 GET，并负责在传输时省略响应体。
                    // 其余方法仍须与注册方法一致。
                    if (request->method() != method) {
                        send_error(callback, Status::MethodNotAllowed);
                        return;
                    }
                    dispatch(handler, runtime, request, std::move(callback));
                },
                {native_method(route.method)});
        }
    }

    void register_websocket_routes(
        const std::vector<WebSocketRoute> &routes, std::size_t message_limit) {
        if (routes.empty()) return;
        auto sockets = std::make_shared<SocketRoutes>();
        for (const auto &route : routes)
            sockets->emplace(route.path, route.handler);
        auto &app = drogon::app();
        app.registerFilter(std::make_shared<HandshakeFilter>(sockets));
        app.registerController(std::make_shared<SocketController>(
            sockets, this->runtime_, message_limit));
        for (const auto &route : routes) {
            app.registerWebSocketController(route.path,
                SocketController::classTypeName(),
                {HandshakeFilter::classTypeName()});
        }
    }

    /// 内部 SDK 启动握手；announced 只由 SDK 线程访问，不进入公共 Server 契约。
    struct Startup {
        std::promise<Endpoint> ready;
        bool announced{false};
    };

    void run_sdk(const std::shared_ptr<Startup> &startup) noexcept {
        try {
            drogon::app().run();
            if (!startup->announced)
                throw std::runtime_error("Drogon exited before listening");
        } catch (...) {
            this->sdk_failure_ = std::current_exception();
            if (!startup->announced)
                startup->ready.set_exception(this->sdk_failure_);
        }
        this->runtime_->sdk_running.store(false);
        this->runtime_->stopping.store(true);
    }

    void stop_sdk() noexcept try {
        if (this->runtime_->sdk_running.load() &&
            !this->runtime_->quit_submitted.exchange(true))
            drogon::app().quit();
    } catch (...) {
        // 不将 SDK 停止失败传播到请求停止的业务线程。
    }

    std::shared_ptr<Runtime> runtime_{std::make_shared<Runtime>()};
    std::unique_ptr<UploadWorkspace> uploads_;
#if M1104_OS_LINUX
    std::unique_ptr<ListenerReservation> listener_reservation_;
#endif
    std::thread sdk_thread_;
    std::exception_ptr sdk_failure_;
};

}  // namespace detail

bool make_drogon_server(const ServerOptions &options,
    std::unique_ptr<Server> &server) noexcept try {
    // 禁止隐式替换运行中的实例；失败保持调用方原有所有权不变。
    if (server) return false;
    server = std::make_unique<detail::DrogonServer>(options);
    return true;
} catch (...) {
    return false;
}

}  // namespace web
}  // namespace mental1104
