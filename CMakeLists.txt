# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)

cmake_minimum_required(VERSION 3.16)
project(tern C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion)

add_library(tern STATIC
  lib/tern/src/tern.c lib/tern/src/bits.c lib/tern/src/crc.c
  lib/tern/src/whiten.c lib/tern/src/interleave.c lib/tern/src/conv.c
  lib/tern/src/frame.c lib/tern/src/link.c lib/tern/src/service.c
  lib/tern/src/rooms.c lib/tern/src/files.c)
target_include_directories(tern PUBLIC lib/tern/include)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/lib/tern/src/modem.c)
  target_sources(tern PRIVATE lib/tern/src/modem.c)
  target_link_libraries(tern PUBLIC m)
endif()

enable_testing()
file(GLOB TEST_SOURCES tests/test_*.c)
foreach(src ${TEST_SOURCES})
  get_filename_component(name ${src} NAME_WE)
  add_executable(${name} ${src})
  target_link_libraries(${name} tern)
  add_test(NAME ${name} COMMAND ${name})
endforeach()

file(GLOB TOOL_SOURCES tools/*.c)
# mode_compare, where present, needs sources outside this repository: built by hand
list(FILTER TOOL_SOURCES EXCLUDE REGEX "mode_compare\\.c$")
foreach(src ${TOOL_SOURCES})
  get_filename_component(name ${src} NAME_WE)
  add_executable(${name} ${src})
  target_link_libraries(${name} tern m)
endforeach()

# Test vectors (SPEC.md §4 and §5): generated again and compared with the
# files in tests/vectors. After a change of the air format:
#   build/tern_vectors tests/vectors
add_test(NAME vectors COMMAND tern_vectors --check ${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors)

# The second implementation (tools/second, written from SPEC.md alone)
# against the vectors and against lib/tern in both directions.
find_package(Python3 3.9 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME second COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/second/compare.py
    --vectors ${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors
    --tool $<TARGET_FILE:tern_vectors> --count 20)
endif()
