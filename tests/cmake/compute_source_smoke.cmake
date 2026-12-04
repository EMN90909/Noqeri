execute_process(COMMAND "${NOQERI}" compute-run "${SOURCE_ROOT}/tests/compute_elementwise.noqeri" affine 2 1,2 3,4
 RESULT_VARIABLE code OUTPUT_VARIABLE output ERROR_VARIABLE error OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT code EQUAL 0 OR NOT output STREQUAL "8,12")
 message(FATAL_ERROR "Compute source CPU failed: ${code} ${output} ${error}")
endif()
execute_process(COMMAND "${NOQERI}" compute-wgsl "${SOURCE_ROOT}/tests/compute_elementwise.noqeri" affine 2 "${OUTPUT_ROOT}/compute_elementwise.wgsl"
 RESULT_VARIABLE code OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT code EQUAL 0)
 message(FATAL_ERROR "Compute source WGSL failed: ${code} ${output} ${error}")
endif()
file(READ "${OUTPUT_ROOT}/compute_elementwise.wgsl" wgsl)
if(NOT wgsl MATCHES "fn nq_kernel_affine" OR NOT wgsl MATCHES "i >= 2u")
 message(FATAL_ERROR "Compute WGSL source contract missing")
endif()
