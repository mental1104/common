# 在任何 SDK 探测之前建立核心。完整共享库复用同一批对象。
find_package(Threads REQUIRED)
add_library(m1104_portable OBJECT
  src/composition/container/environment.cpp
  src/composition/cache/bloom_filter.cpp
  src/composition/concurrency/thread/thread_pool_executor.cpp
  src/core/concurrency/thread/thread_util.cpp
  src/core/debug/timed.cpp
  src/composition/logging/log.cpp
  src/core/math/random.cpp
  src/core/string/string_utils.cpp)
if(CMAKE_CXX_STANDARD GREATER_EQUAL 20)
  target_sources(m1104_portable PRIVATE
    src/composition/concurrency/coroutine/coroutine_scheduler.cpp
    src/core/concurrency/coroutine/task.cpp)
endif()
if(NOT CMAKE_VERSION VERSION_LESS 3.12)
  target_link_libraries(m1104_portable PRIVATE Threads::Threads)
endif()
add_library(m1104_backoff OBJECT src/core/resilience/exponential_backoff.cpp)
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
# 旧路径只在构建树和安装树中转发，源码只维护分层后的声明。
function(m1104_install_layers)
  foreach(layer IN LISTS ARGN)
    set(root "${PROJECT_SOURCE_DIR}/include/mental1104/${layer}")
    install(DIRECTORY "${root}" DESTINATION include/mental1104)
    file(GLOB_RECURSE headers RELATIVE "${root}" "${root}/*.h")
    foreach(header IN LISTS headers)
      get_filename_component(folder "${header}" DIRECTORY)
      set(legacy "${CMAKE_CURRENT_BINARY_DIR}/legacy/mental1104/${header}")
      configure_file("${PROJECT_SOURCE_DIR}/cmake/templates/legacy_header.h.in" "${legacy}" @ONLY)
      install(FILES "${legacy}" DESTINATION "include/mental1104/${folder}")
    endforeach()
  endforeach()
endfunction()
m1104_install_layers(foundation core composition)
target_include_directories(mental1104_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/legacy>)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR OR M1104_ROOT_ENTRY)
  enable_testing()
  add_executable(test_core_consumer test/unit/linkage/core_consumer.cc)
  target_link_libraries(test_core_consumer PRIVATE mental1104::core)
  add_test(NAME test_core_consumer COMMAND test_core_consumer)
  add_test(NAME test_dependency_layers
    COMMAND "${CMAKE_COMMAND}" -P "${PROJECT_SOURCE_DIR}/cmake/testing/check_layers.cmake")
  set_tests_properties(test_core_consumer test_dependency_layers PROPERTIES LABELS unit)
endif()
