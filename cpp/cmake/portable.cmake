# 在任何 SDK 探测之前建立核心。完整共享库复用同一批对象。
find_package(Threads REQUIRED)
add_library(m1104_portable OBJECT
  src/cache/bloom_filter.cpp
  src/concurrency/thread/thread_pool_executor.cpp
  src/concurrency/thread/thread_util.cpp
  src/debug/timed.cpp
  src/logging/log.cpp
  src/math/random.cpp
  src/string/string_utils.cpp)
if(CMAKE_CXX_STANDARD GREATER_EQUAL 20)
  target_sources(m1104_portable PRIVATE
    src/concurrency/coroutine/coroutine_scheduler.cpp
    src/concurrency/coroutine/task.cpp)
endif()
if(NOT CMAKE_VERSION VERSION_LESS 3.12)
  target_link_libraries(m1104_portable PRIVATE Threads::Threads)
endif()
add_library(m1104_backoff OBJECT src/resilience/exponential_backoff.cpp)
set_target_properties(m1104_portable m1104_backoff PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(mental1104_core STATIC
  $<TARGET_OBJECTS:m1104_portable> $<TARGET_OBJECTS:m1104_backoff>)
set_target_properties(mental1104_core PROPERTIES EXPORT_NAME core)
add_library(mental1104::core ALIAS mental1104_core)
target_compile_features(mental1104_core PUBLIC cxx_std_17)
target_link_libraries(mental1104_core PUBLIC Threads::Threads)
target_include_directories(mental1104_core PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)

install(TARGETS mental1104_core EXPORT mental1104CoreTargets ARCHIVE DESTINATION lib)
install(EXPORT mental1104CoreTargets NAMESPACE mental1104:: DESTINATION lib/cmake/mental1104Core)
install(FILES cmake/templates/mental1104CoreConfig.cmake DESTINATION lib/cmake/mental1104Core)
foreach(module cache concurrency logging resilience std string)
  install(DIRECTORY include/mental1104/${module} DESTINATION include/mental1104
    PATTERN "boost_*" EXCLUDE PATTERN "async_simple_*" EXCLUDE)
endforeach()
install(FILES include/mental1104/debug/timed.h DESTINATION include/mental1104/debug)
install(FILES include/mental1104/math/random.h DESTINATION include/mental1104/math)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR OR M1104_ROOT_ENTRY)
  enable_testing()
  add_executable(test_core_consumer test/unit/linkage/core_consumer.cc)
  target_link_libraries(test_core_consumer PRIVATE mental1104::core)
  add_test(NAME test_core_consumer COMMAND test_core_consumer)
  set_tests_properties(test_core_consumer PROPERTIES LABELS unit)
endif()
