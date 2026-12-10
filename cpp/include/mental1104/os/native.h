#ifndef MENTAL1104_OS_NATIVE_H
#define MENTAL1104_OS_NATIVE_H
#include "mental1104/std/environment/platform_support.h"
#if M1104_OS_WINDOWS
#include "mental1104/os/windows/operating_system.h"
#elif M1104_OS_LINUX
#include "mental1104/os/linux/operating_system.h"
#elif M1104_OS_MACOS
#include "mental1104/os/macos/operating_system.h"
#else
#error Unsupported operating system for mental1104 OS services
#endif

namespace mental1104 {
namespace os {
/// 编译目标唯一的具体系统类型；平台选择集中在此，上层不检查平台宏。
#if M1104_OS_WINDOWS
using NativeOperatingSystem = WindowsOperatingSystem;
#elif M1104_OS_LINUX
using NativeOperatingSystem = LinuxOperatingSystem;
#else
using NativeOperatingSystem = MacOSOperatingSystem;
#endif
/// 借用本机无状态实例，生命周期覆盖程序运行；不允许调用方销毁或修改实例。
const NativeOperatingSystem& current() noexcept;
}  // namespace os
}  // namespace mental1104
#endif
