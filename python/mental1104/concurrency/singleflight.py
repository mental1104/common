"""兼容旧的导入路径。仅显式访问分布式协调接口时加载 Redis。"""
from .local_singleflight import SingleFlightGroup, SingleFlightResult

__all__ = ["SingleFlightGroup", "SingleFlightResult"]


def __getattr__(name):
    if name in {"CacheLookup", "RebuildTimeoutError", "RedisSingleFlight", "RedisSingleFlightOptions"}:
        from . import redis_singleflight

        return getattr(redis_singleflight, name)
    raise AttributeError(name)
