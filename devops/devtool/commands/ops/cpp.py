from __future__ import annotations

import platform
import re
import shutil
import subprocess
from pathlib import Path
from typing import Mapping

from devtool.commands.common import (
    BOOST_REQUIRED_SUBMODULES,
    BOOST_SPARSE_LIST,
    CPP_BENCH_ARTIFACT_DIR,
    CPP_BUILD_DIR,
    CPP_SRC_DIR,
    ROOT,
    ensure_dir,
    run,
    strip_proxies,
)
from devtool.context import is_windows

_GITMODULE_PATH_RE = re.compile(r"^\s*path\s*=\s*(.+)$")
_BOOST_SUBMODULE_PATH = ROOT / "cpp" / "lib" / "boost"
_BOOST_REL_PATH = "cpp/lib/boost"


def _repair_empty_submodule(rel: str, env: Mapping[str, str]) -> bool:
    """If the submodule worktree exists but is empty, force-checkout from its module git-dir."""
    worktree = ROOT / rel
    module_git = ROOT / ".git" / "modules" / Path(rel)
    if not worktree.exists() or not module_git.exists():
        return False
    entries = [p for p in worktree.iterdir() if p.name not in {".git", ".gitmodules"}]
    if entries:
        return False
    try:
        run(
            ["git", f"--git-dir={module_git}", f"--work-tree={worktree}", "checkout", "-f"],
            env=env,
            cwd=ROOT,
        )
        return True
    except subprocess.CalledProcessError:
        pass
    try:
        # fallback: archive from cached module (read-only)
        archive = subprocess.run(
            ["git", f"--git-dir={module_git}", "archive", "HEAD"],
            env=env,
            cwd=ROOT,
            check=True,
            stdout=subprocess.PIPE,
        ).stdout
        subprocess.run(
            ["tar", "-x", "-C", str(worktree)],
            input=archive,
            check=True,
        )
        return True
    except subprocess.CalledProcessError:
        return False


def _gitmodule_paths() -> list[str]:
    gm = ROOT / ".gitmodules"
    if not gm.exists():
        return []
    paths: list[str] = []
    for raw in gm.read_text().splitlines():
        m = _GITMODULE_PATH_RE.match(raw)
        if m:
            rel = m.group(1).strip()
            if rel:
                paths.append(rel)
    return paths


def _skip_list(env: Mapping[str, str]) -> set[str]:
    raw = env.get("SKIP_SUBMODULES", "")
    items = [x.strip() for part in raw.replace(",", " ").split() for x in [part] if x.strip()]
    return set(items)


def submodules_ready(env: Mapping[str, str]) -> bool:
    git_dir = ROOT / ".git"
    if not git_dir.exists():
        return True
    env_np = strip_proxies(env)
    try:
        proc = subprocess.run(
            ["git", "submodule", "status", "--recursive"],
            cwd=str(ROOT),
            env=env_np,
            text=True,
            capture_output=True,
            check=True,
        )
    except subprocess.CalledProcessError:
        return False
    lines = [line.strip() for line in proc.stdout.splitlines() if line.strip()]
    if not lines:
        return True
    for line in lines:
        if not line:
            continue
        if line[0] in {"-", "+", "U"} or "dirty" in line:
            return False
    skip = _skip_list(env_np)
    for rel in _gitmodule_paths():
        if rel in skip:
            continue
        path = ROOT / rel
        if not path.exists():
            return False
        populated = any(p.name not in {".git", ".gitmodules"} for p in path.iterdir())
        if not populated:
            return False
    return True


def submodule_builds_ready(env: Mapping[str, str]) -> bool:
    paths = _gitmodule_paths()
    if not paths:
        return True
    skip = _skip_list(env)
    wanted = _wanted_list(env, paths)
    for rel in paths:
        if rel not in wanted or rel in skip:
            continue
        path = ROOT / rel
        if not path.exists() or not (path / "CMakeLists.txt").exists():
            continue
        build_dir = path / "build"
        if not (build_dir / "CMakeCache.txt").exists():
            return False
    return True


def prepare_submodules(env: Mapping[str, str], *, skip_when_ready: bool = False) -> None:
    ready = submodules_ready(env)
    build_ready = submodule_builds_ready(env)
    if skip_when_ready and ready and build_ready:
        print("[info] 检测到 C++ 子模块已就绪，跳过更新/构建")
        return
    if not ready:
        try:
            git_submodules(env)
        except subprocess.CalledProcessError as exc:
            print(f"[warn] git submodule 更新失败 ({exc}), 尝试使用已有缓存强制 checkout")
            # best-effort repair using cached modules
            for rel in _gitmodule_paths():
                _repair_empty_submodule(rel, strip_proxies(env))
        build_ready = False
    if not build_ready or not ready or not skip_when_ready:
        build_submodules(env)


