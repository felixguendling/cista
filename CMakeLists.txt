cmake_minimum_required(VERSION 3.8...3.10)

if (NOT DEFINED PROJECT_NAME AND CISTA_HASH STREQUAL "FNV1A")
  set(CISTA_INSTALL ON)
endif()

project(cista LANGUAGES C CXX VERSION 0.8)

include(GNUInstallDirs)

if ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "Clang" OR
    "${CMAKE_CXX_COMPILER_ID}" STREQUAL "AppleClang")
  set(cista-compile-flags
     -Wno-unknown-warning-option
     -Wno-global-constructors
     -Wno-exit-time-destructors
     -fno-strict-aliasing
     -Weverything
     -Wno-c++98-compat
     -Wno-c++98-compat-pedantic
     -Wno-newline-eof
     -Wno-missing-prototypes
     -Wno-padded
     -Wno-double-promotion
     -Wno-undef
     -Wno-undefined-reinterpret-cast
     -Wno-float-conversion
     -Wno-gnu-zero-variadic-macro-arguments
     -Wno-unknown-pragmas
     -Wno-documentation-unknown-command
     -Wno-reserved-identifier
     -Wno-weak-vtables
     -Wno-unneeded-member-function
     -Wno-unused-member-function
     -Wno-unsafe-buffer-usage
     -Wno-deprecated-declarations
     -Wno-ctad-maybe-unsupported
     -Wno-self-assign-overloaded
     -Wno-switch-default
     -Wno-c2y-extensions
     -Wno-lifetime-safety-invalidation
     -Wno-lifetime-safety-intra-tu-suggestions
     -Werror
  )
elseif("${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU")
  set(cista-compile-flags -Wall -Wextra -Wno-deprecated-declarations)
elseif (MSVC)
  # Every template instantiation gets its own section. golden_test.cc has more
  # of them than the default object file format can hold (error C1128).
  set(cista-compile-flags /bigobj)
endif()

option(CISTA_FMT "add libfmt support" ON)
option(CISTA_ZERO_OUT "zero out fresh memory for valgrind" OFF)
option(CISTA_COVERAGE "generate coverage report" OFF)
option(CISTA_GENERATE_TO_TUPLE "generate include/cista/reflection/to_tuple.h" OFF)
option(CISTA_USE_MIMALLOC "compile with mimalloc support" OFF)
option(CISTA_64BIT_OFFSET "64bit cista::offset_t on 32bit platforms to exchange buffers with 64bit programs" OFF)
set(CISTA_HASH "FNV1A" CACHE STRING "Options: FNV1A XXH3 WYHASH WYHASH_FASTEST")
set(CISTA_REFLECTION "AUTO" CACHE STRING
    "C++26 static reflection backend (AUTO, ON, OFF). OFF defines CISTA_NO_REFLECTION.")
set_property(CACHE CISTA_REFLECTION PROPERTY STRINGS AUTO ON OFF)
set(CISTA_BINDING_PACKS "AUTO" CACHE STRING
    "C++26 structured binding pack backend (AUTO, ON, OFF). OFF defines CISTA_NO_BINDING_PACKS.")
set_property(CACHE CISTA_BINDING_PACKS PROPERTY STRINGS AUTO ON OFF)

add_library(cista INTERFACE)
if (CISTA_HASH STREQUAL "XXH3")
  add_subdirectory(tools/xxh3)
  target_link_libraries(cista INTERFACE xxh3)
elseif(CISTA_HASH STREQUAL "WYHASH" OR CISTA_HASH STREQUAL "WYHASH_FASTEST")
  add_subdirectory(tools/wyhash)
  target_link_libraries(cista INTERFACE wyhash)
endif()
target_compile_definitions(cista INTERFACE CISTA_${CISTA_HASH}=1)
if (CISTA_ZERO_OUT)
  target_compile_definitions(cista INTERFACE CISTA_ZERO_OUT=1)
endif()
if (CISTA_USE_MIMALLOC)
  target_compile_definitions(cista INTERFACE CISTA_USE_MIMALLOC=1)
