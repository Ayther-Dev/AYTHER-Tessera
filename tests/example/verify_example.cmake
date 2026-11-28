cmake_minimum_required(VERSION 3.25)
foreach(required PRODUCER_BUILD EXAMPLE_SOURCE C_COMPILER CXX_COMPILER GENERATOR CONFIG)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "EXAMPLE_TEST_ARGUMENT_MISSING: ${required}")
    endif()
endforeach()

function(run_checked label)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result
        OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT "${result}" STREQUAL "0")
        message(FATAL_ERROR "${label}: ${result}\n${output}\n${error}")
    endif()
endfunction()

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef nonce)
file(REAL_PATH "${PRODUCER_BUILD}" producer_absolute)
set(work "${producer_absolute}/example-smoke-${nonce}")
set(prefix "${work}/prefix")
file(MAKE_DIRECTORY "${prefix}" "${work}/build")

run_checked(EXAMPLE_INSTALL_FAILED "${CMAKE_COMMAND}" --install "${PRODUCER_BUILD}"
    --config "${CONFIG}" --prefix "${prefix}")
run_checked(EXAMPLE_CONFIGURE_FAILED "${CMAKE_COMMAND}"
    -S "${EXAMPLE_SOURCE}" -B "${work}/build"
    -G "${GENERATOR}" "-DCMAKE_C_COMPILER=${C_COMPILER}"
    "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}" "-DCMAKE_BUILD_TYPE=${CONFIG}"
    "-DCMAKE_PREFIX_PATH=${prefix}"
    -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF -DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF)
run_checked(EXAMPLE_BUILD_FAILED "${CMAKE_COMMAND}" --build "${work}/build"
    --config "${CONFIG}" --parallel 1)

execute_process(COMMAND "${work}/build/hola_sesion.exe"
    WORKING_DIRECTORY "${work}"
    RESULT_VARIABLE run_rc OUTPUT_VARIABLE run_out ERROR_VARIABLE run_err)
if(NOT "${run_rc}" STREQUAL "0")
    message(FATAL_ERROR "EXAMPLE_RUN_FAILED: ${run_rc}\n${run_out}\n${run_err}")
endif()

set(ppm "${work}/hola_sesion.ppm")
if(NOT EXISTS "${ppm}")
    message(FATAL_ERROR "EXAMPLE_PPM_MISSING: ${ppm}")
endif()
file(SIZE "${ppm}" ppm_bytes)
if(NOT ppm_bytes EQUAL 781)
    message(FATAL_ERROR "EXAMPLE_PPM_SIZE_MISMATCH: expected 781, got ${ppm_bytes}")
endif()
file(READ "${ppm}" ppm_hex LIMIT 13 HEX)
# "P6\n16 16\n255\n" in hex is 50360a31362031360a3235350a
if(NOT ppm_hex STREQUAL "50360a31362031360a3235350a")
    message(FATAL_ERROR "EXAMPLE_PPM_HEADER_MISMATCH: got ${ppm_hex}")
endif()
file(SHA256 "${ppm}" ppm_sha256)
set(expected_sha256 "5059672f913ac094bfea51d7fad90941ecbbb299de11e83a9b658473b77bd0f7")
if(NOT ppm_sha256 STREQUAL expected_sha256)
    message(FATAL_ERROR "EXAMPLE_PPM_SHA256_MISMATCH: expected ${expected_sha256}, got ${ppm_sha256}")
endif()
