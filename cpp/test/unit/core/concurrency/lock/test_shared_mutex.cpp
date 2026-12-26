#include "mental1104/core/concurrency/lock/shared_mutex.h"
#include "mental1104/foundation/std/environment/compiler_support.h"

#include <gtest/gtest.h>
#include <mutex>
#include <type_traits>

#include <shared_mutex>

TEST(SharedMutexTest, TypeMapping) {
  EXPECT_TRUE((std::is_same<mental1104::detail::shared_mutex_t, std::shared_mutex>::value));
  EXPECT_TRUE((std::is_same<
               mental1104::detail::shared_lock_t<mental1104::detail::shared_mutex_t>,
               std::shared_lock<mental1104::detail::shared_mutex_t>>::value));
}
