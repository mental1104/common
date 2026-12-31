enable_testing()

# 文件移动消费端使用库的实际标准，跨 TU 验证稳定声明及运行时链接，不继承 GoogleTest 的标准。
add_executable(test_move_consumer
  "${PROJECT_SOURCE_DIR}/test/unit/platform/file/move_consumer_main.cc"
  "${PROJECT_SOURCE_DIR}/test/unit/platform/file/move_consumer_peer.cc")
target_link_libraries(test_move_consumer PRIVATE mental1104)
set_target_properties(test_move_consumer PROPERTIES CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
add_test(NAME test_move_consumer COMMAND test_move_consumer)
set_tests_properties(test_move_consumer PROPERTIES LABELS unit)

option(M1104_BUILD_TESTING_ASSETS "Build reusable C++ testing-only assets" ON)
if(M1104_BUILD_TESTING_ASSETS)
  add_library(mental1104_testing_mqtt STATIC
    "${PROJECT_SOURCE_DIR}/testing/src/mqtt_peer_fixture.cpp"
  )
  target_include_directories(mental1104_testing_mqtt PUBLIC
    "${PROJECT_SOURCE_DIR}/testing/include"
    "${PROJECT_SOURCE_DIR}/include"
  )
  target_link_libraries(mental1104_testing_mqtt PUBLIC mental1104)
  set_target_properties(mental1104_testing_mqtt PROPERTIES
    CXX_STANDARD ${CMAKE_CXX_STANDARD}
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
  )
endif()

set(TEST_DIR ${CMAKE_CURRENT_SOURCE_DIR}/test/unit)
add_executable(test_callable_consumer "${TEST_DIR}/foundation/std/callable_consumer.cc")
target_link_libraries(test_callable_consumer PRIVATE mental1104)
set_target_properties(test_callable_consumer PROPERTIES
  CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
add_test(NAME test_callable_consumer COMMAND test_callable_consumer)
set_tests_properties(test_callable_consumer PROPERTIES LABELS unit)

# mDNS 查询结果类型随标准变化，消费端必须与库使用同一标准。
add_executable(test_mdns_consumer "${TEST_DIR}/platform/network/mdns_consumer.cc")
target_link_libraries(test_mdns_consumer PRIVATE mental1104)
set_target_properties(test_mdns_consumer PROPERTIES
  CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
add_test(NAME test_mdns_consumer COMMAND test_mdns_consumer)
set_tests_properties(test_mdns_consumer PROPERTIES LABELS unit)

# 函数缓存消费端不继承 GoogleTest 的更高标准要求。
add_executable(test_cache_consumer "${TEST_DIR}/core/cache/cache_consumer.cc")
target_link_libraries(test_cache_consumer PRIVATE mental1104)
set_target_properties(test_cache_consumer PROPERTIES
  CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
add_test(NAME test_cache_consumer COMMAND test_cache_consumer)
set_tests_properties(test_cache_consumer PROPERTIES LABELS unit)

# 故障注入替换全局分配器，单独执行，避免影响 GoogleTest 或其他组件。
add_executable(test_cache_exception_consumer "${TEST_DIR}/core/cache/cache_exception_consumer.cc")
target_link_libraries(test_cache_exception_consumer PRIVATE mental1104)
set_target_properties(test_cache_exception_consumer PROPERTIES
  CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
add_test(NAME test_cache_exception_consumer COMMAND test_cache_exception_consumer)
set_tests_properties(test_cache_exception_consumer PROPERTIES LABELS unit TIMEOUT 90)

# 析构重入回归使用独立看门线程，CTest 再提供进程级超时兜底。
add_executable(test_cache_reentrant_consumer "${TEST_DIR}/core/cache/cache_reentrant_consumer.cc")
target_link_libraries(test_cache_reentrant_consumer PRIVATE mental1104)
set_target_properties(test_cache_reentrant_consumer PROPERTIES
  CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
add_test(NAME test_cache_reentrant_consumer COMMAND test_cache_reentrant_consumer)
set_tests_properties(test_cache_reentrant_consumer PROPERTIES LABELS unit TIMEOUT 15)

file(GLOB_RECURSE TEST_FILES CONFIGURE_DEPENDS "${TEST_DIR}/*.cpp")
list(LENGTH TEST_FILES _TEST_COUNT)
message(STATUS "Collected ${_TEST_COUNT} unit test files under ${TEST_DIR} (recursive)")

set(M1104_SKIP_TESTS "")
if(NOT M1104_ENABLE_ENCRYPTION)
  list(APPEND M1104_SKIP_TESTS test_encryption)
endif()
if(NOT M1104_HAS_JSON)
  list(APPEND M1104_SKIP_TESTS test_json test_linkage)
endif()
if(NOT M1104_HAS_REDIS_LOCK)
  list(APPEND M1104_SKIP_TESTS test_redis_lock test_redis_singleflight)
endif()
if(NOT M1104_HAS_HIGH_PRECISION)
  list(APPEND M1104_SKIP_TESTS test_high_precision_decimal)
endif()
if(NOT M1104_HAS_BOOST_ASIO)
  list(APPEND M1104_SKIP_TESTS test_boost_mn_coroutine_pool)
endif()
if (WIN32)
  # Windows runners lack mpfr/gmp/pthread; skip unsupported tests
  list(APPEND M1104_SKIP_TESTS
    test_process_run
    test_cli_runtime
    test_high_precision_decimal
    test_boost_mn_coroutine_pool
    test_mn_coroutine_pool
    test_mn_coroutine_pool_async_simple
  )
  set(M1104_PLATFORM_LIBS "")
else()
  # 数值库由启用的高精度核心传播，不再强制所有测试链接可选 MPFR/GMP。
  set(M1104_PLATFORM_LIBS Threads::Threads)
endif()
if (DEFINED CMAKE_CXX_STANDARD AND CMAKE_CXX_STANDARD LESS 20)
  list(APPEND M1104_SKIP_TESTS
    test_async_simple_scheduler
    test_boost_mn_coroutine_pool
    test_mn_coroutine_pool
    test_mn_coroutine_pool_async_simple
  )
endif()

set(TEST_DEPS_test_redis_lock "HIREDIS;REDISPP")
set(TEST_REQUIRE_LIBS_test_redis_lock "HIREDIS;REDISPP")
set(TEST_DEPS_test_redis_singleflight "HIREDIS;REDISPP")
set(TEST_REQUIRE_LIBS_test_redis_singleflight "HIREDIS;REDISPP")

# 从单元测试目录创建可用的测试程序，业务实现只链接 mental1104，不重复列入源码。
# SRC: 测试翻译单元的绝对路径；不满足当前平台、标准或依赖时跳过注册。
function(add_optional_test SRC)
  get_filename_component(TEST_NAME "${SRC}" NAME_WE)
  message(STATUS "Consider test ${TEST_NAME} -> ${SRC}")

  list(FIND M1104_SKIP_TESTS "${TEST_NAME}" _skip_idx)
  if (NOT _skip_idx EQUAL -1)
    message(STATUS "Skip test ${TEST_NAME}: in skip list")
    return()
  endif()
  if (TEST_NAME STREQUAL "test_mqtt_fixture" AND NOT TARGET mental1104_testing_mqtt)
    message(STATUS "Skip test ${TEST_NAME}: M1104_BUILD_TESTING_ASSETS is disabled")
    return()
  endif()

  set(_hdr_var  "TEST_DEPS_${TEST_NAME}")
  set(_libs_var "TEST_REQUIRE_LIBS_${TEST_NAME}")
  set(req_headers "${${_hdr_var}}")
  set(req_libs    "${${_libs_var}}")

  set(missing "")
  foreach(dep IN LISTS req_headers req_libs)
    if (dep AND NOT HAVE_${dep})
      list(APPEND missing "${dep}")
    endif()
  endforeach()
  foreach(dep IN LISTS req_libs)
    if (dep AND NOT TARGET ${dep}::lib)
      list(APPEND missing "${dep}(lib)")
    endif()
  endforeach()
  if (missing)
    message(STATUS "Skip test ${TEST_NAME}: missing => ${missing}")
    return()
  endif()

  set(ALL_DEPS ${req_headers} ${req_libs})
  list(REMOVE_DUPLICATES ALL_DEPS)
  set(AGG_INC "")
  foreach(dep IN LISTS ALL_DEPS)
    if (dep)
      set(_incvar "${dep}_INC_DIRS")
      if (DEFINED ${_incvar})
        list(APPEND AGG_INC ${${_incvar}})
      endif()
    endif()
  endforeach()
  list(REMOVE_DUPLICATES AGG_INC)
  message(STATUS "  -> include dirs (priority): ${AGG_INC}")

  set(_extra_sources "")
  if(TEST_NAME STREQUAL "test_json")
    list(APPEND _extra_sources $<TARGET_OBJECTS:m1104_json_consumer>)
  endif()
  if (TEST_NAME STREQUAL "test_c_api_compat")
    list(APPEND _extra_sources "${TEST_DIR}/foundation/c_api/c_api_compat_c_smoke.c")
  endif()
  if(TEST_NAME STREQUAL "test_target_support")
    list(APPEND _extra_sources "${TEST_DIR}/foundation/std/environment/std_support_c_smoke.c")
  endif()
  if (TEST_NAME STREQUAL "test_linkage")
    # 第二翻译单元模拟独立调用方，检验模板与已编译核心之间的链接边界。
    add_library(m1104_linkage_consumer OBJECT "${TEST_DIR}/linkage/linkage_consumer.cc")
    target_link_libraries(m1104_linkage_consumer PRIVATE mental1104)
    set_target_properties(m1104_linkage_consumer PROPERTIES
      CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
    list(APPEND _extra_sources $<TARGET_OBJECTS:m1104_linkage_consumer>)
  endif()

  add_executable(${TEST_NAME} "${SRC}" ${_extra_sources})
  if(TEST_NAME STREQUAL "test_target_support")
    # 用 CMake 的目标信息作独立预期，避免只与探测头自己的条件比较。
    set(_expected_platform "unknown")
    if(WIN32)
      set(_expected_platform "windows")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
      set(_expected_platform "macos")
    elseif(APPLE)
      set(_expected_platform "apple")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      set(_expected_platform "linux")
    endif()
    target_compile_definitions(${TEST_NAME} PRIVATE
      M1104_TEST_EXPECTED_PLATFORM="${_expected_platform}")
  endif()
  if(TEST_NAME STREQUAL "test_linkage")
    target_compile_definitions(test_linkage PRIVATE
      M1104_EXPECTED_CXX_STANDARD=${CMAKE_CXX_STANDARD})
  endif()
  if (AGG_INC)
    target_include_directories(${TEST_NAME} BEFORE PRIVATE
      ${AGG_INC}
      ${PROJECT_SOURCE_DIR}/include
      ${THIRD_INCLUDE_DIRS}
    )
  else()
    target_include_directories(${TEST_NAME} PRIVATE
      ${PROJECT_SOURCE_DIR}/include
      ${THIRD_INCLUDE_DIRS}
    )
  endif()

  foreach(dep IN LISTS req_headers)
    if (dep AND TARGET ${dep}::headers)
      target_link_libraries(${TEST_NAME} PRIVATE ${dep}::headers)
    endif()
  endforeach()
  foreach(dep IN LISTS req_libs)
    if (dep AND TARGET ${dep}::lib)
      target_link_libraries(${TEST_NAME} PRIVATE ${dep}::lib)
    endif()
  endforeach()

  if (TARGET mental1104)
    if(TEST_NAME STREQUAL "test_build_config")
      # 模拟只拿到头文件与库路径的消费方，不能由 target 宏掩盖配置头加载失败。
      target_include_directories(test_build_config BEFORE PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/include")
      target_link_libraries(test_build_config PRIVATE "$<TARGET_LINKER_FILE:mental1104>")
      # 裸库文件路径不传播 target 的构建 RPATH；macOS dyld 仍需找到 @rpath 库。
      set_property(TARGET test_build_config PROPERTY BUILD_RPATH "$<TARGET_FILE_DIR:mental1104>")
      add_dependencies(test_build_config mental1104)
    else()
      target_link_libraries(${TEST_NAME} PRIVATE mental1104)
    endif()
  endif()
  if (TEST_NAME STREQUAL "test_mqtt_fixture")
    target_link_libraries(${TEST_NAME} PRIVATE mental1104_testing_mqtt)
  endif()

  if (HAVE_ASYNC_SIMPLE AND TARGET ASYNC_SIMPLE::headers AND NOT TEST_NAME STREQUAL "test_build_config")
    target_link_libraries(${TEST_NAME} PRIVATE ASYNC_SIMPLE::headers)
    target_compile_definitions(${TEST_NAME} PRIVATE M1104_HAS_ASYNC_SIMPLE=1)
  endif()

  target_link_libraries(${TEST_NAME} PRIVATE
    ${GTEST_LINK}
    ${M1104_PLATFORM_LIBS}
  )

  target_use_all_components(${TEST_NAME})

  add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
  set_tests_properties(${TEST_NAME} PROPERTIES LABELS "unit")
  if(WIN32 AND TEST_NAME STREQUAL "test_stacktrace")
    # 让测试进程安装的异常过滤器先处理访问冲突，避免 GoogleTest 抢先捕获 SEH。
    set_tests_properties(test_stacktrace PROPERTIES ENVIRONMENT "GTEST_CATCH_EXCEPTIONS=0")
  endif()
  message(STATUS "Added test ${TEST_NAME}")
endfunction()

if(M1104_HAS_JSON)
  # 同一份消费端源码只按库的实际标准编译一次，复用给行为测试及独立消费程序。
  # GoogleTest 提升测试驱动标准时，不能连带改变此对象库的 optional/string_view ABI。
  add_library(m1104_json_consumer OBJECT "${TEST_DIR}/extensions/json/consumer.cc")
  target_link_libraries(m1104_json_consumer PRIVATE mental1104)
  set_target_properties(m1104_json_consumer PROPERTIES
    CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
endif()

foreach(SRC ${TEST_FILES})
  add_optional_test("${SRC}")
endforeach()

# GoogleTest 可能要求 C++17；独立消费程序必须仍按实际库标准编译和链接。
add_executable(test_log_consumer "${TEST_DIR}/composition/logging/consumer.cc")
target_link_libraries(test_log_consumer PRIVATE mental1104)
set_target_properties(test_log_consumer PROPERTIES
  CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
add_test(NAME test_log_consumer COMMAND test_log_consumer)
set_tests_properties(test_log_consumer PROPERTIES LABELS "unit")

if(M1104_HAS_JSON)
  # 不链接 GoogleTest，确保最低标准也实际编译并链接 JSON 公共模板。
  add_executable(test_json_consumer
    "${TEST_DIR}/extensions/json/consumer_main.cc" $<TARGET_OBJECTS:m1104_json_consumer>)
  target_link_libraries(test_json_consumer PRIVATE mental1104)
  set_target_properties(test_json_consumer PROPERTIES
    CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
  add_test(NAME test_json_consumer COMMAND test_json_consumer)
  set_tests_properties(test_json_consumer PROPERTIES LABELS "unit")
endif()

option(BUILD_THIRD_LIBS_FROM_SOURCE "Add lib/* that contain CMakeLists.txt via add_subdirectory" OFF)
if (BUILD_THIRD_LIBS_FROM_SOURCE)
  file(GLOB _LIB_SUBS RELATIVE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/lib/*")
  foreach(_rel ${_LIB_SUBS})
    if (EXISTS "${PROJECT_SOURCE_DIR}/${_rel}/CMakeLists.txt")
      message(STATUS "add_subdirectory(${_rel})")
      add_subdirectory("${PROJECT_SOURCE_DIR}/${_rel}" "${CMAKE_BINARY_DIR}/${_rel}_build" EXCLUDE_FROM_ALL)
    else()
      message(STATUS "Skip lib (${_rel}): no CMakeLists.txt")
    endif()
  endforeach()
endif()

# 独立消费端按库的标准编译，不继承 GoogleTest 的标准。
add_executable(test_string_utils_consumer "${TEST_DIR}/core/string/string_utils_consumer.cc")
target_link_libraries(test_string_utils_consumer PRIVATE mental1104)
set_target_properties(test_string_utils_consumer PROPERTIES
  CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
add_test(NAME test_string_utils_consumer COMMAND test_string_utils_consumer)
set_tests_properties(test_string_utils_consumer PROPERTIES LABELS unit)

option(M1104_TEST_PULSAR_CONTAINER "Run an isolated local Pulsar container integration test" OFF)
if(M1104_TEST_PULSAR_CONTAINER)
  if(NOT UNIX OR NOT TARGET M1104::PulsarSDK)
    message(FATAL_ERROR "Pulsar container tests require POSIX and pulsar-client-cpp")
  endif()
  add_executable(test_pulsar_container test/unit/extensions/mq/test_pulsar_container.cc)
  target_link_libraries(test_pulsar_container PRIVATE mental1104 ${GTEST_LINK})
  add_test(NAME test_pulsar_container COMMAND test_pulsar_container)
  set_tests_properties(test_pulsar_container PROPERTIES LABELS integration RESOURCE_LOCK pulsar_6650 TIMEOUT 1200)
endif()
