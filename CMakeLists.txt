cmake_minimum_required(VERSION 3.25)
# Release version: the VERSION file is the single source (e.g. 0.2.0-beta.1). CMake takes its numeric part;
# the full string reaches the plug-in, the Windows version resource and the installer (src/vst3/mq5_version.h.in).
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" MQ5_VERSION_FULL LIMIT_COUNT 1)
string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" MQ5_VERSION_NUM "${MQ5_VERSION_FULL}")
project(MQ5 VERSION ${MQ5_VERSION_NUM} LANGUAGES CXX)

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

add_library(mq5_engine STATIC src/engine/params.cpp src/engine/param_text.cpp src/engine/engine.cpp src/engine/engine_line.cpp src/engine/state.cpp)
target_link_libraries(mq5_engine PUBLIC mq5_dsp)
mq5_warnings(mq5_engine)

# mq5_view core: analyzer DSP and display curves (GUI toolkit independent; the Win32/Direct2D shell is Phase 6 on Windows)
add_library(mq5_view STATIC src/view/analyzer.cpp src/view/response.cpp)
target_link_libraries(mq5_view PUBLIC mq5_engine)
mq5_warnings(mq5_view)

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
  add_executable(mq5_sine_tests lab/tools/sine_tests.cpp)
  target_link_libraries(mq5_sine_tests PRIVATE mq5_lab)
  mq5_warnings(mq5_sine_tests)
  add_executable(mq5_bench lab/tools/bench.cpp)
  target_link_libraries(mq5_bench PRIVATE mq5_lab)
  mq5_warnings(mq5_bench)
endif()

