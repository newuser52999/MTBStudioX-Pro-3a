cmake_minimum_required(VERSION 3.20)
project(mtb_hi_precise_math LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Uses the Patch 30 selector. Built standalone, pull it in from the sibling folder.
if(NOT TARGET mtb_hi_algorithm_selector)
 add_subdirectory(../patch30 ${CMAKE_CURRENT_BINARY_DIR}/patch30)
endif()
add_library(mtb_hi_precise_math src/precise_math_evidence.cpp)
target_include_directories(mtb_hi_precise_math PUBLIC include PRIVATE src)
target_link_libraries(mtb_hi_precise_math PUBLIC mtb_hi_algorithm_selector)
if(MSVC)
 target_compile_options(mtb_hi_precise_math PRIVATE /W4 /WX /permissive- /utf-8 /fp:precise)
else()
 target_compile_options(mtb_hi_precise_math PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror -fno-fast-math -ffp-contract=off)
endif()
add_executable(precise_math_tests tests/precise_math_tests.cpp)
target_link_libraries(precise_math_tests PRIVATE mtb_hi_precise_math)
if(MSVC)
 target_compile_options(precise_math_tests PRIVATE /W4 /WX /permissive- /utf-8 /fp:precise)
else()
 target_compile_options(precise_math_tests PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror -fno-fast-math -ffp-contract=off)
endif()
enable_testing()
add_test(NAME precise_math_tests COMMAND precise_math_tests)

add_executable(mtbcyp src/cyp_protect.cpp)
target_include_directories(mtbcyp PRIVATE include)
target_compile_definitions(mtbcyp PRIVATE MTBBUILD_CYP_PROTECT_TOOL)
if(MSVC)
 target_compile_options(mtbcyp PRIVATE /W4 /WX /permissive- /utf-8 /fp:precise)
else()
 target_compile_options(mtbcyp PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror -fno-fast-math -ffp-contract=off)
endif()
if(WIN32)
 # BCryptGenRandom (secure key bytes) is needed by MSVC and MinGW alike.
 target_link_libraries(mtbcyp PRIVATE bcrypt)
endif()
add_test(NAME mtbcyp_selftest COMMAND mtbcyp selftest)

# H2.1 independent fixed-vector range regression (no Python at runtime).
add_executable(precise_math_range_tests tests/precise_math_range_tests.cpp)
target_link_libraries(precise_math_range_tests PRIVATE mtb_hi_precise_math)
if(MSVC)
 target_compile_options(precise_math_range_tests PRIVATE /W4 /WX /permissive- /utf-8 /fp:precise)
else()
 target_compile_options(precise_math_range_tests PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror -fno-fast-math -ffp-contract=off)
endif()
add_test(NAME precise_math_range_tests COMMAND precise_math_range_tests)

# H2.2 independent division, power and formatting vectors.
add_executable(precise_math_arithmetic_tests tests/precise_math_arithmetic_tests.cpp)
target_link_libraries(precise_math_arithmetic_tests PRIVATE mtb_hi_precise_math)
if(MSVC)
 target_compile_options(precise_math_arithmetic_tests PRIVATE /W4 /WX /permissive- /utf-8 /fp:precise)
else()
 target_compile_options(precise_math_arithmetic_tests PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror -fno-fast-math -ffp-contract=off)
endif()
add_test(NAME precise_math_arithmetic_tests COMMAND precise_math_arithmetic_tests)

# H2.3 near-zero exp/log (expm1, log1p) and overflow-safe hypot/norm2 vectors.
add_executable(precise_math_h23_tests tests/precise_math_h23_tests.cpp)
target_link_libraries(precise_math_h23_tests PRIVATE mtb_hi_precise_math)
if(MSVC)
 target_compile_options(precise_math_h23_tests PRIVATE /W4 /WX /permissive- /utf-8 /fp:precise)
else()
 target_compile_options(precise_math_h23_tests PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror -fno-fast-math -ffp-contract=off)
endif()
add_test(NAME precise_math_h23_tests COMMAND precise_math_h23_tests)

# H2.3 C interface over the same header, for Rust and other languages.
add_library(mtb_hi_precise_math_c STATIC src/precise_math_c.cpp)
target_include_directories(mtb_hi_precise_math_c PUBLIC include)
if(MSVC)
 target_compile_options(mtb_hi_precise_math_c PRIVATE /W4 /WX /permissive- /utf-8 /fp:precise /EHsc)
else()
 target_compile_options(mtb_hi_precise_math_c PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror -fno-fast-math -ffp-contract=off)
 set_target_properties(mtb_hi_precise_math_c PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

# Rust crate (rust/mtb_precise) tested against the CMake-built library when
# Cargo is installed. No crates are downloaded (--offline, no dependencies).
find_program(MTB_CARGO cargo)
if(MTB_CARGO)
 add_test(NAME mtb_precise_rust_tests
  COMMAND "${CMAKE_COMMAND}" -E env "MTB_PRECISE_LIB_DIR=$<TARGET_FILE_DIR:mtb_hi_precise_math_c>"
          "RUSTUP_TOOLCHAIN=1.101.0" "RUSTUP_AUTO_INSTALL=0"
          "CARGO_TARGET_DIR=${CMAKE_CURRENT_BINARY_DIR}/rust-target"
          "${MTB_CARGO}" test --locked --offline --quiet --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/rust/mtb_precise/Cargo.toml")
 set_tests_properties(mtb_precise_rust_tests PROPERTIES TIMEOUT 900)
endif()

# H2.4 exact binary accumulation and extreme-range regressions, plus C ABI parity.
add_executable(precise_math_h24_tests tests/precise_math_h24_tests.cpp)
target_link_libraries(precise_math_h24_tests PRIVATE mtb_hi_precise_math_c)
if(MSVC)
 target_compile_options(precise_math_h24_tests PRIVATE /W4 /WX /permissive- /utf-8 /fp:precise)
else()
 target_compile_options(precise_math_h24_tests PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror -fno-fast-math -ffp-contract=off)
endif()
add_test(NAME precise_math_h24_tests COMMAND precise_math_h24_tests)
