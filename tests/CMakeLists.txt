add_executable(isscore_tests
  main.cpp
  test_element_source.cpp
  test_elements.cpp
  test_geodesy.cpp
  test_map.cpp
  test_options.cpp
  test_passes.cpp
  test_report.cpp
  test_sgp4.cpp
  test_time.cpp)
target_compile_options(isscore_tests PRIVATE ${ISSCORE_WARNINGS})
target_link_libraries(isscore_tests PRIVATE isscore_lib)
add_test(NAME isscore_tests COMMAND isscore_tests)
