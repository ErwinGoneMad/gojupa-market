add_library(gojupa_b1_exchange INTERFACE)
target_include_directories(gojupa_b1_exchange INTERFACE
    "${PROJECT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

add_executable(gojupa_b1_bench
    src/b1_bench_main.cpp
)
target_link_libraries(gojupa_b1_bench PRIVATE gojupa_b1_exchange)
target_compile_options(gojupa_b1_bench PRIVATE -Wall -Wextra -Wpedantic)

add_executable(gojupa_b1_alloc
    src/b1_alloc_main.cpp
    src/b1_alloc_hooks.cpp
)
target_link_libraries(gojupa_b1_alloc PRIVATE gojupa_b1_exchange)
target_compile_options(gojupa_b1_alloc PRIVATE -Wall -Wextra -Wpedantic)

add_executable(gojupa_b1_selftest
    src/b1_selftest.cpp
)
target_link_libraries(gojupa_b1_selftest PRIVATE gojupa_b1_exchange)
target_compile_options(gojupa_b1_selftest PRIVATE -Wall -Wextra -Wpedantic)
