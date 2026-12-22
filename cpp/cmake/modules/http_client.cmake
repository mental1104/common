# HTTP 客户端独立于 Web Server。
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Threads REQUIRED)
option(M1104_HTTP_WITH_HTTPLIB "Build cpp-httplib HTTP client (requires 0.23.x and OpenSSL)" OFF)
option(M1104_HTTP_WITH_DROGON "Build Drogon HTTP client (Drogon>=1.9.14, Trantor>=1.5.29, OpenSSL, C++17)" OFF)
set(M1104_HAS_HTTP_HTTPLIB 0)
set(M1104_HAS_HTTP_DROGON 0)
set(_http_root "${PROJECT_SOURCE_DIR}")
add_library(mental1104_http SHARED "${_http_root}/src/web/http_client.cpp")
add_library(mental1104::http ALIAS mental1104_http)
target_compile_features(mental1104_http PUBLIC cxx_std_17)
# 退避实现只在对象库编译一次；独立安装 HTTP 不需要加载整个主库。
target_sources(mental1104_http PRIVATE $<TARGET_OBJECTS:m1104_backoff>)
target_link_libraries(mental1104_http PRIVATE Threads::Threads)
target_include_directories(mental1104_http PUBLIC
  $<BUILD_INTERFACE:${_http_root}/include>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/legacy>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
set_target_properties(mental1104_http PROPERTIES EXPORT_NAME http WINDOWS_EXPORT_ALL_SYMBOLS ON)
set(_http_targets mental1104_http)
if(M1104_HTTP_WITH_HTTPLIB)
  # 0.24+ 的查询串规范化需单独适配后再开放，避免破坏原始请求目标。
  # 只用现有安装的头文件，不下载或重复管理第三方 SDK。适配器独占头实现及 OpenSSL 配置。
  find_path(M1104_HTTPLIB_INCLUDE_DIR httplib.h REQUIRED)
  file(STRINGS "${M1104_HTTPLIB_INCLUDE_DIR}/httplib.h" _http_version_line
    REGEX "^#define CPPHTTPLIB_VERSION ")
  string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" _http_version "${_http_version_line}")
  if(NOT _http_version OR _http_version VERSION_LESS "0.23.0" OR NOT _http_version VERSION_LESS "0.24.0")
    message(FATAL_ERROR "cpp-httplib 0.23.x required; found ${_http_version}")
  endif()
  find_package(OpenSSL 1.1.1 REQUIRED)
  include(CheckCXXSourceCompiles)
  include(CMakePushCheckState)
  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_INCLUDES "${M1104_HTTPLIB_INCLUDE_DIR}" "${OPENSSL_INCLUDE_DIR}")
  set(CMAKE_REQUIRED_LIBRARIES OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
  set(CMAKE_REQUIRED_DEFINITIONS -DCPPHTTPLIB_OPENSSL_SUPPORT)
  check_cxx_source_compiles("#include <httplib.h>
int main() { httplib::Client c(\"https://localhost\"); c.set_max_timeout(std::chrono::milliseconds(1)); c.enable_server_hostname_verification(true); }"
    M1104_HTTPLIB_COMPATIBLE)
  cmake_pop_check_state()
  if(NOT M1104_HTTPLIB_COMPATIBLE)
    message(FATAL_ERROR "cpp-httplib 0.23.x with OpenSSL and the selected C++ standard is required")
  endif()
  set(M1104_HAS_HTTP_HTTPLIB 1)
  add_library(mental1104_http_httplib SHARED "${_http_root}/src/extensions/web/httplib_http_client.cpp")
  add_library(mental1104::http_httplib ALIAS mental1104_http_httplib)
  target_link_libraries(mental1104_http_httplib PUBLIC mental1104_http
    PRIVATE OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
  target_include_directories(mental1104_http_httplib PRIVATE "${M1104_HTTPLIB_INCLUDE_DIR}")
  target_compile_definitions(mental1104_http_httplib PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
  set_target_properties(mental1104_http_httplib PROPERTIES EXPORT_NAME http_httplib WINDOWS_EXPORT_ALL_SYMBOLS ON)
  list(APPEND _http_targets mental1104_http_httplib)
endif()
if(M1104_HTTP_WITH_DROGON)
  # 旧 Trantor 的 TLS 主机名校验不满足公共安全契约，不能仅检测 Drogon 版本。
  find_package(Trantor 1.5.29 CONFIG REQUIRED)
  find_package(Drogon 1.9.14 CONFIG REQUIRED)
  find_package(OpenSSL 1.1.1 REQUIRED)
  set(M1104_HAS_HTTP_DROGON 1)
  add_library(mental1104_http_drogon SHARED "${_http_root}/src/extensions/web/drogon_http_client.cpp")
  add_library(mental1104::http_drogon ALIAS mental1104_http_drogon)
  target_compile_features(mental1104_http_drogon PUBLIC cxx_std_17)
  target_link_libraries(mental1104_http_drogon PUBLIC mental1104_http PRIVATE Drogon::Drogon OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
  set_target_properties(mental1104_http_drogon PROPERTIES EXPORT_NAME http_drogon WINDOWS_EXPORT_ALL_SYMBOLS ON)
  list(APPEND _http_targets mental1104_http_drogon)
endif()
configure_file("${PROJECT_SOURCE_DIR}/cmake/templates/http_client_config.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/include/mental1104/web/http_client_config.h")
foreach(_target IN LISTS _http_targets)
  set_property(TARGET ${_target} PROPERTY INSTALL_RPATH_USE_LINK_PATH TRUE)
  if(APPLE)
    set_property(TARGET ${_target} PROPERTY INSTALL_RPATH "@loader_path")
  elseif(UNIX)
    set_property(TARGET ${_target} PROPERTY INSTALL_RPATH "$ORIGIN")
  endif()
endforeach()
install(TARGETS ${_http_targets} EXPORT mental1104HttpTargets
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Http
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Http
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Http)
install(FILES "${_http_root}/include/mental1104/core/resilience/exponential_backoff.h"
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/mental1104/core/resilience" COMPONENT Http)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/legacy/mental1104/resilience/exponential_backoff.h"
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/mental1104/resilience" COMPONENT Http)
# 独立 Http 安装包含公共声明及生成能力头。
install(FILES "${_http_root}/include/mental1104/web/http_client.h"
  "${CMAKE_CURRENT_BINARY_DIR}/legacy/mental1104/web/httplib_http_client.h"
  "${CMAKE_CURRENT_BINARY_DIR}/legacy/mental1104/web/drogon_http_client.h"
  "${CMAKE_CURRENT_BINARY_DIR}/include/mental1104/web/http_client_config.h"
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/mental1104/web" COMPONENT Http)
install(FILES "${_http_root}/include/mental1104/extensions/web/httplib_http_client.h"
  "${_http_root}/include/mental1104/extensions/web/drogon_http_client.h"
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/mental1104/extensions/web" COMPONENT Http)
install(EXPORT mental1104HttpTargets NAMESPACE mental1104::
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/mental1104Http" COMPONENT Http)
configure_package_config_file("${PROJECT_SOURCE_DIR}/cmake/templates/mental1104HttpConfig.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/mental1104HttpConfig.cmake"
  INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/mental1104Http")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/mental1104HttpConfig.cmake"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/mental1104Http" COMPONENT Http)

add_executable(test_http_client "${_http_root}/test/unit/web/http_client_scenarios.cc")
target_link_libraries(test_http_client PRIVATE mental1104_http gtest_main)
add_test(NAME test_http_client COMMAND test_http_client)
set_tests_properties(test_http_client PROPERTIES LABELS unit)
add_executable(test_http_client_consumer "${_http_root}/test/unit/web/http_client_consumer.cc")
target_link_libraries(test_http_client_consumer PRIVATE ${_http_targets})
set_target_properties(test_http_client_consumer PROPERTIES CXX_STANDARD ${CMAKE_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
add_test(NAME test_http_client_consumer COMMAND test_http_client_consumer)
set_tests_properties(test_http_client_consumer PROPERTIES LABELS unit)
if(M1104_HAS_HTTP_HTTPLIB OR M1104_HAS_HTTP_DROGON)
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  find_program(M1104_HTTP_OPENSSL openssl HINTS "${OPENSSL_ROOT_DIR}/bin" REQUIRED)
  add_executable(test_http_backends "${_http_root}/test/unit/web/http_backend_scenarios.cc")
  target_link_libraries(test_http_backends PRIVATE mental1104_http gtest_main)
  if(M1104_HAS_HTTP_HTTPLIB)
    target_link_libraries(test_http_backends PRIVATE mental1104_http_httplib)
  endif()
  if(M1104_HAS_HTTP_DROGON)
    target_link_libraries(test_http_backends PRIVATE mental1104_http_drogon Drogon::Drogon)
  endif()
  add_test(NAME test_http_backends COMMAND "${Python3_EXECUTABLE}"
    "${_http_root}/test/unit/web/http_test_server.py" "${M1104_HTTP_OPENSSL}" "$<TARGET_FILE:test_http_backends>")
  set_tests_properties(test_http_backends PROPERTIES TIMEOUT 60 LABELS unit)
endif()

add_test(NAME test_http_install COMMAND "${CMAKE_COMMAND}"
  "-DHTTP_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}"
  "-DHTTP_CONSUMER_SOURCE=${_http_root}/test/unit/web/http_client_consumer.cc"
  "-DHTTP_STANDARD=${CMAKE_CXX_STANDARD}"
  "-DHTTP_COMPILER=${CMAKE_CXX_COMPILER}"
  "-DHTTP_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
  "-DHTTP_GENERATOR=${CMAKE_GENERATOR}"
  "-DHTTP_CONFIG=$<CONFIG>"
  -P "${PROJECT_SOURCE_DIR}/test/unit/web/http_install.cmake")
set_tests_properties(test_http_install PROPERTIES TIMEOUT 60 LABELS unit)
