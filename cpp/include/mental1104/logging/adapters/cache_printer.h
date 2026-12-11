#ifndef MENTAL1104_LOGGING_ADAPTERS_CACHE_PRINTER_H
#define MENTAL1104_LOGGING_ADAPTERS_CACHE_PRINTER_H

#include "mental1104/core/cache.h"
#include "mental1104/log.h"

namespace mental1104 {
namespace log_detail {
template <typename F, typename S, typename P, typename X, typename H,
    typename E>
struct is_supported<cache_detail::MemoizedFunction<F, S, P, X, H, E>>
    : std::true_type {};

/// 输出一次加锁取得的统计快照，不复制条目、不要求 Key 可输出或可排序。
template <typename F, typename S, typename P, typename X, typename H,
    typename E>
std::string format_value(
    const cache_detail::MemoizedFunction<F, S, P, X, H, E>& cache) {
    const CacheInfo info = cache.cache_info();
    std::ostringstream os;
    os << "{hits: " << info.hits << ", misses: " << info.misses
       << ", currsize: " << info.currsize << ", maxsize: ";
    if (info.unbounded)
        os << "unbounded";
    else
        os << info.maxsize;
    os << "}";
    return os.str();
}
}  // namespace log_detail

namespace cache_detail {
/// 通用日志模板经流式 ADL 找到适配器，避免受模板定义时的重载查找顺序影响。
template <typename F, typename S, typename P, typename X, typename H,
    typename E>
std::ostream& operator<<(
    std::ostream& out, const MemoizedFunction<F, S, P, X, H, E>& cache) {
    return out << log_detail::format_value(cache);
}
}  // namespace cache_detail
}  // namespace mental1104
#endif  // MENTAL1104_LOGGING_ADAPTERS_CACHE_PRINTER_H
