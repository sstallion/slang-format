# Copyright 2026 Melexis NV
# SPDX-License-Identifier: MIT

# Verifies `slang-format --dump-config > .slang-format`, where the shell
# truncates the configuration file before slang-format reads it. Configuration
# lookup is required, so FIXTURE_FLAGS (i.e. --no-config) is not used.

include(FixtureTest)

set(dir ${FIXTURE_BINARY_DIR}/DumpConfigEmptyFile)
file(REMOVE_RECURSE ${dir})
file(MAKE_DIRECTORY ${dir})
file(WRITE ${dir}/.slang-format "")

execute_process(COMMAND ${FIXTURE_EXECUTABLE} --dump-config
                WORKING_DIRECTORY ${dir}
                RESULT_VARIABLE result
                OUTPUT_VARIABLE output
                ERROR_VARIABLE error)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Fixture failed with exit code ${result}: ${error}")
endif()

execute_process(COMMAND ${FIXTURE_EXECUTABLE} --no-config --dump-config
                WORKING_DIRECTORY ${dir}
                OUTPUT_VARIABLE expected)
if(NOT output STREQUAL expected)
  message(FATAL_ERROR "Fixture produced unexpected output: ${output}")
endif()
