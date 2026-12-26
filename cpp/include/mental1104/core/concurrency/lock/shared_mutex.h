// walkthrough: done
#ifndef MENTAL1104_CONCURRENCY_LOCK_SHARED_MUTEX_H
#define MENTAL1104_CONCURRENCY_LOCK_SHARED_MUTEX_H

#include <mutex>
#include <shared_mutex>

#include "mental1104/foundation/std/environment/compiler_support.h"

namespace mental1104 {
namespace detail {
using shared_mutex_t = std::shared_mutex;
template <typename Mutex>
using shared_lock_t = std::shared_lock<Mutex>;
}  // namespace detail
}  // namespace mental1104

#endif  // MENTAL1104_CONCURRENCY_LOCK_SHARED_MUTEX_H