if(MQ5_BUILD_TESTS)
  enable_testing()
  file(GLOB MQ5_TEST_SOURCES CONFIGURE_DEPENDS tests/t_*.cpp)
  add_executable(mq5_unit tests/main.cpp ${MQ5_TEST_SOURCES})
  target_link_libraries(mq5_unit PRIVATE mq5_lab mq5_view)
  target_include_directories(mq5_unit PRIVATE tests)
  target_compile_definitions(mq5_unit PRIVATE MQ5_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  mq5_warnings(mq5_unit)
  # One CTest entry per test-ID group so failures are reported by T-ID.
  foreach(tid T01 T02 T03 T04 T05 T06 T07 T08 T09 T10 T11 T12 T13 T14 T15 P00 EQ1 EQ2 EQ3 S2P S2C ST6)
    add_test(NAME ${tid} COMMAND mq5_unit --filter ${tid})
  endforeach()
endif()

if(MQ5_BUILD_VST3)
  # Phase 5: native VST3 wrapper around the verified engine. The SDK is pinned externally
  # (docs/DEPENDENCIES.md) and is not vendored in this repository.
  if(NOT MQ5_VST3_SDK_DIR)
    message(FATAL_ERROR "MQ5_BUILD_VST3 requires -DMQ5_VST3_SDK_DIR=<pinned vst3sdk checkout>")
  endif()
  set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
  set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)  # editorhost/audiohost not needed
  set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)             # never touch an installed plug-in
  set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)              # run explicitly (logged) instead
  # Own folder icon: never ship the SDK's default Steinberg logo in an R4N bundle.
  set(SMTG_PACKAGE_ICON_PATH ${CMAKE_CURRENT_SOURCE_DIR}/resource/mq5.ico)
  if(CMAKE_CROSSCOMPILING AND WIN32)
    # Cross test builds cannot run Windows post-build tools (attrib, moduleinfotool.exe);
    # tools/package_release.sh assembles the bundle instead.
    set(SMTG_CREATE_BUNDLE_FOR_WINDOWS OFF CACHE BOOL "" FORCE)
    set(SMTG_CREATE_MODULE_INFO OFF CACHE BOOL "" FORCE)
  endif()
  add_subdirectory(${MQ5_VST3_SDK_DIR} ${CMAKE_BINARY_DIR}/vst3sdk EXCLUDE_FROM_ALL)
  smtg_enable_vst3_sdk()
  if(MINGW)
    # MinGW lacks std::aligned_alloc used by the SDK's DataExchange utility, which MQ-5 does not use.
    # Excluded for the MinGW test build only; the pinned SDK is not modified.
    get_target_property(_sdk_src sdk SOURCES)
    list(FILTER _sdk_src EXCLUDE REGEX "utility/dataexchange\\.cpp$")
    set_target_properties(sdk PROPERTIES SOURCES "${_sdk_src}")
  endif()
  # SDK validator only (T13), built from the pinned SDK sources.
  if(NOT TARGET validator)
    set(SDK_ROOT ${MQ5_VST3_SDK_DIR})
    add_subdirectory(${MQ5_VST3_SDK_DIR}/public.sdk/samples/vst-hosting/validator ${CMAKE_BINARY_DIR}/validator EXCLUDE_FROM_ALL)
  endif()
  smtg_add_vst3plugin(MQ5_VST3 PACKAGE_NAME "MQ-5"
    SOURCES_LIST src/vst3/mq5_factory.cpp src/vst3/mq5_processor.cpp src/vst3/mq5_controller.cpp src/vst3/mq5_editor_win.cpp)
  configure_file(src/vst3/mq5_version.h.in ${CMAKE_BINARY_DIR}/generated/mq5_version.h @ONLY)
  target_include_directories(MQ5_VST3 PRIVATE src ${CMAKE_BINARY_DIR}/generated)
  target_link_libraries(MQ5_VST3 PRIVATE sdk mq5_engine)
  if(WIN32)
    target_sources(MQ5_VST3 PRIVATE resource/mq5.rc)
    target_link_libraries(MQ5_VST3 PRIVATE user32 gdi32 gdiplus ole32 shell32 uuid msimg32)
    target_link_libraries(MQ5_VST3 PRIVATE mq5_view)
    set_property(SOURCE resource/mq5.rc APPEND PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/resource/ui/panel030.jpg)
    target_include_directories(MQ5_VST3 PRIVATE $<$<COMPILE_LANGUAGE:RC>:${CMAKE_CURRENT_SOURCE_DIR}/resource>)
  endif()
  if(NOT MSVC)
    set_target_properties(mq5_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
  endif()
  if(WIN32)
    # Editor + audio smoke test that loads the built DLL like a host (runs on Windows or under Wine).
    add_executable(mq5_win_editor_test lab/tools/win_editor_test.cpp
      ${MQ5_VST3_SDK_DIR}/public.sdk/source/common/memorystream.cpp
      ${MQ5_VST3_SDK_DIR}/public.sdk/source/vst/hosting/parameterchanges.cpp
      ${MQ5_VST3_SDK_DIR}/public.sdk/source/vst/hosting/hostclasses.cpp
      ${MQ5_VST3_SDK_DIR}/public.sdk/source/vst/hosting/pluginterfacesupport.cpp
      ${MQ5_VST3_SDK_DIR}/public.sdk/source/vst/utility/stringconvert.cpp)
    target_link_libraries(mq5_win_editor_test PRIVATE sdk user32 gdi32)
  endif()
  if(NOT TARGET sdk_hosting)
    smtg_create_public_sdk_hosting_target()
  endif()
  add_executable(mq5_vst3_host_test lab/tools/vst3_host_test.cpp
    ${MQ5_VST3_SDK_DIR}/public.sdk/source/common/memorystream.cpp
    ${MQ5_VST3_SDK_DIR}/public.sdk/source/vst/hosting/module.cpp
    ${MQ5_VST3_SDK_DIR}/public.sdk/source/vst/hosting/module_linux.cpp)
  target_include_directories(mq5_vst3_host_test PRIVATE src lab)
  target_link_libraries(mq5_vst3_host_test PRIVATE sdk_hosting mq5_engine ${CMAKE_DL_LIBS})
endif()
