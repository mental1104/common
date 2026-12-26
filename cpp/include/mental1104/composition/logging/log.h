#ifndef MENTAL1104_LOG_H
#define MENTAL1104_LOG_H

/// @file
/// 分级日志入口和消息格式化；容器布局由日志内部模板实现，运行时状态由库持有。
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>

#include "mental1104/composition/logging/detail/container_printer.h"
#include "mental1104/foundation/std/compat/format_support.h"
#include "mental1104/foundation/std/string_view_support.h"

// 使用字符串路径探测，避免 formatter 在尖括号内插入空格后误判依赖缺失。
#if M1104_HAS_INCLUDE("spdlog/spdlog.h")
#ifndef SPDLOG_HEADER_ONLY
#define SPDLOG_HEADER_ONLY
#endif
#include <spdlog/spdlog.h>
#define M1104_HAS_SPDLOG 1
#else
#define M1104_HAS_SPDLOG 0
#endif

#ifndef M1104_LOG_DEFAULT_LEVEL
#define M1104_LOG_DEFAULT_LEVEL "info"
#endif

namespace mental1104 {

/// 日志过滤阈值；枚举值越低，允许输出的消息越详细。
enum class LogLevel { Debug = 0, Info = 1, Warning = 2, Error = 3 };

namespace detail {

const char *level_name(LogLevel lvl);

LogLevel level_from_string(string_view text);

LogLevel default_level();

LogLevel env_level();

std::atomic<LogLevel> &global_level();

void write_log_message(LogLevel level, const std::string &message);

inline int level_rank(LogLevel lvl) { return static_cast<int>(lvl); }

template <typename T>
typename std::enable_if<
    log_detail::is_supported<typename std::decay<T>::type>::value>::type
append_one(std::ostringstream &out, T &&val) {
    out << log_detail::format_value(std::forward<T>(val));
}

template <typename T>
typename std::enable_if<
    !log_detail::is_supported<typename std::decay<T>::type>::value>::type
append_one(std::ostringstream &out, T &&val) {
    out << std::forward<T>(val);
}

template <typename... Args>
std::string to_string(Args &&...args) {
    std::ostringstream out;
    // 逗号折叠从左到右求值，也允许空参数包。
    (append_one(out, std::forward<Args>(args)), ...);
    return out.str();
}

#if M1104_HAS_SPDLOG
spdlog::level::level_enum to_spd_level(LogLevel lvl);
#endif

/// 判断参数能否沿用现有 C printf 可变参数入口，不接受 std::string/view 对象。
template <typename T>
struct is_printf_arg {
    using Decayed = typename std::decay<T>::type;
    static constexpr bool value =
        (std::is_arithmetic<Decayed>::value || std::is_enum<Decayed>::value ||
            std::is_pointer<Decayed>::value) &&
        !std::is_same<Decayed, std::string>::value &&
        !std::is_same<Decayed, string_view>::value;
};

/// 递归检查全部参数是否可交给 printf；不验证格式串与类型是否匹配。
template <typename... Args>
struct are_printf_args_safe;
/// 空参数包不包含不安全类型。
template <>
struct are_printf_args_safe<> : std::true_type {};
/// 只有当前参数和其余参数都通过时才启用 printf。
template <typename T, typename... Rest>
struct are_printf_args_safe<T, Rest...>
    : std::integral_constant<bool,
          is_printf_arg<T>::value && are_printf_args_safe<Rest...>::value> {};

std::string format_printf_message(const char *format, ...);

template <typename... Args>
std::string format_printf_impl(
    std::true_type /*safe*/, string_view fmt, Args &&...args) {
    const std::string format(fmt);
    const auto message =
        format_printf_message(format.c_str(), std::forward<Args>(args)...);
    if (message.empty())
        return to_string(fmt, " ", std::forward<Args>(args)...);
    return message;
}

template <typename... Args>
std::string format_printf_impl(
    std::false_type /*safe*/, string_view fmt, Args &&...args) {
    return to_string(fmt, " ", std::forward<Args>(args)...);
}

template <typename... Args>
std::string format_printf(string_view fmt, Args &&...args) {
    return format_printf_impl(
        are_printf_args_safe<Args...>{}, fmt, std::forward<Args>(args)...);
}

inline bool has_brace_format(string_view fmt) {
    return fmt.find('{') != string_view::npos;
}

inline bool has_printf_format(string_view fmt) {
    return fmt.find('%') != string_view::npos;
}

// 只在能力边界选择完整实现；外层格式选择流程不夹杂条件编译。
#if M1104_HAS_STD_FORMAT
template <typename... Args>
std::string format_text(string_view fmt, Args &&...args) {
    // make_format_args 借用具名参数；不得转发为短命右值或保存参数存储。
    return std::vformat(fmt, std::make_format_args(args...));
}
#else
template <typename... Args>
std::string format_text(string_view fmt, Args &&...args) {
    return to_string(fmt, " ", std::forward<Args>(args)...);
}
#endif

template <typename... Args>
std::string format_flexible(string_view fmt, Args &&...args) {
    const bool prefer_braces = M1104_HAS_STD_FORMAT && has_brace_format(fmt);
    if (!prefer_braces && has_printf_format(fmt)) {
        return format_printf(fmt, std::forward<Args>(args)...);
    }
    return format_text(fmt, std::forward<Args>(args)...);
}

}  // namespace detail

LogLevel get_log_level();

void set_log_level(LogLevel lvl);

/// 按等级提供拼接和格式化方法的无状态入口；过滤阈值与后端由已编译核心共享。
/// 不持有资源或独立等级，不需要调用方创建、关闭或释放实例。
class Logger final {
public:
    constexpr Logger() noexcept = default;

