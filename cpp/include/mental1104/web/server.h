#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace mental1104 {
namespace web {

/// HTTP 请求方法；路由按方法和字面路径匹配，不解释框架专属占位符。
enum class Method { Get, Head, Post, Put, Delete, Patch, Options };

/// 常用 HTTP 状态；其他标准状态可以显式转换，发送时校验 200..599。
enum class Status : std::uint16_t {
    Ok = 200,
    Created = 201,
    NoContent = 204,
    PartialContent = 206,
    BadRequest = 400,
    Unauthorized = 401,
    Forbidden = 403,
    NotFound = 404,
    MethodNotAllowed = 405,
    RangeNotSatisfiable = 416,
    InternalServerError = 500,
    ServiceUnavailable = 503
};

/// 一个 HTTP 头字段；第一版响应要求名称唯一，重复名称转换为 500。
struct Header {
    std::string name;
    std::string value;
};

/// 一次请求的独立快照，可移动到异步任务中，不借用后端请求内存。
/// headers 的名称统一为小写；重复请求头的合并规则由 HTTP 后端决定。
struct Request {
    Method method{Method::Get};
    std::string path;
    std::string query;
    std::vector<Header> headers;
    std::string body;
    std::string peer_address;

    std::optional<std::string> header(const std::string &name) const;
};

/// 下载文件的描述；路径由应用鉴权后提供，适配层不解释业务文件标识。
/// 文件须在传输期间保持可读且内容不变；空 download_name 表示内联展示。
struct FileBody {
    std::filesystem::path path;
    std::string download_name;
};

/// 一个完整响应；字符串按原始字节发送，FileBody 由后端处理文件传输。
/// Content-Length/Transfer-Encoding/Connection/Upgrade 由后端管理，不可手写。
/// 无效状态、非法头或后端转换异常统一返回 500，不泄漏异常文本。
struct Response {
    Status status{Status::Ok};
    std::vector<Header> headers;
    std::variant<std::string, FileBody> body{std::string{}};
};

/// 可跨线程复制的响应提交入口，接管 Response；首次提交返回
/// true，重复、停止后或 SDK 提交异常返回 false。 true
/// 仅表示交给后端，不表示对端收到；最后一个未提交句柄释放时尝试发送 500。
using Respond = std::function<bool(Response)>;

/// HTTP 回调接管请求快照与提交句柄，在 I/O 线程执行；阻塞任务需转交应用执行器。
using HttpHandler = std::function<void(Request, Respond)>;

/// WebSocket 应用消息类型；协议控制帧由后端管理。
enum class MessageType { Text, Binary };

/// 一条完整的 WebSocket 应用消息，拥有其全部内容。
struct Message {
    MessageType type{MessageType::Text};
    std::string data;
};

/// WebSocket 发送的本地接受结果，不代表已写出或已被对端确认。
enum class SendResult { Accepted, Closed, TooLarge, Failed };

/// 一个可跨异步任务共享的连接句柄；实现负责序列化发送与关闭操作。
/// 持有句柄不会使断开的连接复活，也不会延长服务运行时间。
class WebSocketSession {
public:
    virtual ~WebSocketSession();

    virtual SendResult send(const Message &message) noexcept = 0;

    virtual void close() noexcept = 0;
};

/// 一条 WebSocket 路由的回调，运行于连接 I/O 线程；不同连接可能并发执行。
struct WebSocketHandler {
    /// 握手前鉴权：空结果表示接受，否则发送返回的 HTTP 响应并拒绝升级。
    std::function<std::optional<Response>(const Request &)> handshake;
    /// 建连通知；共享会话可保存到业务对象，Request 只在当前回调期间有效。
    std::function<void(const Request &, std::shared_ptr<WebSocketSession>)>
        opened;
    /// 收到完整消息，消息与共享会话均可转交异步任务。
    std::function<void(std::shared_ptr<WebSocketSession>, Message)> message;
    /// 观察到连接断开时通知；服务强制退出不承诺逐连接执行此通知。
    std::function<void(std::shared_ptr<WebSocketSession>)> closed;
};

/// 单个 HTTPS 监听器的证书与私钥文件；缺失或后端无 TLS 支持时启动失败。
struct TlsOptions {
    std::filesystem::path certificate;
    std::filesystem::path private_key;
};

/// 一个监听地址；port=0 请求操作系统分配端口，start 返回实际地址。
struct Listener {
    std::string address{"127.0.0.1"};
    std::uint16_t port{0};
    std::optional<TlsOptions> tls;
};

/// 单监听器的服务启动选项；限制单位为字节，超时单位通过 chrono 表达。
struct ServerOptions {
    Listener listener;
    std::size_t io_threads{1};
    std::size_t max_body_bytes{16 * 1024 * 1024};
    std::size_t max_websocket_message_bytes{1024 * 1024};
    std::chrono::seconds idle_timeout{60};
};

/// 已绑定的监听地址；只描述运行结果，不包含后端对象或证书材料。
struct Endpoint {
    std::string address;
    std::uint16_t port;
};

/// 框架无关的服务端边界；配置在 start 前完成，start 后路由不再可变。
/// 实现拥有运行线程；销毁前会停止并等待，禁止在服务回调内销毁或 wait。
class Server {
public:
    virtual ~Server();
    Server(const Server &) = delete;
    Server &operator=(const Server &) = delete;

    bool add_route(Method method, const std::string &path,
        const HttpHandler &handler) noexcept;

    bool add_websocket(
        const std::string &path, const WebSocketHandler &handler) noexcept;

    bool start(Endpoint &endpoint) noexcept;

    bool request_stop() noexcept;

    bool wait() noexcept;

protected:
    /// 一条已校验的 HTTP 路由，由基类拥有并在启动后冻结。
    struct HttpRoute {
        Method method;
        std::string path;
        HttpHandler handler;
    };
    /// 一条已校验的 WebSocket 路由。
    struct WebSocketRoute {
        std::string path;
        WebSocketHandler handler;
    };
    /// 后端只读配置，生命周期覆盖整个服务运行，禁止保存可变引用。
    struct Configuration {
        ServerOptions options;
        std::vector<HttpRoute> http_routes;
        std::vector<WebSocketRoute> websocket_routes;
    };
    explicit Server(const ServerOptions &options);

    virtual void do_configure(const Configuration &configuration) = 0;
    virtual Endpoint do_listen() = 0;
    virtual void do_run_event_loop() = 0;
    virtual void do_cleanup() noexcept = 0;
    virtual void do_request_stop() noexcept = 0;
    virtual bool do_is_io_thread() const noexcept = 0;
    void shutdown() noexcept;

private:
    /// 公共配置、状态机、同步原语和线程的已编译实现。
    class Impl;
    std::unique_ptr<Impl> impl_;
    static bool is_valid_route_path(const std::string &path) noexcept;
    [[nodiscard]] bool is_configuring() const noexcept;
    void complete_startup(Endpoint endpoint);
    [[nodiscard]] bool prepare_stop();
    void require_wait_allowed() const;
    void run();
};

namespace detail {
std::vector<Header> response_headers(const std::vector<Header> &headers);

bool is_valid_response_status(Status status) noexcept;

bool is_valid_download_name(const std::string &name) noexcept;

/// 一个可满足的连续字节范围，与底层文件传输 API 无关。
struct ByteRange {
    std::size_t offset;
    std::size_t length;
};

std::optional<ByteRange> parse_range(const std::string &text, std::size_t size);

std::optional<std::string> single_range_request(
    const Request &request, Status status);

std::optional<std::size_t> response_file_size(const FileBody &file);
}  // namespace detail

}  // namespace web
}  // namespace mental1104
