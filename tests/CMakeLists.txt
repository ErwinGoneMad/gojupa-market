add_executable(gojupa_tooling_smoke tooling_smoke.cpp)
add_test(NAME gojupa.tooling.scenario_trace COMMAND gojupa_tooling_smoke)
set_tests_properties(gojupa.tooling.scenario_trace PROPERTIES LABELS tooling)

# Only executable checks of the frozen behavior receive the acceptance label.
