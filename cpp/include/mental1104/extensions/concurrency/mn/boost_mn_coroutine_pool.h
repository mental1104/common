// include/mental1104/extensions/concurrency/mn/boost_mn_coroutine_pool.h
#ifndef MENTAL1104_BOOST_MN_COROUTINE_POOL_H
#define MENTAL1104_BOOST_MN_COROUTINE_POOL_H

#pragma once

#if __cplusplus >= 202002L

#include "mental1104/composition/concurrency/mn/mn_coroutine_pool.h"
#include "mental1104/extensions/concurrency/mn/async_simple_mn_coroutine_pool.h"
#include "mental1104/extensions/concurrency/thread/boost_asio_executor.h"

namespace mental1104 {
// Boost.Asio 线程池 + Basic 调度
using BoostMnCoroutinePool =
    MnCoroutinePoolT<BoostAsioExecutor, BasicCoroutineScheduler>;

#if defined(M1104_HAS_ASYNC_SIMPLE)
// Boost.Asio 线程池 + async_simple 调度
using BoostMnCoroutinePoolAsyncSimple =
    MnCoroutinePoolT<BoostAsioExecutor, AsyncSimpleCoroutineScheduler>;
#endif

}  // namespace mental1104

#endif  // __cplusplus >= 202002L

#endif  // MENTAL1104_BOOST_MN_COROUTINE_POOL_H
