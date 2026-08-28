add_executable(DisplayPowerTest
  Ssd1677PowerPolicyTest.cpp
)

target_link_libraries(DisplayPowerTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(DisplayPowerTest)
