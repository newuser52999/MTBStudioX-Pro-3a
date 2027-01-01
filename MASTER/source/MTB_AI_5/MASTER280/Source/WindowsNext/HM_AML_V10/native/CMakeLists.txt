cmake_minimum_required(VERSION 3.22)
project(mtb_hm_aml_v10 VERSION 10.0.0 LANGUAGES CXX)

# SPDX-License-Identifier: Apache-2.0
# MTBStudioX Pro — HM AML V10 (Modules 01-05)
# Target Hardware: AMD Ryzen AI 9 HX 470 / Radeon 890M (gfx1150, 32 GB UMA)
# Zero CUDA dependencies. Mandatory CPU fallback. Optional HIP Wave32 / Wave64.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(MTB_ENABLE_HIP "Enable optional AMD HIP Wave32/Wave64 backend (zero CUDA)" OFF)
option(MTB_HIP_WAVE64 "Use Wave64 execution mode when HIP is enabled (default Wave32)" OFF)
option(MTB_BUILD_TESTS "Build independent C++20 regression test runner" ON)

add_library(mtb_math_headers INTERFACE)
target_compile_features(mtb_math_headers INTERFACE cxx_std_20)
target_include_directories(mtb_math_headers INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Strict IEEE-754 floating-point semantics are mandatory for Modules 01-03.
# Never pass -ffast-math or -Ofast to translation units using EFT or Interval bounds.
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
  target_compile_options(mtb_math_headers INTERFACE
    -fno-fast-math
    -ffp-contract=off
    -Wall
    -Wextra
    -Wpedantic
  )
elseif (MSVC)
  target_compile_options(mtb_math_headers INTERFACE
    /fp:strict
    /W4
  )
endif()

if (MTB_ENABLE_HIP)
  find_package(hip REQUIRED)
  target_compile_definitions(mtb_math_headers INTERFACE MTB_HAS_HIP=1)
  if (MTB_HIP_WAVE64)
    target_compile_definitions(mtb_math_headers INTERFACE MTB_HIP_WAVE_SIZE=64)
  else()
    target_compile_definitions(mtb_math_headers INTERFACE MTB_HIP_WAVE_SIZE=32)
  endif()
  target_link_libraries(mtb_math_headers INTERFACE hip::host)
else()
  target_compile_definitions(mtb_math_headers INTERFACE MTB_HAS_HIP=0)
endif()

if (MTB_BUILD_TESTS)
  enable_testing()
  add_executable(mtb_math_tests tests/test_runner.cpp)
  target_link_libraries(mtb_math_tests PRIVATE mtb_math_headers)
  if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
    target_compile_options(mtb_math_tests PRIVATE -O3)
  endif()
  target_compile_definitions(mtb_math_tests PRIVATE
    MTB_TEST_COMPILER="${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}"
    MTB_TEST_PLATFORM="${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}")
  add_executable(mtb_interval_sine tests/sine.cpp)
  target_link_libraries(mtb_interval_sine PRIVATE mtb_math_headers)
  add_test(NAME mtb_interval_sine COMMAND mtb_interval_sine)
  add_test(NAME mtb_modules_01_05 COMMAND mtb_math_tests)
endif()
if(MTB_BUILD_TESTS)
  add_executable(mtb_parts tests/parts.cpp)
  target_link_libraries(mtb_parts PRIVATE mtb_math_headers)
endif()
if(MTB_BUILD_TESTS)
  add_executable(mtb_math_tests_06_10 tests/test_runner_06_10.cpp)
  target_link_libraries(mtb_math_tests_06_10 PRIVATE mtb_math_headers)
  target_compile_definitions(mtb_math_tests_06_10 PRIVATE
    MTB_TEST_COMPILER="${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}"
    MTB_TEST_PLATFORM="${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}")
  add_test(NAME mtb_modules_06_10 COMMAND mtb_math_tests_06_10)
endif()
if(MTB_BUILD_TESTS)
  add_executable(mtb_math_tests_11_20 tests/test_runner_11_20.cpp)
  target_link_libraries(mtb_math_tests_11_20 PRIVATE mtb_math_headers)
  target_compile_definitions(mtb_math_tests_11_20 PRIVATE
    MTB_TEST_COMPILER="${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}"
    MTB_TEST_PLATFORM="${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}")
  add_test(NAME mtb_modules_11_20 COMMAND mtb_math_tests_11_20)
endif()
if(MTB_BUILD_TESTS)
  add_executable(mtb_edges tests/edge.cpp)
  target_link_libraries(mtb_edges PRIVATE mtb_math_headers)
  add_test(NAME mtb_edges COMMAND mtb_edges)
endif()

add_library(HM::AML_V10 ALIAS mtb_math_headers)
target_compile_features(mtb_math_headers INTERFACE cxx_std_20)
target_compile_definitions(mtb_math_headers INTERFACE MTB_HM_AML_V10=1)
target_include_directories(mtb_math_headers INTERFACE "${_h}/hm25")
target_link_libraries(mtb_math_headers INTERFACE mtb_h25_router)
if(MTB_BUILD_TESTS)
  add_executable(hm25_check "${_h}/hm25/native.cpp")
  target_link_libraries(hm25_check PRIVATE HM::AML_V10)
  add_test(NAME HM25_native COMMAND hm25_check)
endif()
if(MTB_BUILD_TESTS)
 add_executable(hm_aml_connected tests/connected.cpp)
 target_link_libraries(hm_aml_connected PRIVATE HM::AML_V10)
 add_test(NAME HM_AML_20_connected COMMAND hm_aml_connected)
endif()
find_package(Threads REQUIRED)
add_library(hm_aml_runtime STATIC ../runtime.cpp ../solver_bridge.cpp
  ../adaptive/src/core.cpp ../adaptive/src/preconditioners.cpp ../adaptive/src/solvers.cpp)
target_link_libraries(hm_aml_runtime PUBLIC HM::AML_V10 Threads::Threads)
target_include_directories(hm_aml_runtime PUBLIC .. PRIVATE ../adaptive/include)
if(MTB_BUILD_TESTS)
 add_executable(hm_aml_solver ../solver_test.cpp)
 target_include_directories(hm_aml_solver PRIVATE ../adaptive/include)
 target_link_libraries(hm_aml_solver PRIVATE hm_aml_runtime)
 add_test(NAME HM_AML_solver COMMAND hm_aml_solver)
 add_executable(hm_aml_host ../host_test.cpp)
 target_link_libraries(hm_aml_host PRIVATE hm_aml_runtime)
 if(MSVC)
   target_compile_options(hm_aml_host PRIVATE /bigobj /utf-8 /Zc:__cplusplus)
   target_compile_definitions(hm_aml_host PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
 endif()
 add_test(NAME HM_AML_host COMMAND hm_aml_host)
endif()

target_sources(hm_aml_runtime PRIVATE ../pair_api.cpp)
option(MTB_AML_DRAFT26 "Build AML runtime with the existing MASTER C++26 launcher" OFF)
if(MTB_AML_DRAFT26)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  get_filename_component(_launcher "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../../draft26.py" ABSOLUTE)
  if(NOT EXISTS "${_launcher}")
    message(FATAL_ERROR "Missing MASTER draft26.py")
  endif()
  set_property(TARGET hm_aml_runtime PROPERTY CXX_COMPILER_LAUNCHER "${Python3_EXECUTABLE};${_launcher}")
endif()
if(MTB_BUILD_TESTS)
  add_executable(hm_aml_pairs tests/pairs.cpp)
  target_link_libraries(hm_aml_pairs PRIVATE hm_aml_runtime)
  add_test(NAME HM_AML_pairs COMMAND hm_aml_pairs)
endif()