def _wanted_list(env: Mapping[str, str], all_paths: list[str]) -> list[str]:
    raw = env.get("BUILD_SUBMODULES", "")
    if raw.strip().lower() == "all":
        return all_paths
    parts = [x.strip() for part in raw.replace(",", " ").split() for x in [part] if x.strip()]
    if parts:
        return parts
    # default: only the ones that actually produce needed libs
    return ["cpp/lib/cJSON", "cpp/lib/hiredis", "cpp/lib/redis-plus-plus"]


def git_submodules(env: Mapping[str, str]) -> None:
    git_dir = ROOT / ".git"
    if not git_dir.exists():
        return
    env_np = strip_proxies(env)
    skip = _skip_list(env_np)
    try:
        run(["git", "submodule", "sync", "--recursive"], env=env_np, cwd=ROOT)
    except subprocess.CalledProcessError:
        print("[warn] git submodule sync 失败，继续尝试 update")
    all_paths = _gitmodule_paths()
    non_boost = [p for p in all_paths if p and p != _BOOST_REL_PATH]
    if skip:
        non_boost = [p for p in non_boost if p not in skip]
    if non_boost:
        base_cmd = [
            "git",
            "submodule",
            "update",
            "--init",
            "--recursive",
            "--jobs",
            env_np.get("JOBS", "1"),
        ]
        update_cmd = [*base_cmd, "--depth", "1", "--filter=blob:none", "--", *non_boost]
        try:
            run(update_cmd, env=env_np, cwd=ROOT)
        except subprocess.CalledProcessError:
            print("[warn] 子模块 partial clone 失败，正在回退为完整检出（非 boost）")
            run([*base_cmd, "--force", "--", *non_boost], env=env_np, cwd=ROOT)
        for rel in non_boost:
            if _repair_empty_submodule(rel, env_np):
                print(f"[warn] 检测到子模块 {rel} 为空，已强制 checkout 修复")
    if _BOOST_REL_PATH not in skip:
        _update_boost_root(env_np)
        _apply_boost_sparse_checkout(env_np)
        _update_boost_modules(env_np)
        if _repair_empty_submodule(_BOOST_REL_PATH, env_np):
            print(f"[warn] 检测到子模块 {_BOOST_REL_PATH} 为空，已强制 checkout 修复")


def _load_boost_sparse_patterns() -> list[str]:
    if not BOOST_SPARSE_LIST.exists():
        return []
    patterns: list[str] = []
    for raw in BOOST_SPARSE_LIST.read_text().splitlines():
        line = raw.split("#", 1)[0].strip()
        if line:
            patterns.append(line)
    return patterns


def _apply_boost_sparse_checkout(env: Mapping[str, str]) -> None:
    if env.get("BOOST_FULL_CHECKOUT", "").lower() in {"1", "true", "yes"}:
        return
    if not _BOOST_SUBMODULE_PATH.exists():
        return
    patterns = _load_boost_sparse_patterns()
    if not patterns:
        return
    git_base = ["git", "-C", str(_BOOST_SUBMODULE_PATH), "sparse-checkout"]
    run_env = {k: str(v) for k, v in env.items()}
    try:
        subprocess.run([*git_base, "init", "--cone"], cwd=str(ROOT), env=run_env, check=True)
        subprocess.run(
            [*git_base, "set", "--stdin"],
            cwd=str(ROOT),
            env=run_env,
            input=("\n".join(patterns) + "\n").encode(),
            check=True,
        )
    except subprocess.CalledProcessError as exc:
        print(f"[warn] Boost sparse-checkout 失败（{exc}），已回退为全量检出")


def _load_boost_required_modules() -> list[str]:
    if not BOOST_REQUIRED_SUBMODULES.exists():
        return []
    modules: list[str] = []
    for raw in BOOST_REQUIRED_SUBMODULES.read_text().splitlines():
        line = raw.split("#", 1)[0].strip()
        if line:
            modules.append(line)
    return modules


def _update_boost_root(env: Mapping[str, str]) -> None:
    cmd = [
        "git",
        "submodule",
        "update",
        "--init",
        "--depth",
        "1",
        "--",
        _BOOST_REL_PATH,
    ]
    try:
        run(cmd, env=env, cwd=ROOT)
    except subprocess.CalledProcessError:
        print("[warn] Boost partial clone 失败，正在回退为完整检出")
        run(["git", "submodule", "update", "--init", "--force", "--", _BOOST_REL_PATH], env=env, cwd=ROOT)


def _update_boost_modules(env: Mapping[str, str]) -> None:
    if env.get("BOOST_FULL_CHECKOUT", "").lower() in {"1", "true", "yes"}:
        run(["git", "-C", str(_BOOST_SUBMODULE_PATH), "submodule", "update", "--init", "--recursive"], env=env)
        return
    modules = _load_boost_required_modules()
    if not modules or not _BOOST_SUBMODULE_PATH.exists():
        return
    cmd = [
        "git",
        "-C",
        str(_BOOST_SUBMODULE_PATH),
        "submodule",
        "update",
        "--init",
        "--recursive",
        "--",
        *modules,
    ]
    try:
        run(cmd, env=env)
    except subprocess.CalledProcessError:
        print("[warn] Boost 内部子模块 partial clone 失败，正在回退为完整检出所需模块")
        run(["git", "-C", str(_BOOST_SUBMODULE_PATH), "submodule", "update", "--init", "--recursive", "--force", "--", *modules], env=env)
    _ensure_boost_headers(env, modules)


