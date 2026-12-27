# AndroidSdkInstaller core: resolve, download, verify and extract Android SDK/NDK packages from Google's manifest.
# Standalone: cmake -S src_AndroidSdkInstaller -B build && cmake --build build
cmake_minimum_required(VERSION 3.22)
project(android_sdk_installer VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The only optional dependency: libcurl, for the HTTPS transport (CurlHttp). Without it the core still builds and a
# host supplies its own sdk::Http.
option(SDK_WITH_CURL "Build the libcurl transport when libcurl is available" ON)
if(SDK_WITH_CURL)
  find_package(CURL QUIET)
endif()

# src_ArchiveEngine (submodule): only its util module, for arc::Sha1 (SHA-NI / ARMv8 crypto at run time).
set(ARC_BUILD_ARCHIVE OFF)
set(ARC_BUILD_FS OFF)
set(ARC_BUILD_NET OFF)
set(ARC_BUILD_TAG OFF)
add_subdirectory(src_ArchiveEngine)

add_library(android_sdk_core STATIC
  src/util.cc src/xml.cc src/manifest.cc src/resolve.cc src/download.cc src/install.cc src/plan.cc
  src/curl_http.cc)
add_library(android_sdk::core ALIAS android_sdk_core)
target_include_directories(android_sdk_core PUBLIC include)
target_link_libraries(android_sdk_core PUBLIC arc_util)
if(CURL_FOUND)
  target_compile_definitions(android_sdk_core PUBLIC SDK_HAVE_CURL=1)
  target_link_libraries(android_sdk_core PUBLIC CURL::libcurl)
else()
  message(STATUS "android_sdk_core: libcurl not found, CurlHttp disabled (make_curl_http() returns nullptr)")
endif()
if(MSVC)
  target_compile_options(android_sdk_core PRIVATE /W4)
else()
  target_compile_options(android_sdk_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
