cmake_minimum_required(VERSION 3.25)
project(SimplePanner VERSION 1.0.0 LANGUAGES CXX)

option(PANNER_BUILD_PLUGIN "VST3 の接続部と画面をビルドする" ${WIN32})
option(PANNER_SANITIZE "中核のテストにサニタイザーを付ける(g++ / clang)" OFF)
set(VST3_SDK_DIR "" CACHE PATH "VST3 SDK の置き場所")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# 利用者に VC++ 再頒布パッケージを求めない
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

enable_testing()
include(GoogleTest)
include(FetchContent)
FetchContent_Declare(googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz
  URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_subdirectory(core)
if(PANNER_BUILD_PLUGIN)
  add_subdirectory(plugin)
endif()
