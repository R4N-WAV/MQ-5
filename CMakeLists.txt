cmake_minimum_required(VERSION 3.25)
project(MQ5 VERSION 0.1.0 LANGUAGES CXX)

# R4N MQ-5. The engine (mq5_math/mq5_dsp/mq5_engine) builds headless with no
# plugin SDK and no GUI dependency (R01). The VST3 target is added only when
# MQ5_BUILD_VST3=ON and a pinned SDK path is supplied (Phase 5).

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(MQ5_BUILD_LAB   "Build lab oracles, renderer and benchmarks" ON)
option(MQ5_BUILD_TESTS "Build unit tests" ON)
option(MQ5_BUILD_VST3  "Build the VST3 plug-in (requires MQ5_VST3_SDK_DIR)" OFF)
option(MQ5_SANITIZE    "Build with ASan/UBSan" OFF)

include(cmake/Warnings.cmake)

add_library(mq5_math INTERFACE)
target_include_directories(mq5_math INTERFACE src)

add_library(mq5_dsp INTERFACE)
target_link_libraries(mq5_dsp INTERFACE mq5_math)

add_library(mq5_engine STATIC src/engine/params.cpp src/engine/engine.cpp src/engine/engine_line.cpp src/engine/state.cpp)
target_link_libraries(mq5_engine PUBLIC mq5_dsp)
mq5_warnings(mq5_engine)

if(MQ5_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

if(MQ5_BUILD_LAB)
  add_library(mq5_lab INTERFACE)
  target_include_directories(mq5_lab INTERFACE lab)
  target_link_libraries(mq5_lab INTERFACE mq5_engine)
  add_executable(mq5_render lab/tools/render.cpp)
  target_link_libraries(mq5_render PRIVATE mq5_lab)
  mq5_warnings(mq5_render)
  add_executable(mq5_bench lab/tools/bench.cpp)
  target_link_libraries(mq5_bench PRIVATE mq5_lab)
  mq5_warnings(mq5_bench)
endif()

if(MQ5_BUILD_TESTS)
  enable_testing()
  file(GLOB MQ5_TEST_SOURCES CONFIGURE_DEPENDS tests/t_*.cpp)
  add_executable(mq5_unit tests/main.cpp ${MQ5_TEST_SOURCES})
  target_link_libraries(mq5_unit PRIVATE mq5_lab)
  target_include_directories(mq5_unit PRIVATE tests)
  mq5_warnings(mq5_unit)
  # One CTest entry per test-ID group so failures are reported by T-ID.
  foreach(tid T01 T02 T03 T04 T05 T06 T07 T08 T09 T10 T11 T13 P00)
    add_test(NAME ${tid} COMMAND mq5_unit --filter ${tid})
  endforeach()
endif()

if(MQ5_BUILD_VST3)
  if(NOT MQ5_VST3_SDK_DIR)
    message(FATAL_ERROR "MQ5_BUILD_VST3 requires -DMQ5_VST3_SDK_DIR=<pinned vst3sdk checkout>")
  endif()
  message(FATAL_ERROR "VST3 target is gated behind the Phase 4 engine acceptance gate (Master Prompt 3.1)")
endif()
