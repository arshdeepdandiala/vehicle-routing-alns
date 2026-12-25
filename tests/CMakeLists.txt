add_executable(
  vrp_tests
  test_instance.cpp
  test_solution.cpp
  test_evaluator.cpp
  test_benchmark_solutions.cpp
  test_segment.cpp
  test_construct.cpp
  test_local_search.cpp
  test_alns.cpp
  test_bnp.cpp)
target_link_libraries(vrp_tests PRIVATE vrp vrp_options GTest::gtest_main)
target_compile_definitions(
  vrp_tests PRIVATE VRP_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
                    VRP_SOLOMON_DIR="${PROJECT_SOURCE_DIR}/data/solomon"
                    VRP_BKS_CSV="${PROJECT_SOURCE_DIR}/data/bks.csv")

include(GoogleTest)
gtest_discover_tests(vrp_tests)
