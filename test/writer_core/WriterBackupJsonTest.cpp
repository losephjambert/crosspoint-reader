#include <gtest/gtest.h>

#include <string>

#include "WriterBackupJson.h"

namespace {
using namespace WriterBackup;

File file(const std::string& name = "Draft.md") { return {name, 12, std::string(64, 'a'), std::string(40, 'b')}; }

Manifest manifest() {
  Manifest value;
  value.ancestryKnown = true;
  value.commit = std::string(40, 'c');
  value.files.push_back(file());
  return value;
}
}  // namespace

TEST(WriterBackupJson, StateRoundTrip) {
  State state;
  state.repository = {42, "owner", "repo", "main"};
  state.lastSuccessfulCommit = std::string(40, 'd');
  state.pendingChanges = true;
  state.lastResult = Result::NoWifi;
  std::string json;
  ASSERT_TRUE(WriterBackupJson::serializeState(state, json));
  EXPECT_EQ(json.find("access_token"), std::string::npos);

  State parsed;
  ASSERT_TRUE(WriterBackupJson::parseState(json, parsed));
  EXPECT_EQ(parsed.repository.id, state.repository.id);
  EXPECT_EQ(parsed.repository.owner, state.repository.owner);
  EXPECT_EQ(parsed.repository.name, state.repository.name);
  EXPECT_EQ(parsed.repository.defaultBranch, state.repository.defaultBranch);
  EXPECT_EQ(parsed.lastSuccessfulCommit, state.lastSuccessfulCommit);
  EXPECT_TRUE(parsed.pendingChanges);
  EXPECT_EQ(parsed.lastResult, Result::NoWifi);
}

TEST(WriterBackupJson, StateRejectsFutureSchemaAndInvalidBranch) {
  State state;
  EXPECT_FALSE(WriterBackupJson::parseState(
      R"({"schema":2,"provider":"github","repository":{},"pendingChanges":false})", state));
  EXPECT_FALSE(WriterBackupJson::parseState(
      R"({"schema":1,"provider":"github","repository":{"id":1,"owner":"o","name":"r","defaultBranch":"main","branch":"main"},"lastSuccessfulCommit":"","pendingChanges":false,"lastResult":"never"})",
      state));
}

TEST(WriterBackupJson, LocalManifestRoundTrip) {
  const Manifest expected = manifest();
  std::string json;
  ASSERT_TRUE(WriterBackupJson::serializeLocalManifest(expected, json));
  Manifest parsed;
  ASSERT_TRUE(WriterBackupJson::parseLocalManifest(json, parsed));
  EXPECT_TRUE(sameSnapshot(expected, parsed));
  EXPECT_EQ(parsed.commit, expected.commit);
  EXPECT_EQ(parsed.files[0].blobSha, expected.files[0].blobSha);
}

TEST(WriterBackupJson, RemoteManifestRoundTripOmitsLocalFields) {
  const Manifest expected = manifest();
  std::string json;
  ASSERT_TRUE(WriterBackupJson::serializeRemoteManifest(expected, json));
  EXPECT_EQ(json.find("blobSha"), std::string::npos);
  EXPECT_EQ(json.find("commit"), std::string::npos);
  Manifest parsed;
  ASSERT_TRUE(WriterBackupJson::parseRemoteManifest(json, parsed));
  EXPECT_TRUE(sameSnapshot(expected, parsed));
  EXPECT_TRUE(parsed.commit.empty());
  EXPECT_TRUE(parsed.files[0].blobSha.empty());
}

TEST(WriterBackupJson, ManifestRejectsMalformedAndUnsafeEntries) {
  Manifest parsed;
  EXPECT_FALSE(WriterBackupJson::parseRemoteManifest("{", parsed));
  EXPECT_FALSE(WriterBackupJson::parseRemoteManifest(
      R"({"schema":1,"format":"xteink-writer-backup","files":[{"name":"../x.md","bytes":1,"sha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}]})",
      parsed));
  EXPECT_FALSE(WriterBackupJson::parseRemoteManifest(R"({"schema":1,"format":"other","files":[]})", parsed));
}

TEST(WriterBackupJson, OperationRoundTrip) {
  Operation expected;
  expected.type = OperationType::Restore;
  expected.postAction = PostAction::Sleep;
  expected.closeReason = CloseReason::ManualSleep;
  expected.paused = true;
  expected.restorePhase = RestorePhase::Promote;
  expected.remoteCommit = std::string(40, 'd');
  expected.nextFile = 9;
  std::string json;
  ASSERT_TRUE(WriterBackupJson::serializeOperation(expected, json));
  Operation parsed;
  ASSERT_TRUE(WriterBackupJson::parseOperation(json, parsed));
  EXPECT_EQ(parsed.type, expected.type);
  EXPECT_EQ(parsed.postAction, expected.postAction);
  EXPECT_EQ(parsed.closeReason, expected.closeReason);
  EXPECT_TRUE(parsed.paused);
  EXPECT_EQ(parsed.restorePhase, expected.restorePhase);
  EXPECT_EQ(parsed.remoteCommit, expected.remoteCommit);
  EXPECT_EQ(parsed.nextFile, expected.nextFile);
}

TEST(WriterBackupJson, SourceOverrideIsExplicitAndBackupOnly) {
  Operation expected;
  expected.type = OperationType::Backup;
  expected.postAction = PostAction::Home;
  expected.closeReason = CloseReason::Manual;
  expected.useLocalAsSource = true;
  std::string json;
  ASSERT_TRUE(WriterBackupJson::serializeOperation(expected, json));
  Operation parsed;
  ASSERT_TRUE(WriterBackupJson::parseOperation(json, parsed));
  EXPECT_TRUE(parsed.useLocalAsSource);
  EXPECT_EQ(parsed.type, OperationType::Backup);
}

TEST(WriterBackupJson, OperationRejectsNoneAndOversizedProgress) {
  Operation operation;
  std::string json;
  EXPECT_FALSE(WriterBackupJson::serializeOperation(operation, json));
  EXPECT_FALSE(WriterBackupJson::parseOperation(
      R"({"schema":1,"operation":"restore","postAction":"home","closeReason":"manual","paused":false,"restorePhase":"download","remoteCommit":"","nextFile":65})",
      operation));
  EXPECT_FALSE(WriterBackupJson::parseOperation(
      R"({"schema":1,"operation":"backup","postAction":"home","closeReason":"manual","paused":false})", operation));
  EXPECT_FALSE(WriterBackupJson::parseOperation(
      R"({"schema":1,"operation":"backup","postAction":"home","closeReason":"manual","useLocalAsSource":false})",
      operation));
}
