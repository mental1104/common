#include "mental1104/composition/logging/log.h"

#include <cstdarg>

#include "mental1104/core/string/string_utils.h"

namespace mental1104 {

std::string detail::format_printf_message(const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    const int size = std::vsnprintf(nullptr, 0, format, arguments);
    va_end(arguments);
    if (size <= 0) return {};

    // 两轮分别开始、结束参数遍历；字符串分配异常时没有活动 va_list 需要回收。
    std::string buffer(static_cast<std::size_t>(size), '\0');
    va_start(arguments, format);
    // data() 提供可写的连续存储，末尾另有终止符空间。
    std::vsnprintf(
        buffer.data(), static_cast<std::size_t>(size) + 1, format, arguments);
    va_end(arguments);
    return buffer;
}

const char *detail::level_name(LogLevel lvl) {
    switch (lvl) {
        case LogLevel::Debug:
            return "DEBUG";
        case LogLevel::Info:
            return "INFO";
        case LogLevel::Warning:
            return "WARNING";
        case LogLevel::Error:
            return "ERROR";
    }
    return "UNKNOWN";
}

LogLevel detail::level_from_string(string_view text) {
    // 统一转换等级文本，沿用公共字符串接口的 C locale 语义。
    std::string tmp = mental1104::to_lower(text);

    if (tmp == "debug" || tmp == "dbg") return LogLevel::Debug;
    if (tmp == "info") return LogLevel::Info;
    if (tmp == "warning" || tmp == "warn") return LogLevel::Warning;
    if (tmp == "error" || tmp == "err") return LogLevel::Error;
    return LogLevel::Info;
}

LogLevel detail::default_level() {
    return level_from_string(M1104_LOG_DEFAULT_LEVEL);
}

LogLevel detail::env_level() {
    // getenv 可能返回 nullptr；这里先判 env 非空，再判首字符非 '\0'
    // 才解引用，避免用户担心的空指针解引用。
#if defined(_MSC_VER)
    char *env = NULL;
    size_t len = 0;
    if (_dupenv_s(&env, &len, "MENTAL1104_LOG_LEVEL") == 0 && env != NULL) {
        std::string text(env);
        std::free(env);
        if (!text.empty()) {
            return level_from_string(text);
        }
    }
#else
    if (const char *env = std::getenv("MENTAL1104_LOG_LEVEL")) {
        if (*env != '\0') {
            return level_from_string(env);
        }
    }
#endif
    return default_level();
}

std::atomic<LogLevel> &detail::global_level() {
    static std::atomic<LogLevel> lvl{env_level()};
#if M1104_HAS_SPDLOG
    // 静态 lambda 只在首次进入 global_level 时执行一次；如果直接把 set_level
    // 写在函数体，每次调用 global_level 都会重复设置 spdlog 等级。
    // 也可以用逗号表达式初始化静态 bool，但 lambda 让逻辑块更清晰。
    static bool init_spdlog = [] {
        // lvl 是静态原子，读取时用 memory_order_relaxed：这里只需要取值初始化
        // spdlog，不依赖任何同步顺序，避免无谓的栅栏/开销。
        // 如果不传该参数会走默认的
        // memory_order_seq_cst，语义上也能工作，但会施加更强的顺序/栅栏，带来不必要的开销。
        spdlog::set_level(
            detail::to_spd_level(lvl.load(std::memory_order_relaxed)));
        return true;
    }();
    (void)init_spdlog;
#endif
    return lvl;
}

#if M1104_HAS_SPDLOG

spdlog::level::level_enum detail::to_spd_level(LogLevel lvl) {
    // 适配层：将内部 LogLevel 映射到 spdlog::level
    // 枚举，集中封装避免在调用处直接写 spdlog 命名空间。
    switch (lvl) {
        case LogLevel::Debug:
            return spdlog::level::debug;  // DEBUG -> spdlog debug
        case LogLevel::Info:
            return spdlog::level::info;  // INFO -> spdlog info
        case LogLevel::Warning:
            return spdlog::level::warn;  // WARNING -> spdlog warn
        case LogLevel::Error:
            return spdlog::level::err;  // ERROR -> spdlog err
    }
    return spdlog::level::info;  // 默认兜底 info
}

#endif

LogLevel get_log_level() {
    // 读取当前全局日志等级（relaxed 原子读取）。
    return detail::global_level().load(std::memory_order_relaxed);
}

void set_log_level(LogLevel lvl) {
    // 更新全局等级；若启用 spdlog 同步其全局 level。
    detail::global_level().store(lvl, std::memory_order_relaxed);
#if M1104_HAS_SPDLOG
    spdlog::set_level(detail::to_spd_level(lvl));
#endif
}

void detail::write_log_message(LogLevel level, const std::string &message) {
#if M1104_HAS_SPDLOG
    spdlog::log(detail::to_spd_level(level), message);
#else
    auto &out = (level == LogLevel::Error) ? std::cerr : std::cout;
    out << "[" << detail::level_name(level) << "] " << message << std::endl;
#endif
}

}  // namespace mental1104
