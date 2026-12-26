# Compile-fail test: TEST must fail to compile, and the error output
# must contain the text after "// EXPECT: ".
#
#   cmake -DTEST=<file.cc> -DCXX=g++-16 -DFLAGS="-std=c++26;-freflection"
#         -DINCLUDE=<include> -P run.cmake
#
# "// FLAGS: no-reflection" drops -freflection for that file.

file(READ "${TEST}" source)
if (NOT source MATCHES "^// EXPECT: ([^\n]+)")
  message(FATAL_ERROR "${TEST}: the first line must be \"// EXPECT: <text>\"")
endif()
set(expect "${CMAKE_MATCH_1}")
if (source MATCHES "\n// FLAGS: no-reflection")
  list(REMOVE_ITEM FLAGS -freflection)
endif()

execute_process(
  COMMAND ${CXX} ${FLAGS} -I${INCLUDE} -fsyntax-only ${TEST}
  RESULT_VARIABLE result
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
get_filename_component(name "${TEST}" NAME)
string(FIND "${out}" "${expect}" found)
if (result EQUAL 0)
  message(FATAL_ERROR "${name}: compiled, but must not")
elseif (found EQUAL -1)
  message(FATAL_ERROR "${name}: failed without \"${expect}\":\n${out}")
endif()
message(STATUS "${name}: fails as expected")
