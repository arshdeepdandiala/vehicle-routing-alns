add_executable(vrp_bench bench_moves.cpp)
target_link_libraries(vrp_bench PRIVATE vrp vrp_options benchmark::benchmark_main)
target_compile_definitions(vrp_bench PRIVATE VRP_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data")
