cmake_minimum_required(VERSION 3.25)
project(simple_panner VERSION 2.0.0 LANGUAGES CXX)

option(SPN_BUILD_PLUGIN "VST3 の接続部と画面をビルドする" ${WIN32})
option(SPN_SANITIZE "中核のテストにサニタイザーを付ける(g++ / clang)" OFF)
set(VST3_SDK_DIR "" CACHE PATH "VST3 SDK の置き場所")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

enable_testing()
add_subdirectory(core)
if(SPN_BUILD_PLUGIN)
  add_subdirectory(plugin)
endif()
