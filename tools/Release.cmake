cmake_minimum_required(VERSION 3.21)

# Keep the packer and compiler output out of the release.
file(REAL_PATH "${CMAKE_CURRENT_LIST_DIR}/.." root)
string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef id)
set(work "${root}/build/release-${id}")
set(output "${root}/dist/TaskbarNeko.exe")
if(EXISTS "${work}" OR IS_SYMLINK "${work}")
    message(FATAL_ERROR "Build directory already exists: ${work}")
endif()
file(MAKE_DIRECTORY "${root}/dist" "${work}")

execute_process(COMMAND "${CMAKE_COMMAND}" -S "${root}" -B "${work}" -A x64
                RESULT_VARIABLE result)
if(result EQUAL 0)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${work}" --config Release
                    --target TaskbarNeko --parallel RESULT_VARIABLE result)
endif()

# Replace the previous release only after every requested step succeeds.
if(result EQUAL 0)
    file(RENAME "${work}/Release/TaskbarNeko.exe" "${output}" RESULT result)
endif()
file(REAL_PATH "${work}" resolved)
if(resolved STREQUAL work)
    file(REMOVE_RECURSE "${work}")
endif()
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Could not publish ${output} (${result})")
endif()
message(STATUS "Built ${output}")
