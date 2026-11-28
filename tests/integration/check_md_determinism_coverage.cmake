execute_process(
    COMMAND "${BINARY}" --list-roms
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE actual_raw
    OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "--list-roms failed with exit code ${rc}")
endif()

string(REPLACE "\r\n" "\n" actual_norm "${actual_raw}")
string(REPLACE "\n" ";" actual_list "${actual_norm}")
if(NOT actual_list STREQUAL EXPECTED_ROMS)
    message(FATAL_ERROR
        "md_determinism ROM list mismatch.\n"
        "  Expected (CMake): ${EXPECTED_ROMS}\n"
        "  Actual (--list-roms): ${actual_list}")
endif()
