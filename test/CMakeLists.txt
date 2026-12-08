# Copyright 2026 atframework
echowithcolor(COLOR GREEN "-- Configure ${CMAKE_CURRENT_LIST_DIR}")
include("test.macro.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/test.build_bin.cmake")

file(
  GLOB_RECURSE
  PROJECT_TEST_SRC_LIST
  ${PROJECT_TEST_SRC_DIR}/*.h
  ${PROJECT_TEST_SRC_DIR}/*.hpp
  ${PROJECT_TEST_SRC_DIR}/*.c
  ${PROJECT_TEST_SRC_DIR}/*.cpp
  ${PROJECT_TEST_SRC_DIR}/*.cc
  ${PROJECT_TEST_SRC_DIR}/*.cxx)
source_group_by_dir(PROJECT_TEST_SRC_LIST)
# The framework (frame/) and the entry point (app/) come from atframework::test::main; only the actual
# test cases are compiled into this executable.
list(FILTER PROJECT_TEST_SRC_LIST EXCLUDE REGEX "/(frame|app|stress)/")
# Retained AC datasets include original upstream generators, not test translation units.
list(FILTER PROJECT_TEST_SRC_LIST EXCLUDE REGEX "/case/ac_automation_v2/")

# ============ test - coroutine test frame ============
if(PROJECT_ENABLE_UNITTEST OR BUILD_TESTING)
  atframe_add_test_executable(atframe_utils_unit_test ${PROJECT_TEST_SRC_LIST} LINK_TEST_MAIN)

  target_link_libraries(atframe_utils_unit_test ${PROJECT_NAME} ${ATFRAMEWORK_CMAKE_TOOLSET_THIRD_PARTY_XXHASH_LINK_NAME})
  target_compile_options(atframe_utils_unit_test PRIVATE ${COMPILER_STRICT_EXTRA_CFLAGS} ${COMPILER_STRICT_CFLAGS})

  add_test(NAME "atframe_utils.unit_test" COMMAND "$<TARGET_FILE:atframe_utils_unit_test>")
  set_tests_properties("atframe_utils.unit_test" PROPERTIES LABELS "atframe_utils;atframe_utils.unit_test")
  atframe_test_setup_run_environment("atframe_utils.unit_test" "${PROJECT_TEST_RUNTIME_OUTPUT_DIRECTORY}")
endif()

# ============ comprehensive multi-module stress tests ============
if(PROJECT_ENABLE_STRESS_TEST)
  file(
    GLOB_RECURSE
    PROJECT_STRESS_TEST_SRC_LIST
    ${PROJECT_TEST_SRC_DIR}/stress/*.h
    ${PROJECT_TEST_SRC_DIR}/stress/*.hpp
    ${PROJECT_TEST_SRC_DIR}/stress/*.c
    ${PROJECT_TEST_SRC_DIR}/stress/*.cpp
    ${PROJECT_TEST_SRC_DIR}/stress/*.cc
    ${PROJECT_TEST_SRC_DIR}/stress/*.cxx)
  source_group_by_dir(PROJECT_STRESS_TEST_SRC_LIST)

  atframe_add_test_executable(atframe_utils_stress_test ${PROJECT_STRESS_TEST_SRC_LIST} LINK_TEST_MAIN)

  target_link_libraries(atframe_utils_stress_test ${PROJECT_NAME}
                        ${ATFRAMEWORK_CMAKE_TOOLSET_THIRD_PARTY_XXHASH_LINK_NAME})
  target_compile_options(atframe_utils_stress_test PRIVATE ${COMPILER_STRICT_EXTRA_CFLAGS} ${COMPILER_STRICT_CFLAGS})

  add_test(NAME "atframe_utils.stress_test" COMMAND "$<TARGET_FILE:atframe_utils_stress_test>")
  set_tests_properties("atframe_utils.stress_test" PROPERTIES LABELS "atframe_utils.stress")
  atframe_test_setup_run_environment("atframe_utils.stress_test" "${PROJECT_TEST_RUNTIME_OUTPUT_DIRECTORY}")
endif()
