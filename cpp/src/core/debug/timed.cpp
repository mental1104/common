#include "mental1104/core/debug/timed.h"

#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>

namespace mental1104 {
namespace detail {
namespace {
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

void print_timed_enter(const std::string &name) {
    try {
        write_timed_message("Entering " + name + '\n', false);
    } catch (...) {
        // 兼容旧符号，同时保证观测失败不影响目标执行。
    }
}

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

void print_timed_exit_for_name(const std::string &name, double seconds) {
    try {
        print_timed_exit(name.empty() ? "with " : name + " with ", seconds);
    } catch (...) {
        // 名称拼接也可能分配失败，须纳入同一尽力观测边界。
    }
}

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
    explicit ConsoleTimedObserver(std::string name) : name(std::move(name)) {}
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

TimedObserver make_console_timed_observer(std::string name) {
    return ConsoleTimedObserver(std::move(name));
}
}  // namespace mental1104
