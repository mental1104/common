import subprocess
import sys
from pathlib import Path


def test_core_without_site_packages():
    # 独立解释器禁用 site-packages，确保其他测试提前加载的 SDK 不会掩盖依赖。
    subprocess.run(
        [sys.executable, "-I", "-S", "-c", """
import sys
sys.path.insert(0, sys.argv[1])
from mental1104 import *
from mental1104.concurrency.singleflight import SingleFlightGroup as LegacyGroup

# 用核心组件完成一次加载，旧导入路径也必须指向同一个实现。
assert LegacyGroup is SingleFlightGroup
result = SingleFlightGroup().do("key", lambda: replace_space_with("a b"))
assert result.value == "a|b" and not result.shared
assert "mental1104.db" not in sys.modules
""", str(Path(__file__).resolve().parents[2])],
        check=True,
    )