    template <typename... Args>
    void debug(Args &&...args) const {
        this->write(LogLevel::Debug, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void info(Args &&...args) const {
        this->write(LogLevel::Info, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void warning(Args &&...args) const {
        this->write(LogLevel::Warning, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void error(Args &&...args) const {
        this->write(LogLevel::Error, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void debugf(string_view fmt, Args &&...args) const {
        this->write_formatted(
            LogLevel::Debug, fmt, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void infof(string_view fmt, Args &&...args) const {
        this->write_formatted(LogLevel::Info, fmt, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void warningf(string_view fmt, Args &&...args) const {
        this->write_formatted(
            LogLevel::Warning, fmt, std::forward<Args>(args)...);
    }

    template <typename... Args>
    void errorf(string_view fmt, Args &&...args) const {
        this->write_formatted(
            LogLevel::Error, fmt, std::forward<Args>(args)...);
    }

private:
    template <typename... Args>
    void write(LogLevel level, Args &&...args) const {
        if (detail::level_rank(level) < detail::level_rank(get_log_level()))
            return;
        const auto message = detail::to_string(std::forward<Args>(args)...);
        detail::write_log_message(level, message);
    }

    template <typename... Args>
    void write_formatted(
        LogLevel level, const string_view &fmt, Args &&...args) const {
        if (detail::level_rank(level) < detail::level_rank(get_log_level()))
            return;
        const auto message =
            detail::format_flexible(fmt, std::forward<Args>(args)...);
        detail::write_log_message(level, message);
    }
};

/// 公开的点调用入口；各翻译单元拥有无状态常量，共享库仅持有一份可变状态。
/// 不导出全局数据符号，也不依赖 C++17 inline 变量或跨翻译单元的构造顺序。
constexpr Logger log{};

#define M1104_LOG_DEBUG(...) ::mental1104::log.debug(__VA_ARGS__)
#define M1104_LOG_INFO(...) ::mental1104::log.info(__VA_ARGS__)
#define M1104_LOG_WARNING(...) ::mental1104::log.warning(__VA_ARGS__)
#define M1104_LOG_ERROR(...) ::mental1104::log.error(__VA_ARGS__)

// 格式串作为首个实参整体转发，零格式参数也不需要 GNU 逗号吞并扩展。
#define M1104_LOG_DEBUGF(...) ::mental1104::log.debugf(__VA_ARGS__)
#define M1104_LOG_INFOF(...) ::mental1104::log.infof(__VA_ARGS__)
#define M1104_LOG_WARNINGF(...) ::mental1104::log.warningf(__VA_ARGS__)
#define M1104_LOG_ERRORF(...) ::mental1104::log.errorf(__VA_ARGS__)

}  // namespace mental1104

#endif  // MENTAL1104_LOG_H
