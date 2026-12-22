/*
 * @Date: 2025-12-07 19:45:11
 * @Author: mental1104 mental1104@gmail.com
 * @LastEditors: mental1104 mental1104@gmail.com
 * @LastEditTime: 2026-01-13 11:24:25
 */
// WALKTHROUGH: done
#ifndef MENTAL1104_STD_COMPILER_SUPPORT_H
#define MENTAL1104_STD_COMPILER_SUPPORT_H

/// @file
/// C++ 版本、头文件可用性与生成构建配置；字符串类型由 string_view_support.h 提供。

// Normalize the C++ version macro:
// - MSVC sets __cplusplus inconsistently; _MSVC_LANG is the reliable one there.
#if defined(_MSVC_LANG) && _MSVC_LANG > __cplusplus
#define M1104_CPLUSPLUS _MSVC_LANG
#else
#define M1104_CPLUSPLUS __cplusplus
#endif

// Version constants (C++26 is a placeholder until standardized)
#define M1104_CXX98 199711L
#define M1104_CXX11 201103L
#define M1104_CXX14 201402L
#define M1104_CXX17 201703L
#define M1104_CXX20 202002L
#define M1104_CXX23 202302L
#define M1104_CXX26 202600L // placeholder; update when the standard finalizes

// 表示当前语言标准至少达到该版本；使用 #if，而非只检查是否定义的 #ifdef。
// 三元表达式保持原有 int 类型的 0/1，整体括号保证参与外部运算时的优先级。
#define M1104_HAS_CXX11 ((M1104_CPLUSPLUS >= M1104_CXX11) ? 1 : 0)
#define M1104_HAS_CXX14 ((M1104_CPLUSPLUS >= M1104_CXX14) ? 1 : 0)
#define M1104_HAS_CXX17 ((M1104_CPLUSPLUS >= M1104_CXX17) ? 1 : 0)
#define M1104_HAS_CXX20 ((M1104_CPLUSPLUS >= M1104_CXX20) ? 1 : 0)
#define M1104_HAS_CXX23 ((M1104_CPLUSPLUS >= M1104_CXX23) ? 1 : 0)
#define M1104_HAS_CXX26 ((M1104_CPLUSPLUS >= M1104_CXX26) ? 1 : 0)

#if !M1104_HAS_CXX17
#error "mental1104 requires C++17 or newer"
#endif

// __has_include wrapper: returns 1 when the header is reachable via the normal
// include search path.
#if defined(__has_include)
#define M1104_HAS_INCLUDE(header) __has_include(header)
#else
#define M1104_HAS_INCLUDE(header) 0
#endif

// 源码独立头文件仍可使用；正常 target 或安装消费优先读取库生成的可选能力配置。
#if M1104_HAS_INCLUDE("mental1104/build_config.h")
#include <mental1104/build_config.h>
#endif

#endif // MENTAL1104_STD_COMPILER_SUPPORT_H
