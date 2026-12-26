#pragma once

#include "mental1104/composition/concurrency/mn/mn_coroutine_pool.h"
#include "mental1104/extensions/concurrency/coroutine/async_simple_scheduler.h"

#if M1104_HAS_CXX20 && defined(M1104_HAS_ASYNC_SIMPLE)
namespace mental1104 {
using MnCoroutinePoolAsyncSimple =
    MnCoroutinePoolT<ThreadPoolExecutor, AsyncSimpleCoroutineScheduler>;
}  // namespace mental1104
#endif
