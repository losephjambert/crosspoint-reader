add_executable(WriterCoreTest
  WriterBufferTest.cpp
  HidKeymapTest.cpp
  HidReportDecoderTest.cpp
  WriterKeyboardConfigTest.cpp
  WriterFilenameTest.cpp
  WriterBackupTypesTest.cpp
  WriterBackupJsonTest.cpp
  GitHubHttpPolicyTest.cpp
  GitHubApiParserTest.cpp
  ${REPO_ROOT}/src/writer/WriterBuffer.cpp
  ${REPO_ROOT}/src/writer/HidKeymap.cpp
  ${REPO_ROOT}/src/writer/HidReportDecoder.cpp
  ${REPO_ROOT}/src/writer/WriterKeyboardConfig.cpp
  ${REPO_ROOT}/src/writer/WriterFilename.cpp
  ${REPO_ROOT}/src/writer/WriterBackupTypes.cpp
  ${REPO_ROOT}/src/writer/WriterBackupSha256.cpp
  ${REPO_ROOT}/src/writer/WriterBackupJson.cpp
  ${REPO_ROOT}/src/network/GitHubHttpPolicy.cpp
  ${REPO_ROOT}/src/network/GitHubApiParser.cpp
  ${REPO_ROOT}/src/network/GitHubBase64.cpp
)

target_link_libraries(WriterCoreTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
  ArduinoJson
)

target_include_directories(WriterCoreTest PRIVATE
  ${REPO_ROOT}/lib/Memory
  ${REPO_ROOT}/src
  ${REPO_ROOT}/src/writer
)

gtest_discover_tests(WriterCoreTest)
