#include "mental1104/core/concurrency/coroutine/task.h"

#if M1104_HAS_CXX20
namespace mental1104 {

Task::~Task() {
    if (this->handle_) {
        this->handle_.destroy();
    }
}

Task &Task::operator=(Task &&other) noexcept {
    if (this != &other) {
        if (this->handle_) {
            this->handle_.destroy();
        }
        this->handle_ = other.handle_;
        other.handle_ = nullptr;
    }
    return *this;
}

bool Task::done() const { return !this->handle_ || this->handle_.done(); }

void Task::resume() {
    if (this->handle_ && !this->handle_.done()) {
        this->handle_.resume();
    }
}

}  // namespace mental1104
#endif
