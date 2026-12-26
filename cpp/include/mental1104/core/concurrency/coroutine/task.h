// include/mental1104/core/concurrency/coroutine/task.h
#ifndef MENTAL1104_TASK_H
#define MENTAL1104_TASK_H

#pragma once

#include "mental1104/foundation/std/environment/compiler_support.h"

#if M1104_HAS_CXX20

#include <coroutine>
#include <exception>
#include <utility>

namespace mental1104 {

/// 独占协程帧的可移动任务；调用方通过完整 promise_type 编译协程。
class Task {
public:
    struct promise_type;
    using handle_type = std::coroutine_handle<promise_type>;

    Task() noexcept : handle_(nullptr) {}
    explicit Task(handle_type h) : handle_(h) {}

    Task(Task &&other) noexcept : handle_(other.handle_) {
        other.handle_ = nullptr;
    }
    Task(const Task &) = delete;

    ~Task();

    Task &operator=(Task &&other) noexcept;

    bool done() const;

    void resume();

    handle_type native_handle() const { return handle_; }

    explicit operator bool() const noexcept { return handle_ != nullptr; }

    /// 协程编译协议；返回类型与挂起语义必须在调用方可见。
    struct promise_type {
        Task get_return_object() {
            return Task{handle_type::from_promise(*this)};
        }
        std::suspend_always initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void unhandled_exception() { std::terminate(); }
        void return_void() {}
    };

private:
    handle_type handle_;
};

}  // namespace mental1104

#endif  // __cplusplus >= 202002L

#endif  // MENTAL1104_TASK_H
