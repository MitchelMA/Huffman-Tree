file(GLOB absolute_tests_sources *.c)
set(test_name_sources)

foreach (_part ${absolute_tests_sources})
    get_filename_component(TName ${_part} NAME)
    list(APPEND test_name_sources ${TName})
endforeach()

message("available-test-files: ${test_name_sources}")

create_test_sourcelist(test_sourcelist ${PROJECT_NAME}-tests.c ${test_name_sources})

add_executable(${PROJECT_NAME}-tests ${test_sourcelist})

target_link_libraries(${PROJECT_NAME}-tests
    PUBLIC
    ${PROJECT_NAME}-static)

set_target_properties(${PROJECT_NAME}-tests
    PROPERTIES EXCLUDE_FROM_DEFAULT_BUILD_RELEASE TRUE)

foreach (_test ${test_name_sources})
    get_filename_component(TName ${_test} NAME_WE)
    add_test (NAME ${TName} COMMAND ${PROJECT_NAME}-tests ${TName})
endforeach()