def _ensure_boost_headers(env: Mapping[str, str], modules: list[str]) -> None:
    required = [
        _BOOST_SUBMODULE_PATH / "boost" / "asio" / "post.hpp",
        _BOOST_SUBMODULE_PATH / "boost" / "multiprecision" / "mpfr.hpp",
    ]
    missing = [p for p in required if not p.exists()]
    if not missing:
        return
    print("[warn] Boost sparse checkout missing headers, fetching required submodules recursively")
    try:
        run(
            ["git", "-C", str(_BOOST_SUBMODULE_PATH), "submodule", "update", "--init", "--recursive", "--depth", "1", "--", *modules],
            env=env,
        )
    except Exception:
        # fall back to full checkout
        print("[warn] Boost targeted fetch failed，fallback to full checkout")
        run(["git", "-C", str(_BOOST_SUBMODULE_PATH), "submodule", "update", "--init", "--recursive"], env=env)


def _project_cxx_standard() -> str | None:
    settings = CPP_SRC_DIR / "cmake" / "project_settings.cmake"
    if not settings.exists():
        return None
    for raw in settings.read_text().splitlines():
        m = re.match(r"\s*set\(CMAKE_CXX_STANDARD\s+([0-9]+)\)", raw)
        if m:
            return m.group(1)
    return None


def _hiredis_install_dir() -> Path:
    return ROOT / "cpp" / "lib" / "hiredis" / "build" / "install"


def _hiredis_config_dir(install_dir: Path) -> Path:
    return install_dir / "lib" / "cmake" / "hiredis"


def build_submodules(
    env: Mapping[str, str],
    *,
    strict: bool = False,
    only: set[str] | None = None,
    build_root: Path | None = None,
    cmake_options: tuple[str, ...] = (),
) -> None:
    """构建选中的 SDK，供 devtool 或 CMake 自动准备流程复用。

    Args:
        env: 子进程环境，包含编译配置和并发数量，不修改调用方映射。
        strict: 为真时传播首个失败；否则保持原来的尽力构建行为。
        only: 指定需要构建的源码路径集合；为空时沿用仓库默认选择。
        build_root: 可选的独立构建根目录；CMake 用它隔离不同构建树的 SDK ABI。
            未提供时保持原有源码目录下 build 的布局。
        cmake_options: 主工程明确传入的 SDK 编译器与 ABI 配置参数。
    """
    skip = _skip_list(env)
    paths = _gitmodule_paths()
    wanted = _wanted_list(env, paths)
    hiredis_build = (
        build_root / "hiredis" if build_root is not None else ROOT / "cpp/lib/hiredis/build"
    )
    hiredis_install = (
        hiredis_build / "install" if build_root is not None else _hiredis_install_dir()
    )
    extra_cmake_args = {
        # cJSON 在配置时展开安装绝对路径，事后传 --prefix 无法改变目标。
        "cpp/lib/cJSON": [
            "-DENABLE_CUSTOM_COMPILER_FLAGS=OFF",
            "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
            *([f"-DCMAKE_INSTALL_PREFIX={env['PREFIX']}"] if env.get("PREFIX") else []),
        ],
        "cpp/lib/hiredis": [
            "-DDISABLE_TESTS=ON",
            f"-DCMAKE_INSTALL_PREFIX={hiredis_install}",
        ],
        "cpp/lib/redis-plus-plus": [
            f"-DREDIS_PLUS_PLUS_BUILD_TEST={'OFF' if build_root is not None else 'ON'}"
        ],
    }
    build_env = cmake_build_env(env)
    is_windows = platform.system().lower() == "windows"
    for rel in paths:
        if only is None:
            if rel not in wanted or rel in skip:
                continue
        else:
            if rel in skip or rel not in only:
                continue
        if is_windows and rel in {"cpp/lib/redis-plus-plus", "cpp/lib/hiredis"}:
            print(f"[warn] Skip {rel} on Windows (not supported)")
            continue
        path = ROOT / rel
        if not path.exists() or not (path / "CMakeLists.txt").exists():
            continue
        build_dir = build_root / path.name if build_root is not None else path / "build"
        ensure_dir(build_dir)
        try:
            cmake_args = [
                env["CMAKE"],
                "-S",
                str(path),
                "-B",
                str(build_dir),
                f'-DCMAKE_BUILD_TYPE={env["CPP_BUILD_TYPE"]}',
            ]
            cmake_args.extend(cmake_options)
            cmake_args += extra_cmake_args.get(rel, [])
            if rel == "cpp/lib/redis-plus-plus":
                hiredis_install_lib = hiredis_install / "lib"
                hiredis_lib = None
                hiredis_include = hiredis_install / "include"
                if (hiredis_include / "hiredis" / "hiredis.h").exists():
                    cmake_args.append(f"-DHIREDIS_HEADER={hiredis_include}")
                for base in (hiredis_install_lib, hiredis_build):
                    if hiredis_lib:
                        break
                    for name in (
                        "libhiredis.so",
                        "libhiredis.a",
                        "libhiredis.dylib",
                        "libhiredisd.so",
                        "libhiredisd.a",
                        "libhiredisd.dylib",
                    ):
                        candidate = base / name
                        if candidate.exists():
                            hiredis_lib = candidate
                            break
                if hiredis_lib:
                    cmake_args.append(f"-DHIREDIS_LIB={hiredis_lib}")
                hiredis_config_dir = _hiredis_config_dir(hiredis_install)
                if (hiredis_config_dir / "hiredis-config.cmake").exists():
                    cmake_args.append(f"-Dhiredis_DIR={hiredis_config_dir}")
                redispp_std = env.get("REDISPP_CXX_STD") or env.get("CXX_STD") or _project_cxx_standard()
                if redispp_std:
                    cmake_args.append(f"-DREDIS_PLUS_PLUS_CXX_STANDARD={redispp_std}")
            run(cmake_args, env=env)
            run([env["CMAKE"], "--build", str(build_dir), "--parallel", env["JOBS"]], env=build_env)
            if rel == "cpp/lib/hiredis":
                run([env["CMAKE"], "--install", str(build_dir), "--prefix", str(hiredis_install)], env=env)
        except Exception:
            if strict:
                raise
            print(f"[warn] 子模块 {rel} 构建失败，已跳过（可用 BUILD_SUBMODULES=all 重新尝试）")