endif()
if (CISTA_FMT)
  target_compile_definitions(cista INTERFACE CISTA_FMT)
endif()
if (CISTA_64BIT_OFFSET)
  target_compile_definitions(cista INTERFACE CISTA_64BIT_OFFSET)
endif()
target_include_directories(cista SYSTEM INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(cista INTERFACE cxx_std_17)

# ---- C++26 backends ------------------------------------------------------------
# The library target stays at C++17 and never gets -freflection: consumers
# choose their standard and flags. The CISTA_NO_* switches are part of the
# interface because they change how user types are read.
include(CheckCXXSourceCompiles)
include(CheckCXXCompilerFlag)

if (CISTA_REFLECTION STREQUAL "OFF")
  target_compile_definitions(cista INTERFACE CISTA_NO_REFLECTION)
endif()
if (CISTA_BINDING_PACKS STREQUAL "OFF")
  target_compile_definitions(cista INTERFACE CISTA_NO_BINDING_PACKS)
endif()

# C++26 test targets: CMake >= 3.25 knows cxx_std_26. With older CMake
# versions, or compilers CMake does not know yet, -std=c++26 is passed.
set(cista-cxx26-available OFF)
if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.25 AND NOT MSVC)
  set(CMAKE_REQUIRED_FLAGS "-std=c++26")
  check_cxx_source_compiles("int main() {}" CISTA_CXX26_FLAG_WORKS)
  unset(CMAKE_REQUIRED_FLAGS)
  if (CISTA_CXX26_FLAG_WORKS)
    set(cista-cxx26-available ON)
  endif()
endif()

# Flags that turn on reflection for the C++26 test targets.
set(cista-reflection-flags "")
if (NOT CISTA_REFLECTION STREQUAL "OFF" AND cista-cxx26-available)
  set(CMAKE_REQUIRED_FLAGS "-std=c++26")
  check_cxx_compiler_flag(-freflection CISTA_HAS_FREFLECTION_FLAG)
  unset(CMAKE_REQUIRED_FLAGS)
  if (CISTA_HAS_FREFLECTION_FLAG)
    set(cista-reflection-flags -freflection)
  endif()
  set(CMAKE_REQUIRED_FLAGS "-std=c++26 ${cista-reflection-flags}")
  set(CMAKE_REQUIRED_INCLUDES ${CMAKE_CURRENT_LIST_DIR}/include)
  check_cxx_source_compiles([=[
    #include "cista/reflection/backend.h"
    static_assert(CISTA_HAS_REFLECTION, "no reflection");
    int main() {}
  ]=] CISTA_REFLECTION_WORKS)
  unset(CMAKE_REQUIRED_FLAGS)
  unset(CMAKE_REQUIRED_INCLUDES)
  if (NOT CISTA_REFLECTION_WORKS)
    set(cista-reflection-flags "")
  endif()
endif()
if (CISTA_REFLECTION STREQUAL "ON" AND NOT CISTA_REFLECTION_WORKS)
  message(FATAL_ERROR "CISTA_REFLECTION=ON, but ${CMAKE_CXX_COMPILER} cannot compile C++26 reflection")
endif()

if (CISTA_BINDING_PACKS STREQUAL "ON")
  if (NOT cista-cxx26-available)
    message(FATAL_ERROR "CISTA_BINDING_PACKS=ON needs CMake >= 3.25")
  endif()
  set(CMAKE_REQUIRED_FLAGS "-std=c++26")
  check_cxx_source_compiles([=[
    struct s { int a, b; };
    template <typename T> int f(T& t) { auto& [... p] = t; return (p + ...); }
    int main() { s x{1, 2}; return f(x) - 3; }
  ]=] CISTA_BINDING_PACKS_WORK)
  unset(CMAKE_REQUIRED_FLAGS)
  if (NOT CISTA_BINDING_PACKS_WORK)
    message(FATAL_ERROR "CISTA_BINDING_PACKS=ON, but ${CMAKE_CXX_COMPILER} has no structured binding packs")
  endif()
