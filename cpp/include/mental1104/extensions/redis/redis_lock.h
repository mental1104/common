#pragma once
#include <sw/redis++/cxx17/sw/redis++/cxx_utils.h>
#include <sw/redis++/redis++.h>

#include <chrono>
#include <memory>
#include <string>
#include <type_traits>

#include "mental1104/foundation/std/environment/compiler_support.h"

using namespace sw::redis;

namespace mental1104 {
class RedisSingleFlightLock;
}

// 读图索引：
// - 这个类用 Redis 的 SET NX PX 做分布式互斥锁，value_ 是本客户端的唯一标识。
// - try_lock(expire) => SET key value NX PX expire 成功则持锁；默认 30s 过期。
// - unlock() => Lua 校验 value 相等才 DEL，析构也会尝试释放，防止泄露。
// - create_redis_from_env() 从 REDIS_HOST/REDIS_PORT/REDISCLI_AUTH
// 构建共享连接。 注意点：
// - value_ 使用随机设备+64bit 引擎生成约 128bit 随机串；生产可替换成
// UUID/更强随机源。
// - 没有自动续期，长任务需自行延长或实现看门狗；锁是非可重入的。

// ======================================================================
// Redis分布式锁实现
// ======================================================================
/// 借用共享 Redis 连接实现带租期的非可重入锁；析构尽力释放，未提供自动续期。
class RedisLock {
public:
    RedisLock(std::shared_ptr<Redis> redis, const std::string &key);

    bool try_lock(
        std::chrono::milliseconds expire = std::chrono::milliseconds(30000)) {
        return try_lock_impl(expire);
    }

    template <typename Rep, typename Period>
    bool try_lock(const std::chrono::duration<Rep, Period> &expire) {
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(expire);
        if (ms.count() < 0) ms = std::chrono::milliseconds(0);
        return try_lock_impl(ms);
    }

    template <typename T>
    typename std::enable_if<std::is_integral<T>::value, bool>::type try_lock(
        T expire_ms) {
        if (expire_ms < 0) expire_ms = 0;
        return try_lock_impl(
            std::chrono::milliseconds(static_cast<long long>(expire_ms)));
    }

private:
    friend class mental1104::RedisSingleFlightLock;

    bool try_lock_or_throw(std::chrono::milliseconds expire);

    void unlock_or_throw();

    bool try_lock_impl(std::chrono::milliseconds expire);

public:
    void unlock();

    ~RedisLock();

private:
    std::string generate_unique_value();

    std::shared_ptr<Redis> redis_;
    std::string key_;
    std::string value_;
    bool locked_;
};

std::shared_ptr<Redis> create_redis_from_env();