def _redispp_build_dir() -> Path:
    return ROOT / "cpp" / "lib" / "redis-plus-plus" / "build"


def _redispp_test_binary(build_dir: Path) -> Path | None:
    candidates = [
        build_dir / "test" / "test_redis++",
        build_dir / "test_redis++",
    ]
    for candidate in candidates:
        if candidate.exists():
            return candidate
        exe = candidate.with_suffix(".exe")
        if exe.exists():
            return exe
    return None


def _prepend_library_path(env: dict[str, str], paths: list[Path]) -> None:
    if is_windows():
        return
    key = "DYLD_LIBRARY_PATH" if platform.system().lower() == "darwin" else "LD_LIBRARY_PATH"
    existing = env.get(key, "")
    additions = [str(p) for p in paths if p.exists()]
    if not additions and not existing:
        return
    merged = additions + ([existing] if existing else [])
    env[key] = ":".join(merged)


def cmake_build_env(env: Mapping[str, str]) -> dict[str, str]:
    build_env = dict(env)
    verbose = str(env.get("BUILD_VERBOSE", "0")).strip().lower() in ("1", "true", "yes", "on")
    build_env["VERBOSE"] = "1" if verbose else "0"
    return build_env


def _is_multi_config() -> bool:
    cache = CPP_BUILD_DIR / "CMakeCache.txt"
    if not cache.exists():
        return False
    return "CMAKE_CONFIGURATION_TYPES:STRING=" in cache.read_text()


def _core_library_present(build_dir: Path) -> bool:
    lib_dir = build_dir / "lib"
    bin_dir = build_dir / "bin"
    patterns = ["libmental1104.*", "mental1104.dll"]
    for pat in patterns:
        if lib_dir.exists() and list(lib_dir.glob(pat)):
            return True
        if bin_dir.exists() and list(bin_dir.glob(pat)):
            return True
    return False


def _ensure_core_library_for_install(env: Mapping[str, str]) -> None:
    build_dir = CPP_BUILD_DIR
    if not build_dir.exists():
        return
    if _core_library_present(build_dir):
        return
    cmd = [env["CMAKE"], "--build", str(build_dir), "--target", "mental1104"]
    if _is_multi_config():
        cmd += ["--config", env["CPP_BUILD_TYPE"]]
    run(cmd, env=cmake_build_env(env))


def _redispp_expected_dylibs(build_dir: Path) -> list[str]:
    install_script = build_dir / "cmake_install.cmake"
    if not install_script.exists():
        return []
    text = install_script.read_text()
    names = sorted(set(re.findall(r"libredis\\+\\+[^\\\"]*\\.dylib", text)))
    return names


def _find_redispp_dylib(build_dir: Path) -> Path | None:
    for cand in build_dir.rglob("libredis++.dylib"):
        if cand.is_file():
            return cand
    for cand in build_dir.rglob("libredis++*.dylib"):
        if cand.is_file():
            return cand
    return None


