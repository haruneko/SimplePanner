if(NOT EXISTS "${VST3_SDK_DIR}/CMakeLists.txt")
  message(FATAL_ERROR "VST3_SDK_DIR に SDK の場所を渡す(tools/fetch-sdk.sh で取得)")
endif()

set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VSTGUI_SUPPORT ON CACHE BOOL "" FORCE)
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
set(SMTG_USE_STATIC_CRT ON CACHE BOOL "" FORCE)
# ビルド環境にある別の expat を VSTGUI が拾わないよう、同梱のものに固定する
set(CMAKE_DISABLE_FIND_PACKAGE_EXPAT ON)
# 既定は VST のロゴ。使用規定の対象なので自前のものにする
set(SMTG_PACKAGE_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resource/plugin.ico")
# SYSTEM: 自前のコードだけを /W4 /WX にし、SDK のヘッダーの警告は出さない
add_subdirectory("${VST3_SDK_DIR}" vst3sdk SYSTEM)
smtg_enable_vst3_sdk()

# プラグイン本体とテストで同じものを使う
file(GLOB PANNER_PLUGIN_SOURCES CONFIGURE_DEPENDS *.h *.cpp)
list(FILTER PANNER_PLUGIN_SOURCES EXCLUDE REGEX "pluginfactory\\.cpp$")
add_library(panner_plugin STATIC ${PANNER_PLUGIN_SOURCES})
target_include_directories(panner_plugin PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(panner_plugin PUBLIC panner_core sdk vstgui_support)

smtg_add_vst3plugin(SimplePanner pluginfactory.cpp)
target_link_libraries(SimplePanner PRIVATE panner_plugin)
target_compile_definitions(SimplePanner PRIVATE PANNER_VERSION="${PROJECT_VERSION}")
# リンクされたものの一覧。THIRD-PARTY-NOTICES.txt と照らすのに使う
target_link_options(SimplePanner PRIVATE "/MAP:$<TARGET_FILE_DIR:panner_plugin>/SimplePanner.map")

file(GLOB PANNER_PLUGIN_TESTS CONFIGURE_DEPENDS tests/*.cpp tests/*.h)
add_executable(panner_plugin_tests ${PANNER_PLUGIN_TESTS}
  "${VST3_SDK_DIR}/public.sdk/source/common/memorystream.cpp"
  "${VST3_SDK_DIR}/public.sdk/source/vst/hosting/module_win32.cpp")
target_link_libraries(panner_plugin_tests PRIVATE panner_plugin sdk_hosting GTest::gtest)
get_target_property(bundle SimplePanner SMTG_PLUGIN_PACKAGE_PATH)
target_compile_definitions(panner_plugin_tests PRIVATE
  PANNER_BUNDLE="${bundle}" PANNER_VERSION="${PROJECT_VERSION}")
# できあがったバンドルも読み込んで試す
add_dependencies(panner_plugin_tests SimplePanner)
add_test(NAME plugin COMMAND panner_plugin_tests)

foreach(t panner_plugin SimplePanner panner_plugin_tests)
  target_compile_options(${t} PRIVATE /W4 /WX /utf-8)
endforeach()
# テストに直接入れた SDK の .cpp は、自前の警告設定の対象外
set_source_files_properties(
  "${VST3_SDK_DIR}/public.sdk/source/common/memorystream.cpp"
  "${VST3_SDK_DIR}/public.sdk/source/vst/hosting/module_win32.cpp"
  PROPERTIES COMPILE_OPTIONS "/W0;/WX-")
