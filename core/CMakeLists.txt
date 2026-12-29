# 音の中核。VST3 SDK にも Windows にも依存しない
file(GLOB PANNER_CORE_SOURCES CONFIGURE_DEPENDS src/*.cpp include/*.h)
file(GLOB PANNER_CORE_TESTS CONFIGURE_DEPENDS tests/*.cpp tests/*.h)

add_library(panner_core STATIC ${PANNER_CORE_SOURCES})
set_target_properties(panner_core PROPERTIES LINKER_LANGUAGE CXX)
target_include_directories(panner_core PUBLIC include)

add_executable(panner_core_tests ${PANNER_CORE_TESTS})
target_link_libraries(panner_core_tests PRIVATE panner_core GTest::gtest_main)
gtest_discover_tests(panner_core_tests DISCOVERY_MODE PRE_TEST)

foreach(t panner_core panner_core_tests)
  if(MSVC)
    target_compile_options(${t} PRIVATE /W4 /WX /utf-8)
  else()
    target_compile_options(${t} PRIVATE -Wall -Wextra -Werror)
    if(PANNER_SANITIZE)
      target_compile_options(${t} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all)
      target_link_options(${t} PRIVATE -fsanitize=address,undefined)
    endif()
  endif()
endforeach()
