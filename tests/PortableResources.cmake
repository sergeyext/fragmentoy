file(REMOVE_RECURSE "${TEST_ROOT}")
set(dist "${TEST_ROOT}/distribution space Юникод")
file(MAKE_DIRECTORY "${dist}" "${TEST_ROOT}/unrelated")
file(COPY "${TEST_EXECUTABLE}" DESTINATION "${dist}")
file(COPY "${RESOURCES}" DESTINATION "${dist}")
file(READ "${dist}/resources/assets.json" manifest)
# Only insert at the top level.
file(READ "${dist}/resources/assets.json" manifest)
string(REPLACE "Font 1" "portable-test-marker" manifest "${manifest}")
file(WRITE "${dist}/resources/assets.json" "${manifest}")
get_filename_component(name "${TEST_EXECUTABLE}" NAME)
execute_process(COMMAND "${CMAKE_COMMAND}" -E env FRAGMENTOY_PORTABLE_TEST=1
    "${dist}/${name}" --gtest_filter=AutomatedApplicationTest.RelocatedResources
    WORKING_DIRECTORY "${TEST_ROOT}/unrelated" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Relocated resources test failed: ${result}")
endif()
file(REMOVE "${dist}/resources/assets.json")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env FRAGMENTOY_PORTABLE_TEST=1
    "${dist}/${name}" --gtest_filter=AutomatedApplicationTest.MissingRelocatedResources
    WORKING_DIRECTORY "${TEST_ROOT}/unrelated" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Missing resources test failed: ${result}")
endif()
file(REMOVE_RECURSE "${TEST_ROOT}")