endif()

# Pins the C++ standard of a test target. Compiler defaults differ
# (GCC 16 defaults to C++20), and cxx_std_* features only set a minimum.
function(cista_pin_standard target std)
  if ("cxx_std_${std}" IN_LIST CMAKE_CXX_COMPILE_FEATURES)
    set_target_properties(${target} PROPERTIES
      CXX_STANDARD ${std}
      CXX_STANDARD_REQUIRED ON
      CXX_EXTENSIONS OFF)
  elseif (MSVC)
    target_compile_options(${target} PRIVATE /std:c++latest)
  else()
    # This CMake does not know the flag for this standard on this compiler.
    target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=c++${std}>)
  endif()
endfunction()

if (${CISTA_GENERATE_TO_TUPLE})
  add_subdirectory(tools/to_tuple_generator EXCLUDE_FROM_ALL)
  add_custom_target(generate_to_tuple
    COMMAND to_tuple_generator
      128  # max number of supported member fields
    > ${CMAKE_CURRENT_SOURCE_DIR}/include/cista/reflection/to_tuple.h
  )
  add_dependencies(cista generate_to_tuple)
endif()

add_subdirectory(tools/doctest EXCLUDE_FROM_ALL)

file(GLOB_RECURSE cista-include-files include/*.h*)

add_subdirectory(tools/uniter EXCLUDE_FROM_ALL)
add_custom_command(
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/cista.h
  COMMAND uniter
    ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/include/cista/serialization.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/cista/reflection/comparable.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/cista/reflection/printable.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/cista/reflection/member_index.h
  > ${CMAKE_CURRENT_BINARY_DIR}/cista.h
  DEPENDS ${cista-include-files}
)
# The name of the file itself is a target with some generators only. The tests
# depend on this target, so that a parallel build writes the file once.
add_custom_target(cista-single-header DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/cista.h)

file(GLOB_RECURSE cista-test-files test/*.cc)
list(FILTER cista-test-files EXCLUDE REGEX "/test/(compile_fail|mixed_backends)/")
if (CISTA_64BIT_OFFSET AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  list(FILTER cista-test-files EXCLUDE REGEX "/(cstring_serialize|downward_compat|pointer|raw_graph|raw_security|struct_serialize)_test\\.cc$")
  add_compile_definitions(CISTA_TEST_NO_RAW_SERIALIZATION)
endif()
add_executable(cista-test-single-header EXCLUDE_FROM_ALL ${cista-test-files} ${CMAKE_CURRENT_BINARY_DIR}/cista.h)
target_link_libraries(cista-test-single-header cista-doctest)
add_dependencies(cista-test-single-header cista-single-header)
target_include_directories(cista-test-single-header PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(cista-test-single-header PRIVATE ${cista-compile-flags})
target_compile_definitions(cista-test-single-header PRIVATE SINGLE_HEADER)
if (CISTA_64BIT_OFFSET)
  target_compile_definitions(cista-test-single-header PRIVATE CISTA_64BIT_OFFSET)
endif()
cista_pin_standard(cista-test-single-header 17)
if (CISTA_ZERO_OUT)
  target_compile_definitions(cista-test-single-header PRIVATE CISTA_ZERO_OUT=1)
endif()

set(cista-golden-dir ${CMAKE_CURRENT_SOURCE_DIR}/test/golden)

add_executable(cista-test EXCLUDE_FROM_ALL ${cista-test-files})
target_compile_options(cista-test PRIVATE ${cista-compile-flags})
target_link_libraries(cista-test cista-doctest cista)
cista_pin_standard(cista-test 17)
if(CISTA_COVERAGE)
  target_compile_options(cista-test PRIVATE -fprofile-arcs -ftest-coverage)
  set_target_properties(cista-test PROPERTIES LINK_FLAGS --coverage)
endif()

if ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU")
  # -fsanitize=undefined changes what GCC accepts as a constant expression: the
  # compile-time type hashes must still build, with the same values.
  add_executable(cista-test-ubsan EXCLUDE_FROM_ALL test/type_hash_test.cc)
  target_compile_options(cista-test-ubsan PRIVATE ${cista-compile-flags}
    -fsanitize=undefined -fno-sanitize-recover=undefined)
  target_link_libraries(cista-test-ubsan cista-doctest cista -fsanitize=undefined)
  cista_pin_standard(cista-test-ubsan 17)
endif()

add_executable(cista-test-23 EXCLUDE_FROM_ALL ${cista-test-files})
target_compile_options(cista-test-23 PRIVATE ${cista-compile-flags})
target_link_libraries(cista-test-23 cista-doctest cista)
cista_pin_standard(cista-test-23 23)

if (cista-cxx26-available)
  # C++26: the reflection engine when the compiler has it (and
  # CISTA_REFLECTION is not OFF), else binding packs, else legacy.
  add_executable(cista-test-26 EXCLUDE_FROM_ALL ${cista-test-files})
  target_compile_options(cista-test-26 PRIVATE ${cista-compile-flags} ${cista-reflection-flags})
  target_link_libraries(cista-test-26 cista-doctest cista)
  cista_pin_standard(cista-test-26 26)

  add_executable(cista-test-single-header-26 EXCLUDE_FROM_ALL ${cista-test-files} ${CMAKE_CURRENT_BINARY_DIR}/cista.h)
  target_link_libraries(cista-test-single-header-26 cista-doctest)
  add_dependencies(cista-test-single-header-26 cista-single-header)
  target_include_directories(cista-test-single-header-26 PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
  target_compile_options(cista-test-single-header-26 PRIVATE ${cista-compile-flags} ${cista-reflection-flags})
  target_compile_definitions(cista-test-single-header-26 PRIVATE SINGLE_HEADER)
  if (CISTA_64BIT_OFFSET)
    target_compile_definitions(cista-test-single-header-26 PRIVATE CISTA_64BIT_OFFSET)
  endif()
  if (CISTA_ZERO_OUT)
    target_compile_definitions(cista-test-single-header-26 PRIVATE CISTA_ZERO_OUT=1)
  endif()
  if (CISTA_REFLECTION STREQUAL "OFF")
    target_compile_definitions(cista-test-single-header-26 PRIVATE CISTA_NO_REFLECTION)
  endif()
  if (CISTA_BINDING_PACKS STREQUAL "OFF")
    target_compile_definitions(cista-test-single-header-26 PRIVATE CISTA_NO_BINDING_PACKS)
  endif()
  cista_pin_standard(cista-test-single-header-26 26)
endif()

if (cista-reflection-flags)
  # Every file in test/compile_fail must fail to compile with the expected
  # message. One target per file, so that they run in parallel.
  add_custom_target(cista-compile-fail-test)
  file(GLOB compile-fail-files CONFIGURE_DEPENDS test/compile_fail/*.cc)
  foreach(compile-fail-file ${compile-fail-files})
    get_filename_component(test-name ${compile-fail-file} NAME_WE)
    add_custom_target(cista-compile-fail-${test-name}
      COMMAND ${CMAKE_COMMAND}
        -DTEST=${compile-fail-file}
        -DCXX=${CMAKE_CXX_COMPILER}
        "-DFLAGS=-std=c++26;${cista-reflection-flags}"
        -DINCLUDE=${CMAKE_CURRENT_SOURCE_DIR}/include
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/compile_fail/run.cmake
      VERBATIM)
    add_dependencies(cista-compile-fail-test cista-compile-fail-${test-name})
  endforeach()

  # One translation unit with the reflection engine, one without, linked into
  # one program.
  add_executable(cista-test-mixed-backends EXCLUDE_FROM_ALL
    test/mixed_backends/main.cc
    test/mixed_backends/tu_reflection.cc
    test/mixed_backends/tu_fallback.cc)
  target_link_libraries(cista-test-mixed-backends cista)
  target_compile_options(cista-test-mixed-backends PRIVATE ${cista-compile-flags} ${cista-reflection-flags})
  set_source_files_properties(test/mixed_backends/tu_fallback.cc
    PROPERTIES COMPILE_DEFINITIONS CISTA_NO_REFLECTION)
  cista_pin_standard(cista-test-mixed-backends 26)
endif()

# Benchmarks. Build one per backend and compare.
add_executable(cista-bench-runtime EXCLUDE_FROM_ALL tools/bench/runtime.cc)
target_link_libraries(cista-bench-runtime cista)
if (cista-cxx26-available)
  add_executable(cista-bench-runtime-26 EXCLUDE_FROM_ALL tools/bench/runtime.cc)
  target_link_libraries(cista-bench-runtime-26 cista)
  target_compile_options(cista-bench-runtime-26 PRIVATE ${cista-reflection-flags})
  cista_pin_standard(cista-bench-runtime-26 26)
endif()
cista_pin_standard(cista-bench-runtime 17)

foreach(t cista-test cista-test-23 cista-test-26 cista-test-single-header cista-test-single-header-26)
  if (TARGET ${t})
    target_compile_definitions(${t} PRIVATE CISTA_GOLDEN_DIR="${cista-golden-dir}")
  endif()
endforeach()

add_custom_target(cista-coverage
  rm -rf *.info &&
  find . -name "*.gcda" -delete &&
  ./cista-test &&
  lcov --directory . --capture --output-file cov.info &&
  lcov -r cov.info "*usr/include/*" -o cov.info &&
  lcov -r cov.info "*doctest*" -o cov.info &&
  lcov -r cov.info "*test/*.cc" -o cov.info &&
  lcov -r cov.info "*v1*" -o cov.info
)
add_dependencies(cista-coverage cista-test)

if ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "Clang" OR
    "${CMAKE_CXX_COMPILER_ID}" STREQUAL "AppleClang")
  message(STATUS "Cista fuzzing enabled")
  set(cista-fuzz-targets "")
  file(GLOB_RECURSE fuzz-files fuzz/*.cc)
  # Needs annotations, which Clang cannot parse.
  list(FILTER fuzz-files EXCLUDE REGEX "/extension_types\\.cc$")
  foreach(fuzz-file ${fuzz-files})
    get_filename_component(test-name ${fuzz-file} NAME_WE)

    add_executable(cista-fuzz-${test-name}-main EXCLUDE_FROM_ALL ${fuzz-file}
            fuzz/dependencies/rtree_c/rtree_c.c)
    target_link_libraries(cista-fuzz-${test-name}-main cista -fsanitize=address,undefined)
    target_compile_options(cista-fuzz-${test-name}-main PRIVATE -g -O0)
    target_compile_definitions(cista-fuzz-${test-name}-main PRIVATE MAIN)

    add_executable(cista-fuzz-${test-name} EXCLUDE_FROM_ALL ${fuzz-file}
            fuzz/dependencies/rtree_c/rtree_c.c)
    target_link_libraries(cista-fuzz-${test-name} cista -fsanitize=address,undefined,fuzzer)
    target_compile_options(cista-fuzz-${test-name} PRIVATE -g -O0 -fsanitize=address,fuzzer)

    add_executable(cista-fuzz-${test-name}-seed EXCLUDE_FROM_ALL ${fuzz-file}
            fuzz/dependencies/rtree_c/rtree_c.c)
    target_link_libraries(cista-fuzz-${test-name}-seed cista)
    target_compile_definitions(cista-fuzz-${test-name}-seed PRIVATE GENERATE_SEED)

    add_custom_target(cista-fuzz-${test-name}-run
      DEPENDS
        cista-fuzz-${test-name}
        cista-fuzz-${test-name}-seed
      COMMAND
        mkdir -p fuzz-${test-name}-corpus &&
        ./cista-fuzz-${test-name}-seed ./fuzz-${test-name}-corpus/seed.bin &&
        ./cista-fuzz-${test-name} ./fuzz-${test-name}-corpus -max_total_time=120
    )

    list(APPEND cista-fuzz-targets cista-fuzz-${test-name}-run)
  endforeach()

  add_custom_target(cista-fuzz)
  add_dependencies(cista-fuzz ${cista-fuzz-targets})
endif()

if ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU" AND cista-reflection-flags)
  # libFuzzer needs Clang, the reflection engine needs GCC: replay the fuzz
  # entry points with the engine on seeds and deterministic mutations.
  set(cista-fuzz-replay-runs "")
  file(GLOB fuzz-files fuzz/*.cc)
  foreach(fuzz-file ${fuzz-files})
    get_filename_component(test-name ${fuzz-file} NAME_WE)
    add_executable(cista-fuzz-${test-name}-replay EXCLUDE_FROM_ALL ${fuzz-file}
      tools/fuzz/replay_main.cc fuzz/dependencies/rtree_c/rtree_c.c)
    target_link_libraries(cista-fuzz-${test-name}-replay cista -fsanitize=address,undefined)
    target_compile_options(cista-fuzz-${test-name}-replay PRIVATE
      $<$<COMPILE_LANGUAGE:CXX>:${cista-reflection-flags}> -fsanitize=address,undefined -g)
    cista_pin_standard(cista-fuzz-${test-name}-replay 26)

    add_executable(cista-fuzz-${test-name}-replay-seed EXCLUDE_FROM_ALL ${fuzz-file}
      fuzz/dependencies/rtree_c/rtree_c.c)
    target_link_libraries(cista-fuzz-${test-name}-replay-seed cista)
    target_compile_definitions(cista-fuzz-${test-name}-replay-seed PRIVATE GENERATE_SEED)
    target_compile_options(cista-fuzz-${test-name}-replay-seed PRIVATE
      $<$<COMPILE_LANGUAGE:CXX>:${cista-reflection-flags}>)
    cista_pin_standard(cista-fuzz-${test-name}-replay-seed 26)

    set(seed ${CMAKE_CURRENT_BINARY_DIR}/fuzz-replay-${test-name}.bin)
    add_custom_target(cista-fuzz-${test-name}-replay-run
      DEPENDS cista-fuzz-${test-name}-replay cista-fuzz-${test-name}-replay-seed
      COMMAND ${CMAKE_COMMAND} -E remove -f ${seed}
      COMMAND cista-fuzz-${test-name}-replay-seed ${seed}
      COMMAND ${CMAKE_COMMAND} -E touch ${seed}
      COMMAND cista-fuzz-${test-name}-replay --mutate 5000 ${seed}
      VERBATIM)
    list(APPEND cista-fuzz-replay-runs cista-fuzz-${test-name}-replay-run)
  endforeach()
  add_custom_target(cista-fuzz-replay)
  add_dependencies(cista-fuzz-replay ${cista-fuzz-replay-runs})
endif()

add_library(cista::cista ALIAS cista)

# Export targets when not used via `add_subdirectory`
if (CISTA_INSTALL)
  include(CMakePackageConfigHelpers)
  set(CISTA_CMAKE_CONFIG_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/cista")

  configure_package_config_file(
    ${CMAKE_CURRENT_LIST_DIR}/CMake/cistaConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/cistaConfig.cmake
    INSTALL_DESTINATION ${CISTA_CMAKE_CONFIG_DESTINATION}
  )

  install(
    TARGETS cista
    EXPORT cistaTargets
    DESTINATION ${CMAKE_INSTALL_LIBDIR}
  )

  install(
    EXPORT cistaTargets
    NAMESPACE cista::
    DESTINATION ${CISTA_CMAKE_CONFIG_DESTINATION}
  )

  install(
    DIRECTORY "include/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
  )

  write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/cistaConfigVersion.cmake"
    COMPATIBILITY SameMajorVersion
  )

  install(
    FILES
      "${CMAKE_CURRENT_BINARY_DIR}/cistaConfig.cmake"
      "${CMAKE_CURRENT_BINARY_DIR}/cistaConfigVersion.cmake"
    DESTINATION ${CISTA_CMAKE_CONFIG_DESTINATION}
  )
endif()
