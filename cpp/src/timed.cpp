#include "mental1104/timed.h"

#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>

namespace mental1104 {
namespace detail {
namespace {
/// 仅保护本模块完整消息的输出，不在锁内执行目标或用户观察者。
/// 模块外直接写入 cout 的代码不受此锁协调。
/// @param message 已在局部流中格式化的完整消息。
/// @param flush 是否保持原 Exit 的显式刷新行为。
void write_timed_message(const std::string &message, bool flush) {
    static std::mutex output_mutex;
    std::lock_guard<std::mutex> lock(output_mutex);
    std::cout.write(
        message.data(), static_cast<std::streamsize>(message.size()));
    if (flush) {
        std::cout.flush();
    }
}
}  // namespace

/// 输出进入消息；这是计时器的用户可见输出，不转成日志等级消息。
/// @param name 当前调用期间有效的显示名称。
void print_timed_enter(const std::string &name) {
    try {
        write_timed_message("Entering " + name + '\n', false);
    } catch (...) {
        // 兼容旧符号，同时保证观测失败不影响目标执行。
    }
}

/// 兼容旧已编译调用方：标签已包含名称和 with 前缀，不重新解释或拼接。
/// @param label 名称与 with 前缀，不保存引用。
/// @param seconds 执行耗时，单位为秒。
void print_timed_exit(const std::string &label, double seconds) {
    try {
        std::ostringstream output;
        output << "Exiting " << label << std::fixed << std::setprecision(10)
               << seconds << " seconds\n";
        write_timed_message(output.str(), true);
    } catch (...) {
        // 局部格式化与输出异常均属于可丢弃的观测失败。
    }
}

/// 在已编译核心统一拼接退出标签，沿用旧接口的精度与刷新行为。
/// @param name 原始函数名称，空名称时省略名称及其后分隔空格，不保存引用。
/// @param seconds 执行耗时，单位为秒。
void print_timed_exit_for_name(const std::string &name, double seconds) {
    try {
        print_timed_exit(name.empty() ? "with " : name + " with ", seconds);
    } catch (...) {
        // 名称拼接也可能分配失败，须纳入同一尽力观测边界。
    }
}

/// 同步通知的统一异常边界，不持控制台锁调用观察者。
/// @param observer 实例回调，空时不构造事件。
/// @param type 当前事件类型。
/// @param duration Exit 的原始耗时；Enter 不使用该值。
void notify_timed(const TimedObserver &observer, TimedEventType type,
    std::chrono::duration<double> duration) noexcept {
    if (!observer) {
        return;
    }
    try {
        const TimedEvent event{type, duration};
        observer(event);
    } catch (...) {
        // 事件生命周期仅覆盖同步回调，异常不得改变目标返回值或异常。
    }
}

}  // namespace detail

namespace {
/// 名称属于控制台策略，复制观察者时同时复制名称，不进入计时核心。
class ConsoleTimedObserver {
    std::string name;

public:
    /// @param name 显示名称，按值接收后转入当前观察者。
    explicit ConsoleTimedObserver(std::string name) : name(std::move(name)) {}
    /// 同步消费计时事件，输出异常由兼容输出核心隔离。
    /// @param event 当前借用事件，不保存引用。
    void operator()(const TimedEvent &event) const {
        if (event.type == TimedEventType::Enter) {
            detail::print_timed_enter(this->name);
        } else {
            detail::print_timed_exit_for_name(
                this->name, event.duration.count());
        }
    }
};
}  // namespace

/// 创建拥有独立名称状态的控制台观察者。
/// @param name 显示名称，转入观察者；构造异常仍可传播。
/// @return 可复制的控制台观察者。
TimedObserver make_console_timed_observer(std::string name) {
    return ConsoleTimedObserver(std::move(name));
}
}  // namespace mental1104