def _reconfigure_redispp(env: Mapping[str, str], build_dir: Path, *, shared: bool) -> None:
    redispp_root = ROOT / "cpp" / "lib" / "redis-plus-plus"
    ensure_dir(build_dir)
    extra_link_flags: list[str] = []
    extra_cxx_flags: list[str] = []
    if platform.system().lower() == "darwin":
        cxx = env.get("CXX", "")
        cxx_lookup = cxx or "clang++"
        if "clang" in cxx_lookup:
            extra_cxx_flags.append("-stdlib=libc++")
            extra_link_flags.append("-stdlib=libc++")
            cxx_path = shutil.which(cxx_lookup)
            if cxx_path:
                llvm_prefix = Path(cxx_path).resolve().parent.parent
                llvm_lib = llvm_prefix / "lib"
                libcxx = list(llvm_lib.glob("libc++*.dylib")) if llvm_lib.is_dir() else []
                if libcxx:
                    link_path_flag = f"-L{llvm_lib}"
                    link_rpath_flag = f"-Wl,-rpath,{llvm_lib}"
                    extra_cxx_flags.append(link_path_flag)
                    extra_cxx_flags.append(link_rpath_flag)
                    extra_link_flags.append(link_path_flag)
                    extra_link_flags.append(link_rpath_flag)
    cmake_args = [
        env["CMAKE"],
        "-S",
        str(redispp_root),
        "-B",
        str(build_dir),
        f'-DCMAKE_BUILD_TYPE={env["CPP_BUILD_TYPE"]}',
        f"-DREDIS_PLUS_PLUS_BUILD_SHARED={'ON' if shared else 'OFF'}",
        "-DREDIS_PLUS_PLUS_BUILD_STATIC=ON",
        "-DREDIS_PLUS_PLUS_BUILD_TEST=ON",
    ]
    if extra_cxx_flags:
        cxx_flags = " ".join(extra_cxx_flags)
        cmake_args.append(f"-DCMAKE_CXX_FLAGS={cxx_flags}")
        build_type = env.get("CPP_BUILD_TYPE")
        if build_type:
            cmake_args.append(f"-DCMAKE_CXX_FLAGS_{build_type.upper()}={cxx_flags}")
    if extra_link_flags:
        flags = " ".join(extra_link_flags)
        cmake_args.append(f"-DCMAKE_SHARED_LINKER_FLAGS={flags}")
        cmake_args.append(f"-DCMAKE_EXE_LINKER_FLAGS={flags}")
        build_type = env.get("CPP_BUILD_TYPE")
        if build_type:
            upper = build_type.upper()
            cmake_args.append(f"-DCMAKE_SHARED_LINKER_FLAGS_{upper}={flags}")
            cmake_args.append(f"-DCMAKE_EXE_LINKER_FLAGS_{upper}={flags}")
    hiredis_install = _hiredis_install_dir()
    hiredis_root = ROOT / "cpp" / "lib" / "hiredis"
    hiredis_build = hiredis_root / "build"
    hiredis_install_lib = hiredis_install / "lib"
    hiredis_lib = None
    hiredis_include = hiredis_install / "include"
    if (hiredis_include / "hiredis" / "hiredis.h").exists():
        cmake_args.append(f"-DHIREDIS_HEADER={hiredis_include}")
    for base in (hiredis_install_lib, hiredis_build):
        if hiredis_lib:
            break
        for name in (
            "libhiredis.so",
            "libhiredis.a",
            "libhiredis.dylib",
            "libhiredisd.so",
            "libhiredisd.a",
            "libhiredisd.dylib",
        ):
            candidate = base / name
            if candidate.exists():
                hiredis_lib = candidate
                break
    if hiredis_lib:
        cmake_args.append(f"-DHIREDIS_LIB={hiredis_lib}")
    hiredis_config_dir = _hiredis_config_dir(hiredis_install)
    if (hiredis_config_dir / "hiredis-config.cmake").exists():
        cmake_args.append(f"-Dhiredis_DIR={hiredis_config_dir}")
    redispp_std = env.get("REDISPP_CXX_STD") or env.get("CXX_STD") or _project_cxx_standard()
    if redispp_std:
        cmake_args.append(f"-DREDIS_PLUS_PLUS_CXX_STANDARD={redispp_std}")
    run(cmake_args, env=env)
    run([env["CMAKE"], "--build", str(build_dir), "--parallel", env["JOBS"]], env=cmake_build_env(env))


def _rebuild_redispp_shared(env: Mapping[str, str], build_dir: Path) -> None:
    _reconfigure_redispp(env, build_dir, shared=True)


def _rebuild_redispp_static_only(env: Mapping[str, str], build_dir: Path) -> None:
    _reconfigure_redispp(env, build_dir, shared=False)


