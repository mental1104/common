"""进程内按键合并重复调用，仅依赖标准库。"""
from __future__ import annotations

import threading
from dataclasses import dataclass
from typing import Callable, Dict, Generic, Optional, TypeVar

K = TypeVar("K")
T = TypeVar("T")


@dataclass(frozen=True)
class SingleFlightResult(Generic[T]):
    value: T
    shared: bool
    stale: bool = False


class _Call(Generic[T]):
    def __init__(self) -> None:
        self.done = threading.Event()
        self.value: Optional[T] = None
        self.error: Optional[BaseException] = None


class SingleFlightGroup(Generic[K, T]):
    """Coalesce concurrent calls with the same key inside one process."""

    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._calls: Dict[K, _Call[T]] = {}

    def do(self, key: K, loader: Callable[[], T]) -> SingleFlightResult[T]:
        with self._lock:
            call = self._calls.get(key)
            if call is None:
                call = _Call()
                self._calls[key] = call
                leader = True
            else:
                leader = False

        if not leader:
            call.done.wait()
            if call.error is not None:
                raise call.error
            return SingleFlightResult(
                value=call.value,
                shared=True,
            )  # type: ignore[arg-type]

        try:
            call.value = loader()
        except BaseException as exc:
            call.error = exc
        finally:
            call.done.set()
            with self._lock:
                if self._calls.get(key) is call:
                    del self._calls[key]

        if call.error is not None:
            raise call.error
        return SingleFlightResult(
            value=call.value,
            shared=False,
        )  # type: ignore[arg-type]
