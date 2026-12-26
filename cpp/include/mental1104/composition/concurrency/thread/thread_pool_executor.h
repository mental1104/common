// include/mental1104/composition/concurrency/thread/thread_pool_executor.h
#ifndef MENTAL1104_THREAD_POOL_EXECUTOR_H
#define MENTAL1104_THREAD_POOL_EXECUTOR_H

#pragma once

#include <utility>

#include "mental1104/core/concurrency/executor.h"
#include "mental1104/core/concurrency/thread/thread_util.h"

namespace mental1104 {

class ThreadPoolExecutor : public IExecutor {
public:
    explicit ThreadPoolExecutor(std::size_t thread_count);

    void execute(std::function<void()> fn) override;

    ::ThreadPool &underlying_pool() { return pool_; }

private:
    ::ThreadPool pool_;
};

}  // namespace mental1104

#endif  // MENTAL1104_THREAD_POOL_EXECUTOR_H