def _ensure_redispp_macos_install(env: Mapping[str, str]) -> None:
    if platform.system().lower() != "darwin":
        return
    build_dir = _redispp_build_dir()
    if not build_dir.exists():
        return
    expected = _redispp_expected_dylibs(build_dir)
    dylibs = [p for p in build_dir.rglob("libredis++*.dylib") if p.is_file()]
    if not dylibs:
        _rebuild_redispp_shared(env, build_dir)
        dylibs = [p for p in build_dir.rglob("libredis++*.dylib") if p.is_file()]
        if not dylibs:
            _rebuild_redispp_static_only(env, build_dir)
            return
    if expected:
        existing = {p.name for p in dylibs}
        missing = [name for name in expected if name not in existing]
        if not missing:
            return
    base = _find_redispp_dylib(build_dir)
    if base is None:
        _rebuild_redispp_static_only(env, build_dir)
        return
    if expected:
        for name in missing:
            target = build_dir / name
            if target.exists():
                continue
            try:
                target.symlink_to(base)
            except OSError:
                try:
                    shutil.copy2(base, target)
                except OSError:
                    pass
        existing = {p.name for p in build_dir.rglob("libredis++*.dylib") if p.is_file()}
        missing = [name for name in expected if name not in existing]
        if missing:
            _rebuild_redispp_static_only(env, build_dir)


def build_redispp(env: Mapping[str, str]) -> Path:
    run_env = dict(env)
    run_env.pop("SKIP_SUBMODULES", None)
    build_submodules(
        run_env,
        strict=True,
        only={"cpp/lib/hiredis", "cpp/lib/redis-plus-plus"},
    )
    return _redispp_build_dir()


def test_redispp(env: Mapping[str, str], *, host: str, port: str, auth: str | None = None) -> None:
    build_dir = build_redispp(env)
    test_bin = _redispp_test_binary(build_dir)
    if not test_bin:
        raise SystemExit("[error] redis-plus-plus test binary not found after build")
    cmd = [str(test_bin), "-h", host, "-p", port]
    if auth:
        cmd += ["-a", auth]
    cmd_env = dict(env)
    hiredis_build = ROOT / "cpp" / "lib" / "hiredis" / "build"
    _prepend_library_path(
        cmd_env,
        [
            build_dir,
            build_dir / "lib",
            build_dir / "src",
            hiredis_build,
            hiredis_build / "lib",
        ],
    )
    run(cmd, env=cmd_env, cwd=test_bin.parent)


def configure(env: Mapping[str, str]) -> None:
    ensure_dir(CPP_BUILD_DIR)
    extra = []
    if platform.system().lower() == "windows":
        extra += ["-DENABLE_COVERAGE=OFF", "-DCOVERAGE=OFF"]
    venv_py = env.get("PY_VENV_PYTHON")
    if venv_py and Path(venv_py).exists():
        try:
            out = Path(venv_py)
            res = out.parent
        except Exception:
            res = None
        if res:
            pass
    run(
        [
            env["CMAKE"],
            "-S",
            str(CPP_SRC_DIR),
            "-B",
            str(CPP_BUILD_DIR),
            f'-DCMAKE_BUILD_TYPE={env["CPP_BUILD_TYPE"]}',
            "-DM1104_BUILD_EXTENSIONS=ON",
            "-DPYBIND11_FINDPYTHON=ON",
            *extra,
        ],
        env=env,
    )


def build(env: Mapping[str, str]) -> None:
    build_env = cmake_build_env(env)
    run([env["CMAKE"], "--build", str(CPP_BUILD_DIR), "--parallel", env["JOBS"]], env=build_env)


def test(env: Mapping[str, str], *, file_pattern: str | None, filter_expr: str | None) -> None:
    """运行标记为 unit 的 CTest 用例，即使配置中显式注册了基准也不执行它们。

    Args:
        env: 只读命令环境，提供 CTEST、JOBS 和多配置构建类型。
        file_pattern: 可选 CTest 名称正则，进一步筛选单元测试。
        filter_expr: 可选 GoogleTest 用例筛选，传入子进程的 GTEST_FILTER。
    Returns:
        无返回值；保留现有 Debug 构建检查及 CTest 失败退出语义。
    Raises:
        SystemExit: 当前构建不是要求的 Debug 类型。
        subprocess.CalledProcessError: 所选单元测试失败。
    """
    env_np = strip_proxies(env)
    cache = CPP_BUILD_DIR / "CMakeCache.txt"
    is_multi_config = False
    if cache.exists():
        for line in cache.read_text().splitlines():
            if line.startswith("CMAKE_CONFIGURATION_TYPES:STRING="):
                is_multi_config = True
            if line.startswith("CMAKE_BUILD_TYPE:STRING=") and "Debug" not in line:
                raise SystemExit(f"[error] {CPP_BUILD_DIR} 不是 Debug 构建，请先 ./dev build cpp --config Debug")
    args = [env_np["CTEST"], "--output-on-failure", "-L", "^unit$", "-j", env_np["JOBS"]]
    if is_multi_config:
        args += ["-C", env_np["CPP_BUILD_TYPE"]]
    if env_np.get("CTEST_V"):
        args.append(env_np["CTEST_V"])
    if file_pattern:
        args += ["-R", file_pattern]
    cmd_env = dict(env_np)
    if filter_expr:
        cmd_env["GTEST_FILTER"] = filter_expr
    run(args, env=cmd_env, cwd=CPP_BUILD_DIR)


