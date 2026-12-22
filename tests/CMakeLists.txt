add_executable(gojupa_tooling_smoke tooling_smoke.cpp)
add_test(NAME gojupa.tooling.scenario_trace COMMAND gojupa_tooling_smoke)
set_tests_properties(gojupa.tooling.scenario_trace PROPERTIES LABELS tooling)

option(GOJUPA_BUILD_ACCEPTANCE_TESTS "Build the GoogleTest acceptance scenarios" ON)
if(NOT GOJUPA_BUILD_ACCEPTANCE_TESTS)
    return()
endif()

include(FetchContent)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG 063de7e9578f82b369302001269680b4b1553359 # v1.18.0
)
set(BUILD_GMOCK OFF)
set(INSTALL_GTEST OFF)
FetchContent_MakeAvailable(googletest)

add_library(gojupa_exchange INTERFACE)
target_include_directories(gojupa_exchange INTERFACE ${PROJECT_SOURCE_DIR}/src)

add_executable(gojupa_foundation unit/foundation.cpp)
target_link_libraries(gojupa_foundation PRIVATE gojupa_exchange GTest::gtest_main)
add_test(NAME gojupa.foundation COMMAND gojupa_foundation)
set_tests_properties(gojupa.foundation PROPERTIES LABELS foundation)

add_executable(gojupa_acceptance acceptance/slice_one.cpp)
target_include_directories(gojupa_acceptance PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gojupa_acceptance PRIVATE gojupa_exchange GTest::gtest_main)

# Register from source so CTest can list the cases before Exchange builds.
include(GoogleTest)
gtest_add_tests(TARGET gojupa_acceptance TEST_LIST acceptance_tests)
set_tests_properties(${acceptance_tests} PROPERTIES LABELS acceptance)

add_executable(gojupa_exchange_component unit/exchange_component.cpp)
target_include_directories(gojupa_exchange_component PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gojupa_exchange_component PRIVATE gojupa_exchange GTest::gtest_main)
gtest_add_tests(TARGET gojupa_exchange_component TEST_LIST component_tests)
set_tests_properties(${component_tests} PROPERTIES LABELS component)
