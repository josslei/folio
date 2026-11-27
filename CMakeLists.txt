cmake_minimum_required(VERSION 3.20)

project(Folio VERSION 0.1.0 LANGUAGES C CXX)

include(CTest)

add_subdirectory(thirdparty/libsodium-cmake)

# Immer v0.9.1: persistent Catalog containers (Backend only).
set(immer_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(immer_BUILD_PERSIST_TESTS OFF CACHE BOOL "" FORCE)
set(immer_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(immer_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(immer_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
add_subdirectory(thirdparty/immer EXCLUDE_FROM_ALL)
# Treat upstream headers as system headers: Immer contains GCC-only diagnostic
# pragmas that Clang does not recognize. Keep Folio's own warnings enabled.
get_target_property(folio_immer_includes immer INTERFACE_INCLUDE_DIRECTORIES)
set_property(TARGET immer APPEND PROPERTY INTERFACE_SYSTEM_INCLUDE_DIRECTORIES
  "${folio_immer_includes}")

add_subdirectory(thirdparty/tomlplusplus EXCLUDE_FROM_ALL)

set(MSGPACK_USE_BOOST OFF CACHE BOOL "" FORCE)
set(MSGPACK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(MSGPACK_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(MSGPACK_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(thirdparty/msgpack-cxx EXCLUDE_FROM_ALL)

set(UUID_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(UUID_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(UUID_USING_CXX20_SPAN ON CACHE BOOL "" FORCE)
# The pinned stduuid declares CMake 3.7 compatibility. Apply modern policies
# locally without editing the submodule or suppressing deprecation warnings.
function(folio_add_stduuid)
  if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.0 AND
     (NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM OR
      CMAKE_POLICY_VERSION_MINIMUM VERSION_LESS 3.10))
    set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
  endif()
  add_subdirectory(thirdparty/uuidv4 EXCLUDE_FROM_ALL)
endfunction()
folio_add_stduuid()

set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(thirdparty/ftxui EXCLUDE_FROM_ALL)

set(CLI11_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CLI11_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CLI11_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(CLI11_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(thirdparty/cli11 EXCLUDE_FROM_ALL)

set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_BENCH OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)
if(WIN32)
  set(SPDLOG_WCHAR_FILENAMES ON CACHE BOOL "" FORCE)
endif()
add_subdirectory(thirdparty/spdlog EXCLUDE_FROM_ALL)

# Phase 4.1a uses native desktop process and ownership APIs only.
if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Darwin|Windows)$")
  message(FATAL_ERROR "Folio Application process support requires Linux, macOS, or Windows")
endif()

find_package(Threads REQUIRED)

# cmark 0.31.2, BSD-2-Clause/MIT components; exact release commit and archive hash.
# Markdown recognition remains private to Folio's semantic content adapter.
include(FetchContent)
function(folio_add_cmark)
  if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
  endif()
  set(BUILD_TESTING OFF)
  set(BUILD_SHARED_LIBS OFF)
  FetchContent_Declare(cmark
    URL https://codeload.github.com/commonmark/cmark/tar.gz/eec0eeba6d31189fd828314576494566d539b1e3
    URL_HASH SHA256=8aa5b3f8f4ceea72ff11e9383f06097026e5201756c9297f90d41423b0c7fea6
  )
  FetchContent_MakeAvailable(cmark)
endfunction()
folio_add_cmark()

add_subdirectory(lib)
add_subdirectory(server)
add_subdirectory(app)

if(BUILD_TESTING)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  add_subdirectory(thirdparty/googletest EXCLUDE_FROM_ALL)
  add_subdirectory(tests)
endif()
