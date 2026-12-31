cmake_minimum_required(VERSION 3.10) # 3.10 对齐 Ubuntu 18.04 默认 CMake，便于兼容老环境；但后文用到的 CONFIGURE_DEPENDS (需更高版本，如 ≥3.12) 和 cxx_std_20 等特性实际需要更新版 CMake
project(mental1104) # 定义项目名/语言作用域，初始化诸如 ${PROJECT_SOURCE_DIR}、${PROJECT_BINARY_DIR} 等变量供后续使用

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake") 
# list(APPEND <list> <元素...>) 语法：向变量 CMAKE_MODULE_PATH 末尾追加当前 CMakeLists 所在目录下的 cmake 子目录，便于 include 自定义 *.cmake；
# CMAKE_MODULE_PATH 初值通常为空（内建变量），但可能已被工具链文件/上层项目预设

include(cmake/project_settings.cmake)
include(cmake/portable.cmake)
# 首次配置时保留已有的显式模块请求。之后以总开关为准，避免旧缓存重新启用扩展。
set(_m1104_extensions_default OFF)
if(M1104_ENABLE_WEB OR M1104_HTTP_WITH_HTTPLIB OR M1104_HTTP_WITH_DROGON
    OR M1104_ENABLE_ENCRYPTION OR M1104_ENABLE_BOOST_ASIO OR M1104_ENABLE_JSON
    OR M1104_ENABLE_REDIS_LOCK OR M1104_ENABLE_HIGH_PRECISION OR M1104_ENABLE_MQTT
    OR M1104_ENABLE_KAFKA OR M1104_ENABLE_PULSAR OR M1104_TEST_PULSAR_CONTAINER OR M1104_REGISTER_BENCHMARK_TESTS)
  set(_m1104_extensions_default ON)
endif()
option(M1104_BUILD_EXTENSIONS "Build platform and SDK modules and their development tests" ${_m1104_extensions_default})
if(NOT M1104_BUILD_EXTENSIONS)
  if(M1104_TEST_PULSAR_CONTAINER)
    message(FATAL_ERROR "Enable M1104_BUILD_EXTENSIONS for the Pulsar container test")
  endif()
  return()
endif()
include(cmake/bootstrap.cmake)
include(cmake/deps.cmake)
include(cmake/core_library.cmake)
include(cmake/modules/mq.cmake)
include(cmake/modules/mqtt.cmake)
include(cmake/modules/stacktrace.cmake)
include(cmake/modules/http_client.cmake)
include(cmake/testing/testing.cmake)
include(cmake/testing/benchmarks.cmake)
include(cmake/testing/coverage.cmake)

# Web 目标在现有构建目录组织，主库默认保留原有依赖与兼容范围。
option(M1104_ENABLE_WEB "Build the independent C++17 web module" OFF)
if(M1104_ENABLE_WEB)
  include(cmake/modules/web.cmake)
endif()
