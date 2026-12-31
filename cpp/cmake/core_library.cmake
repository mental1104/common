m1104_install_layers(platform extensions)
install(DIRECTORY include/mental1104/web DESTINATION include/mental1104)

# 显式登记主库实现，独立模块和共享对象由各自的构建目标管理。
add_library(mental1104 SHARED
  src/platform/c_api/c_api_raii.cpp
  $<TARGET_OBJECTS:m1104_portable>
  $<TARGET_OBJECTS:m1104_backoff>
  src/platform/file/move.cpp
  src/platform/network/epoll_server.cpp
  src/platform/network/mdns.cpp
  src/platform/os/filesystem.cpp
  src/platform/os/move.cpp
  src/platform/os/operating_system.cpp
)
target_compile_features(mental1104 PUBLIC cxx_std_17)
if(CMAKE_CXX_STANDARD GREATER_EQUAL 20 AND HAVE_ASYNC_SIMPLE AND TARGET ASYNC_SIMPLE::headers)
  target_sources(mental1104 PRIVATE src/extensions/concurrency/coroutine/async_simple_scheduler.cpp)
endif()

if(WIN32)
  target_sources(mental1104 PRIVATE src/platform/os/windows/filesystem.cpp src/platform/os/windows/move.cpp)
else()
  target_sources(mental1104 PRIVATE src/platform/os/posix/filesystem.cpp src/platform/os/posix/move.cpp)
  if(APPLE)
    target_sources(mental1104 PRIVATE src/platform/os/macos/filesystem.cpp)
  else()
    target_sources(mental1104 PRIVATE src/platform/os/linux/filesystem.cpp)
  endif()
endif()

option(M1104_ENABLE_ENCRYPTION "Build AES encryption using OpenSSL Crypto" OFF)
if(M1104_ENABLE_ENCRYPTION)
  find_package(OpenSSL REQUIRED)
  target_sources(mental1104 PRIVATE src/extensions/crypto/encryption.cpp)
  target_link_libraries(mental1104 PRIVATE OpenSSL::Crypto)
endif()

# 实现迁入共享库后仍按能力检查依赖，避免原来的可选头文件变成基础库的硬依赖。
option(M1104_ENABLE_JSON "Build the JSON runtime when dependencies are available" ON)
option(M1104_ENABLE_REDIS_LOCK "Build Redis lock runtime when client libraries are available" ON)
option(M1104_ENABLE_HIGH_PRECISION "Build MPFR calculators when dependencies are available" ON)
option(M1104_ENABLE_BOOST_ASIO "Build the Boost.Asio executor when headers are available" ON)
find_path(M1104_BOOST_INCLUDE_DIR boost/asio/thread_pool.hpp
  PATHS "${PROJECT_SOURCE_DIR}/lib/boost" "${PROJECT_SOURCE_DIR}/lib/boost/include"
    "${PROJECT_SOURCE_DIR}/lib/boost/libs/asio/include")
find_library(M1104_MPFR_LIBRARY NAMES mpfr)
find_library(M1104_GMP_LIBRARY NAMES gmp)
find_path(M1104_MPFR_INCLUDE_DIR mpfr.h)
find_path(M1104_MULTIPRECISION_INCLUDE_DIR boost/multiprecision/mpfr.hpp
  PATHS "${PROJECT_SOURCE_DIR}/lib/boost" "${PROJECT_SOURCE_DIR}/lib/boost/include"
    "${PROJECT_SOURCE_DIR}/lib/boost/libs/multiprecision/include")

# 某些 Boost.Math 版本要求 C++14；按当前标准试编译，不能让可选算法抬高基础库标准。
set(_m1104_numeric_compatible FALSE)
if(M1104_ENABLE_HIGH_PRECISION AND NOT WIN32 AND M1104_MPFR_LIBRARY AND M1104_GMP_LIBRARY
    AND M1104_MPFR_INCLUDE_DIR AND M1104_MULTIPRECISION_INCLUDE_DIR)
  include(CheckCXXSourceCompiles)
  include(CMakePushCheckState)
  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_INCLUDES ${THIRD_INCLUDE_DIRS} "${M1104_MULTIPRECISION_INCLUDE_DIR}" "${M1104_MPFR_INCLUDE_DIR}")
  set(CMAKE_REQUIRED_LIBRARIES "${M1104_MPFR_LIBRARY}" "${M1104_GMP_LIBRARY}")
  check_cxx_source_compiles("#include <boost/multiprecision/mpfr.hpp>
int main() { boost::multiprecision::mpfr_float value(1); return value == 1 ? 0 : 1; }"
    M1104_MPFR_COMPATIBLE_CXX${CMAKE_CXX_STANDARD})
  set(_m1104_numeric_compatible "${M1104_MPFR_COMPATIBLE_CXX${CMAKE_CXX_STANDARD}}")
  cmake_pop_check_state()
endif()

include("${PROJECT_SOURCE_DIR}/cmake/modules/json.cmake")
if(M1104_HAS_JSON_NLOHMANN OR M1104_HAS_JSON_RAPIDJSON OR M1104_HAS_JSON_CJSON)
  target_sources(mental1104 PRIVATE src/extensions/container/cli_runtime.cpp)