def coverage(
    env: Mapping[str, str], *, file_pattern: str | None = None, filter_expr: str | None = None
) -> None:
    """只运行单元测试后，复用当前构建产物生成 C++ 覆盖率报告。

    Args:
        env: 只读命令环境，提供 CTest、gcov 及相关工具路径。
        file_pattern: 可选 CTest 名称正则。
        filter_expr: 可选 GoogleTest 用例筛选表达式。
    Returns:
        无返回值；不支持的 Windows 环境沿用既有跳过行为。
    Raises:
        subprocess.CalledProcessError: 单元测试执行失败。
    """
    import platform

    if platform.system().lower() == "windows":
        print("[info] coverage-cpp not supported on Windows (gcov/lcov unavailable); skipping")
        return
    env_np = strip_proxies(env)
    args = [env_np["CTEST"], "--output-on-failure", "-L", "^unit$"]
    if file_pattern:
        args += ["-R", file_pattern]
    cmd_env = dict(env_np)
    if filter_expr:
        cmd_env["GTEST_FILTER"] = filter_expr
    run(args, env=cmd_env, cwd=CPP_BUILD_DIR)
    gcovr_bin = shutil.which("gcovr")
    gcov_bin = env_np.get("GCOV", "gcov")
    if gcovr_bin:
        args = [
            gcovr_bin,
            "-r",
            "..",
            "--object-directory",
            ".",
            "--gcov-executable",
            gcov_bin,
            "--exclude",
            "(^|.*/)(test|bench|external|gtest|lib|thirdparty|overlay)/",
            "--exclude",
            "/usr/include/.*",
            "--exclude-directories",
            ".*/lib/.*",
            "--exclude-directories",
            ".*/thirdparty/.*",
            "--exclude-directories",
            ".*/overlay/.*",
            "--exclude-directories",
            ".*/build-(asan|tsan|ubsan|msan).*",
            "--gcov-ignore-parse-errors",
            "--merge-mode-functions=separate",
            "--txt",
            "--print-summary",
        ]
        proc = subprocess.run(
            args,
            cwd=CPP_BUILD_DIR,
            env=env_np,
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        print(proc.stdout, end="")
        if proc.returncode == 0:
            return
        print("[warn] gcovr 失败，回退使用 gcov 简单汇总")
    # fallback: per-directory gcov (verbose)
    gcov_exec = shutil.which(gcov_bin) or shutil.which("gcov")
    if not gcov_exec:
        print("[warn] 未找到 gcov，可设置 GCOV 环境变量指定可执行文件")
        return
    gcno_files = list(CPP_BUILD_DIR.rglob("*.gcno"))
    if not gcno_files:
        print("[warn] 未找到 .gcno 文件，请确认已用覆盖率编译构建（-fprofile-arcs -ftest-coverage）")
        return
    groups: dict[Path, list[str]] = {}
    for path in gcno_files:
        groups.setdefault(path.parent, []).append(path.name)
    had_err = False
    total_dirs = len(groups)
    for idx, (dir_path, names) in enumerate(groups.items(), start=1):
        print(f"[cov-fallback] ({idx}/{total_dirs}) gcov in {dir_path}")
        proc = subprocess.run(
            [gcov_exec, "-b", "-c", *names],
            cwd=dir_path,
            env=env_np,
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        print(proc.stdout, end="")
        if proc.returncode != 0:
            had_err = True
            print(f"[warn] gcov 退出码 {proc.returncode} @ {dir_path}")
    if had_err:
        print("[warn] 覆盖率生成有部分错误，请查看上方 gcov 输出")


def fmt(env: Mapping[str, str]) -> None:
    clang = shutil.which("clang-format")
    if not clang:
        raise SystemExit("[error] 未找到 clang-format")
    files = [
        str(p)
        for p in CPP_SRC_DIR.rglob("*")
        if p.suffix in {".h", ".hh", ".hpp", ".hxx", ".c", ".cc", ".cpp", ".cxx"}
        and "thirdparty" not in p.parts
        and "lib" not in p.parts
    ]
    if files:
        run([clang, "-i", *files], env=env)


def bench(env: Mapping[str, str], *, file_pattern: str | None, filter_expr: str | None) -> None:
    """构建并运行当前 CMake 配置声明的基准，复用单元测试链接的业务库。

    Args:
        env: 只读工具环境，提供 CMAKE、JOBS 及多配置生成器使用的 CPP_BUILD_TYPE。
        file_pattern: 可选程序名子串，仅选择基准目录生成的目标。
        filter_expr: 可选 Google Benchmark 名称正则。
    Returns:
        无返回值；生成既有位置的 JSON 基准结果，构建或执行失败时报告错误。
    Raises:
        SystemExit: 缺少构建目录、可用基准目标或生成的目标清单。
        subprocess.CalledProcessError: 基准程序执行失败。
    """
    env_np = strip_proxies(env)
    if not CPP_BUILD_DIR.exists():
        raise SystemExit("[info] 未发现 cpp/build，请先 ./dev build cpp")
    # 单配置构建使用缓存的真实类型，避免把 Release 产物误当成默认 Debug 配置。
    multi_config = _is_multi_config()
    config = env_np["CPP_BUILD_TYPE"]
    cache = CPP_BUILD_DIR / "CMakeCache.txt"
    if not multi_config and cache.exists():
        for line in cache.read_text().splitlines():
            if line.startswith("CMAKE_BUILD_TYPE:STRING="):
                config = line.split("=", 1)[1] or "Debug"
                break
    build_args = [
        env_np["CMAKE"], "--build", str(CPP_BUILD_DIR),
        "--target", "m1104_benchmarks", "--parallel", env_np["JOBS"],
    ]
    if multi_config:
        build_args += ["--config", config]
    try:
        run(
            build_args,
            env=env_np,
        )
    except subprocess.CalledProcessError:
        raise SystemExit("[error] C++ benchmark target is not available or failed to build")
    # 只读取当前构建图生成的清单，不执行 bin 中遗留或已被功能开关排除的程序。
    catalog = CPP_BUILD_DIR / f"m1104-benchmarks-{config}.txt"
    if not catalog.exists():
        raise SystemExit("[error] missing C++ benchmark catalog; reconfigure the build")
    binaries = [Path(line) for line in catalog.read_text().splitlines() if line.strip()]
    if not binaries:
        raise SystemExit("[error] no C++ benchmark binaries were built")
    ensure_dir(Path(CPP_BENCH_ARTIFACT_DIR) / "plots")
    for exe in binaries:
        if file_pattern and file_pattern not in exe.name:
            continue
        args = [str(exe), f"--benchmark_out={CPP_BENCH_ARTIFACT_DIR}/{exe.name}.json", "--benchmark_out_format=json"]
        if filter_expr:
            args.append(f"--benchmark_filter={filter_expr}")
        run(args, env=env_np)


def install(env: Mapping[str, str]) -> None:
    _ensure_core_library_for_install(env)
    platform_name = platform.system().lower()
    skip_redispp = platform_name in {"darwin", "windows"}
    if skip_redispp:
        install_script = CPP_BUILD_DIR / "cmake_install.cmake"
        if install_script.exists():
            try:
                if "redis-plus-plus" in install_script.read_text():
                    configure(env)
            except OSError:
                pass
    else:
        _ensure_redispp_macos_install(env)
    cmd = [env.get("SUDO", ""), env["CMAKE"], "--install", str(CPP_BUILD_DIR), "--prefix", env["PREFIX"]]
    cache = CPP_BUILD_DIR / "CMakeCache.txt"
    if cache.exists() and "CMAKE_CONFIGURATION_TYPES:STRING=" in cache.read_text():
        cmd += ["--config", env["CPP_BUILD_TYPE"]]
    run([arg for arg in cmd if arg], env=env)


def uninstall(env: Mapping[str, str]) -> None:
    manifest = CPP_BUILD_DIR / "install_manifest.txt"
    if not manifest.exists():
        raise SystemExit(f"[error] 未找到 {manifest}")
    for line in manifest.read_text().splitlines():
        if not line.strip():
            continue
        target = Path(line)
        if not target.exists():
            continue
        try:
            if target.is_dir() and not target.is_symlink():
                shutil.rmtree(target)
            else:
                target.unlink()
        except PermissionError:
            sudo = env.get("SUDO", "").strip()
            if not sudo:
                raise
            rm_args = [sudo, "rm", "-rf" if target.is_dir() and not target.is_symlink() else "-f", str(target)]
            run([arg for arg in rm_args if arg], env=env)


def clean(_env: Mapping[str, str], *, clean_submodules: bool = True) -> None:
    shutil.rmtree(CPP_BUILD_DIR, ignore_errors=True)
    if not clean_submodules:
        return
    # also clean lib/*/build
    for sub in (CPP_SRC_DIR / "lib").glob("*/build"):
        shutil.rmtree(sub, ignore_errors=True)


def vet(env: Mapping[str, str]) -> None:
    tidy = shutil.which("clang-tidy")
    if not tidy:
        raise SystemExit("[error] 未找到 clang-tidy")
    db = CPP_BUILD_DIR / "compile_commands.json"
    if not db.exists():
        raise SystemExit("[hint] 请先生成 compile_commands.json (cmake -DCMAKE_EXPORT_COMPILE_COMMANDS=ON)")
    targets = list((CPP_SRC_DIR / "test").rglob("*.cpp"))
    for chunk_start in range(0, len(targets), 50):
        chunk = targets[chunk_start : chunk_start + 50]
        run([tidy, "-p", str(CPP_BUILD_DIR), "--quiet", "--warnings-as-errors=*", *map(str, chunk)], env=env)


def guard(env: Mapping[str, str], *, mode: str | None = None) -> None:
    _ = mode
    # Simplified: rely on ctest with sanitizers configured externally.
    test(env, file_pattern=None, filter_expr=None)
