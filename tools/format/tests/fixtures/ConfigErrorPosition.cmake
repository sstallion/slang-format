# Copyright 2026 Melexis NV
# SPDX-License-Identifier: MIT

# Verifies that an invalid value in a configuration file is reported at its
# line and column in the file, including comments and empty lines.
# Configuration lookup is required, so FIXTURE_FLAGS (i.e. --no-config) is not
# used.

include(FixtureTest)

set(dir ${FIXTURE_BINARY_DIR}/ConfigErrorPosition)
file(REMOVE_RECURSE ${dir})
file(MAKE_DIRECTORY ${dir})
file(WRITE ${dir}/.slang-format "# Project style\n\nIndentWidth:   -1   # Comment\n")

execute_process(COMMAND ${FIXTURE_EXECUTABLE} --dump-config
                WORKING_DIRECTORY ${dir}
                RESULT_VARIABLE result
                OUTPUT_VARIABLE output
                ERROR_VARIABLE error)
if(NOT result EQUAL 1)
  message(FATAL_ERROR "Fixture exited with ${result}, expected 1: ${error}")
endif()

fixture_expect_empty("${output}")
if(NOT error MATCHES "\\.slang-format:3:16: invalid value for IndentWidth: expected an unsigned integer, got '-1'")
  message(FATAL_ERROR "Fixture produced unexpected error: ${error}")
endif()