endif()
set(M1104_HAS_REDIS_LOCK FALSE)
if(M1104_ENABLE_REDIS_LOCK AND TARGET HIREDIS::lib AND TARGET REDISPP::lib)
  set(M1104_HAS_REDIS_LOCK TRUE)
  target_sources(mental1104 PRIVATE src/extensions/redis/redis_lock.cpp)
endif()
set(M1104_HAS_HIGH_PRECISION ${_m1104_numeric_compatible})
if(M1104_HAS_HIGH_PRECISION)
  target_sources(mental1104 PRIVATE src/extensions/math/high_precision_decimal.cpp)
endif()
set(M1104_HAS_BOOST_ASIO FALSE)
if(M1104_ENABLE_BOOST_ASIO AND M1104_BOOST_INCLUDE_DIR)
  set(M1104_HAS_BOOST_ASIO TRUE)
  target_sources(mental1104 PRIVATE src/extensions/concurrency/thread/boost_asio_executor.cpp)
endif()
target_include_directories(mental1104 PUBLIC
  ${CMAKE_CURRENT_BINARY_DIR}/legacy
  ${PROJECT_SOURCE_DIR}/include
  PRIVATE ${PROJECT_SOURCE_DIR}/src
)
find_package(Threads REQUIRED)
target_link_libraries(mental1104 PUBLIC Threads::Threads)
if(M1104_HAS_REDIS_LOCK)
  # 公开头与实现必须采用相同 redis++ 标准配置，链接库则属于运行时实现依赖。
  target_link_libraries(mental1104 PUBLIC REDISPP::headers HIREDIS::headers
    PRIVATE REDISPP::lib HIREDIS::lib)
endif()
if(M1104_HAS_HIGH_PRECISION)
  target_include_directories(mental1104 PUBLIC "${M1104_MPFR_INCLUDE_DIR}" "${M1104_MULTIPRECISION_INCLUDE_DIR}")
  # 公共 high_precision 返回类型的析构也可能在消费端调用 MPFR/GMP。
  target_link_libraries(mental1104 PUBLIC "${M1104_MPFR_LIBRARY}" "${M1104_GMP_LIBRARY}")
endif()
if(M1104_HAS_BOOST_ASIO)
  target_include_directories(mental1104 PUBLIC "${M1104_BOOST_INCLUDE_DIR}")
endif()
if(M1104_HAS_BOOST_ASIO OR M1104_HAS_HIGH_PRECISION)
  # 稀疏 Boost 由多个真实 include 根组成，不能安装根目录中不存在的聚合头树。
  # 同时向 target 消费端传播这些根，避免静默改用开发机的另一版 Boost。
  file(GLOB _m1104_boost_header_roots "${PROJECT_SOURCE_DIR}/lib/boost/libs/*/include/boost")
  foreach(_header_root IN LISTS _m1104_boost_header_roots)
    get_filename_component(_include_root "${_header_root}" DIRECTORY)
    target_include_directories(mental1104 PUBLIC "${_include_root}")
    install(DIRECTORY "${_header_root}/" DESTINATION include/boost)
  endforeach()
endif()
foreach(_capability JSON JSON_CJSON JSON_RAPIDJSON JSON_NLOHMANN REDIS_LOCK HIGH_PRECISION BOOST_ASIO)
  target_compile_definitions(mental1104 PUBLIC
    M1104_HAS_${_capability}=$<BOOL:${M1104_HAS_${_capability}}>)
  message(STATUS "Compiled ${_capability} runtime: ${M1104_HAS_${_capability}}")
endforeach()
set_target_properties(mental1104 PROPERTIES
  CXX_STANDARD ${CMAKE_CXX_STANDARD}
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
  OUTPUT_NAME "mental1104"
)
if (WIN32)
  # Auto-export all symbols so an import library is produced without annotating each API.
  set_target_properties(mental1104 PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()
if (HAVE_ASYNC_SIMPLE AND TARGET ASYNC_SIMPLE::headers)
  target_link_libraries(mental1104 PUBLIC ASYNC_SIMPLE::headers)
  target_compile_definitions(mental1104 PUBLIC M1104_HAS_ASYNC_SIMPLE=1)
  # 安装消费端需要完整的公共基类头，不能只继承构建目录中的 include 路径。
  install(DIRECTORY "${PROJECT_SOURCE_DIR}/lib/async_simple/async_simple"
    DESTINATION include FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp")
endif()
set(M1104_BUILD_HAS_ASYNC_SIMPLE ${HAVE_ASYNC_SIMPLE})
configure_file("${PROJECT_SOURCE_DIR}/cmake/templates/build_config.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/include/mental1104/build_config.h" @ONLY)
target_include_directories(mental1104 BEFORE PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/include")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/include/mental1104/build_config.h"
  DESTINATION include/mental1104)
if (WIN32)
  target_link_libraries(mental1104 PRIVATE Dbghelp)
elseif (UNIX AND NOT APPLE)
  target_link_libraries(mental1104 PRIVATE dl)
endif()
install(TARGETS mental1104
  ARCHIVE DESTINATION lib
  LIBRARY DESTINATION lib
  RUNTIME DESTINATION bin
)
