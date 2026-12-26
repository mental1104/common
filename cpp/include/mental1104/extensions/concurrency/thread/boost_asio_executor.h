// include/mental1104/extensions/concurrency/thread/boost_asio_executor.h
#ifndef MENTAL1104_BOOST_ASIO_EXECUTOR_H
#define MENTAL1104_BOOST_ASIO_EXECUTOR_H

#pragma once

#include <functional>
#include <utility>

// 条件基类决定对象布局；运行时适配器必须读取其链接库生成的配置。
#include "mental1104/build_config.h"
#include "mental1104/foundation/std/environment/compiler_support.h"

#if defined(M1104_HAS_ASYNC_SIMPLE)
#include "async_simple/Executor.h"
#endif

#include "boost/asio/post.hpp"
#include "boost/asio/thread_pool.hpp"
#include "mental1104/core/concurrency/executor.h"

namespace mental1104 {

// 用 boost::asio::thread_pool 实现 IExecutor；可选实现 async_simple::Executor
// 接口
/// 持有具体线程池的非模板执行器；运行时实现由 mental1104 库提供。
class BoostAsioExecutor
#if defined(M1104_HAS_ASYNC_SIMPLE)
    : public async_simple::Executor,
      public IExecutor
#else
    : public IExecutor
#endif
{
public:
    explicit BoostAsioExecutor(std::size_t thread_count);

    void execute(std::function<void()> fn) override;

#if defined(M1104_HAS_ASYNC_SIMPLE)
    bool schedule(async_simple::Executor::Func func) override;

    using async_simple::Executor::schedule;
#endif

    boost::asio::thread_pool &underlying_pool() { return pool_; }

private:
    boost::asio::thread_pool pool_;
};

}  // namespace mental1104

#endif  // MENTAL1104_BOOST_ASIO_EXECUTOR_H
