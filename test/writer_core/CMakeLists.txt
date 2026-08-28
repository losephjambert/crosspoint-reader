add_executable(WriterCoreTest
  WriterBufferTest.cpp
  HidKeymapTest.cpp
  HidReportDecoderTest.cpp
  WriterKeyboardConfigTest.cpp
  WriterFilenameTest.cpp
  WriterInputActivityTest.cpp
  ${REPO_ROOT}/src/writer/WriterBuffer.cpp
  ${REPO_ROOT}/src/writer/HidKeymap.cpp
  ${REPO_ROOT}/src/writer/HidReportDecoder.cpp
  ${REPO_ROOT}/src/writer/WriterKeyboardConfig.cpp
  ${REPO_ROOT}/src/writer/WriterFilename.cpp
)

target_link_libraries(WriterCoreTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

target_include_directories(WriterCoreTest PRIVATE
  ${REPO_ROOT}/lib/Memory
  ${REPO_ROOT}/src/writer
)

gtest_discover_tests(WriterCoreTest)
