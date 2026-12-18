cmake_minimum_required(VERSION 3.16)
project(shahmat CXX)

find_package(Threads REQUIRED)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(SHAHMAT_SOURCES
  src/bitboard.cpp
  src/position.cpp
  src/movegen.cpp
  src/eval.cpp
  src/nnue.cpp
  src/tt.cpp
  src/search.cpp
  src/uci.cpp
)

add_library(shahmat_core STATIC ${SHAHMAT_SOURCES})
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  # The NNUE hot paths use AVX2; ARM builds fall back to the portable scalar path.
  target_compile_options(shahmat_core PRIVATE -mavx2)
endif()
target_include_directories(shahmat_core PUBLIC src)
target_link_libraries(shahmat_core PUBLIC Threads::Threads)

add_executable(shahmat src/main.cpp)
target_link_libraries(shahmat PRIVATE shahmat_core)

add_executable(shahmat_perft tests/perft.cpp)
target_link_libraries(shahmat_perft PRIVATE shahmat_core)

add_executable(shahmat_tests tests/unit.cpp)
target_link_libraries(shahmat_tests PRIVATE shahmat_core)

add_executable(shahmat_search_tests tests/search.cpp)
target_link_libraries(shahmat_search_tests PRIVATE shahmat_core)

add_executable(shahmat_eval_tests tests/eval.cpp)
target_link_libraries(shahmat_eval_tests PRIVATE shahmat_core)

add_executable(shahmat_nnue_tests tests/nnue.cpp)
target_link_libraries(shahmat_nnue_tests PRIVATE shahmat_core)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  foreach(tgt shahmat_core shahmat shahmat_perft shahmat_tests shahmat_search_tests shahmat_eval_tests shahmat_nnue_tests)
    target_compile_options(${tgt} PRIVATE -Wall -Wextra -Wno-unused-parameter)
  endforeach()
  target_compile_options(shahmat_core PRIVATE -O3 -fno-exceptions -fno-rtti)
endif()

# ARMv7 phone target: cmake -DCMAKE_TOOLCHAIN_FILE=cmake/armv7.cmake -B build-arm
if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm")
  target_compile_options(shahmat_core PRIVATE -march=armv7-a -mfpu=neon -mfloat-abi=hard)
  message(STATUS "shahmat: building for ARMv7 (NEON)")
endif()
