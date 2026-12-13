# Copyright 2026 Melexis NV
# SPDX-License-Identifier: MIT

# Verifies that `slang-format --dump-config` reports an invalid configuration
# file as an error. Configuration lookup is required, so FIXTURE_FLAGS (i.e.
# --no-config) is not used.

include(FixtureTest)

set(dir ${FIXTURE_BINARY_DIR}/DumpConfigInvalidFile)
file(REMOVE_RECURSE ${dir})
file(MAKE_DIRECTORY ${dir})
file(WRITE ${dir}/.slang-format "- IndentWidth\n")

execute_process(COMMAND ${FIXTURE_EXECUTABLE} --dump-config
                WORKING_DIRECTORY ${dir}
                RESULT_VARIABLE result
                OUTPUT_VARIABLE output
                ERROR_VARIABLE error)
if(NOT result EQUAL 1)
  message(FATAL_ERROR "Fixture exited with ${result}, expected 1: ${error}")
endif()

fixture_expect_empty("${output}")
if(NOT error MATCHES "\\.slang-format: configuration must be a YAML mapping")
  message(FATAL_ERROR "Fixture produced unexpected error: ${error}")
endif()
