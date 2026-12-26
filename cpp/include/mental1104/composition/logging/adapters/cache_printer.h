#ifndef MENTAL1104_LOGGING_ADAPTERS_CACHE_PRINTER_H
#define MENTAL1104_LOGGING_ADAPTERS_CACHE_PRINTER_H

#include "mental1104/core/cache/cache.h"
#include "mental1104/composition/logging/log.h"

namespace mental1104 {
namespace log_detail {
template <typename F, typename S, typename P, typename X, typename H,
    typename E>
struct is_supported<cache_detail::MemoizedFunction<F, S, P, X, H, E>>
    : std::true_type {};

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
template <typename F, typename S, typename P, typename X, typename H,
    typename E>
std::ostream& operator<<(
    std::ostream& out, const MemoizedFunction<F, S, P, X, H, E>& cache) {
    return out << log_detail::format_value(cache);
}
}  // namespace cache_detail
}  // namespace mental1104
#endif  // MENTAL1104_LOGGING_ADAPTERS_CACHE_PRINTER_H
