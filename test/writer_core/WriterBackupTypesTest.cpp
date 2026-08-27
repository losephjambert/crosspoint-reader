#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "WriterBackupSha256.h"
#include "WriterBackupTypes.h"

namespace {
using namespace WriterBackup;

File file(std::string name, uint32_t bytes, char hash = 'a', char blob = 'b') {
  return {std::move(name), bytes, std::string(64, hash), std::string(40, blob)};
}

Manifest manifest(std::initializer_list<File> files) {
  Manifest value;
  value.ancestryKnown = true;
  value.commit = std::string(40, 'c');
  value.files.assign(files);
  return value;
}
}  // namespace

TEST(WriterBackupSha256, StandardVectors) {
  WriterBackupSha256 empty;
  EXPECT_EQ(empty.finishHex(), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

  WriterBackupSha256 abc;
  abc.update("a", 1);
  abc.update("bc", 2);
  EXPECT_EQ(abc.finishHex(), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

  std::string longValue(1000, 'a');
  WriterBackupSha256 longHash;
  longHash.update(longValue.data(), longValue.size());
  EXPECT_EQ(longHash.finishHex(), "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
}

TEST(WriterBackupTypes, RepositoryValidation) {
  Repository repository{42, "owner-name", "writer.backup", "main"};
  EXPECT_TRUE(repository.valid());
  repository.id = 0;
  EXPECT_FALSE(repository.valid());
  repository.id = 42;
  repository.owner = "owner/name";
  EXPECT_FALSE(repository.valid());
  repository.owner = "owner";
  repository.defaultBranch = "bad..branch";
  EXPECT_FALSE(repository.valid());
}

TEST(WriterBackupTypes, EnumNamesRoundTrip) {
  for (const Result expected :
       {Result::Never, Result::Success, Result::Pending, Result::NoWifi, Result::Cancelled,
        Result::AuthenticationRequired, Result::RepositoryUnavailable, Result::RateLimited, Result::RemoteChanged,
        Result::TlsError, Result::NetworkError, Result::InvalidRemote, Result::StorageError, Result::LowBattery}) {
    Result parsed = Result::Never;
    EXPECT_TRUE(parseResult(resultName(expected), parsed));
    EXPECT_EQ(parsed, expected);
  }
  Result result = Result::Never;
  EXPECT_FALSE(parseResult("future_result", result));
}

TEST(WriterBackupTypes, FilenameValidation) {
  EXPECT_TRUE(isValidDraftFilename("Draft-001.md"));
  EXPECT_TRUE(isValidDraftFilename("Caf\xC3\xA9.md"));
  EXPECT_FALSE(isValidDraftFilename(".secret.md"));
  EXPECT_FALSE(isValidDraftFilename("../escape.md"));
  EXPECT_FALSE(isValidDraftFilename("folder/draft.md"));
  EXPECT_FALSE(isValidDraftFilename("draft.MD"));
  EXPECT_FALSE(isValidDraftFilename("draft.md "));
  EXPECT_FALSE(isValidDraftFilename("CON.md"));
  EXPECT_FALSE(isValidDraftFilename("LPT9.notes.md"));
  EXPECT_FALSE(isValidDraftFilename(std::string("bad\xC0\xAF.md", 8)));
  EXPECT_FALSE(isValidDraftFilename(std::string(121, 'a') + ".md"));
}

TEST(WriterBackupTypes, TokenValidationIsBoundedAndLogSafe) {
  EXPECT_TRUE(isValidToken("ghr_example-token_123"));
  EXPECT_FALSE(isValidToken(""));
  EXPECT_FALSE(isValidToken("token with space"));
  EXPECT_FALSE(isValidToken("token\nnewline"));
  EXPECT_FALSE(isValidToken("quote\"token"));
  EXPECT_FALSE(isValidToken("slash\\token"));
  EXPECT_FALSE(isValidToken(std::string(MAX_TOKEN_BYTES + 1, 'x')));
}

TEST(WriterBackupTypes, ManifestRejectsUnknownAndBadBounds) {
  Manifest unknown;
  EXPECT_FALSE(validateManifest(unknown));

  auto value = manifest({file("A.md", 1)});
  EXPECT_TRUE(validateManifest(value, true));
  value.files[0].bytes = MAX_FILE_BYTES + 1;
  EXPECT_FALSE(validateManifest(value));
  value = manifest({file("A.md", 1)});
  value.files[0].sha256 = "short";
  EXPECT_FALSE(validateManifest(value));
  value = manifest({file("A.md", 1)});
  value.files[0].blobSha.clear();
  EXPECT_TRUE(validateManifest(value));
  EXPECT_FALSE(validateManifest(value, true));
}

TEST(WriterBackupTypes, ManifestRejectsDuplicateAndCaseCollision) {
  EXPECT_FALSE(validateManifest(manifest({file("Same.md", 1), file("Same.md", 1)})));
  EXPECT_FALSE(validateManifest(manifest({file("Same.md", 1), file("same.md", 1)})));
}

TEST(WriterBackupTypes, SameSnapshotIgnoresOrderCommitAndBlobIdentity) {
  auto left = manifest({file("B.md", 2, 'b', '1'), file("A.md", 1, 'a', '2')});
  auto right = manifest({file("A.md", 1, 'a', '3'), file("B.md", 2, 'b', '4')});
  right.commit = std::string(40, 'd');
  EXPECT_TRUE(sameSnapshot(left, right));
  right.files[0].bytes = 2;
  EXPECT_FALSE(sameSnapshot(left, right));
}

TEST(WriterBackupTypes, ManagedSnapshotRequiresExactBlobIdentity) {
  const auto left = manifest({file("A.md", 1, 'a', '1')});
  auto right = manifest({file("A.md", 1, 'a', '1')});
  EXPECT_TRUE(sameManagedSnapshot(left, right));
  right.files[0].blobSha = std::string(40, '2');
  EXPECT_TRUE(sameSnapshot(left, right));
  EXPECT_FALSE(sameManagedSnapshot(left, right));
}

TEST(WriterBackupTypes, PlanCreatesUpdatesAndRemoves) {
  const auto local = manifest({file("New.md", 1, 'a'), file("Changed.md", 3, 'c')});
  const auto remote = manifest({file("Changed.md", 2, 'b'), file("Removed.md", 4, 'd')});
  const Plan plan = buildPlan(local, remote, true);
  ASSERT_EQ(plan.status, PlanStatus::Ready);
  ASSERT_EQ(plan.changes.size(), 3u);
  EXPECT_EQ(std::count_if(plan.changes.begin(), plan.changes.end(),
                          [](const Change& change) { return change.type == ChangeType::Put; }),
            2);
  EXPECT_EQ(std::count_if(plan.changes.begin(), plan.changes.end(),
                          [](const Change& change) { return change.type == ChangeType::Remove; }),
            1);
}

TEST(WriterBackupTypes, PlanNoOp) {
  const auto value = manifest({file("Same.md", 5)});
  EXPECT_EQ(buildPlan(value, value, true).status, PlanStatus::NoChanges);
}

TEST(WriterBackupTypes, UnknownAncestryNeverDeletesOrOverwritesRemote) {
  const auto local = manifest({file("Local.md", 1)});
  const auto remote = manifest({file("Cloud.md", 1)});
  const Plan plan = buildPlan(local, remote, false);
  EXPECT_EQ(plan.status, PlanStatus::UnknownAncestry);
  EXPECT_TRUE(plan.changes.empty());
}

TEST(WriterBackupTypes, InitialEmptyRemoteMayBePopulatedWithoutDeleteAuthority) {
  const auto local = manifest({file("Local.md", 1)});
  const auto remote = manifest({});
  const Plan plan = buildPlan(local, remote, false);
  ASSERT_EQ(plan.status, PlanStatus::Ready);
  ASSERT_EQ(plan.changes.size(), 1u);
  EXPECT_EQ(plan.changes[0].type, ChangeType::Put);
}

TEST(WriterBackupTypes, AtomicRecoveryPrefersCommittedThenTemporaryThenBackup) {
  EXPECT_EQ(chooseAtomicRecoverySource(true, true, true), AtomicRecoverySource::Current);
  EXPECT_EQ(chooseAtomicRecoverySource(false, true, true), AtomicRecoverySource::Temporary);
  EXPECT_EQ(chooseAtomicRecoverySource(false, false, true), AtomicRecoverySource::Backup);
  EXPECT_EQ(chooseAtomicRecoverySource(false, false, false), AtomicRecoverySource::Missing);
}

TEST(WriterBackupTypes, RemoteDecisionAdoptsIdempotentSuccess) {
  const auto desired = manifest({file("A.md", 1)});
  auto remote = desired;
  remote.commit = std::string(40, 'd');
  EXPECT_EQ(decideRemote(true, std::string(40, 'c'), nullptr, remote.commit, remote, desired, false),
            RemoteDecision::VerifyDesired);
  EXPECT_EQ(decideRemote(true, remote.commit, nullptr, remote.commit, remote, desired, false),
            RemoteDecision::AdoptDesired);
  EXPECT_EQ(decideRemote(true, std::string(40, 'c'), &remote, remote.commit, remote, desired, false),
            RemoteDecision::AdoptDesired);
}

TEST(WriterBackupTypes, RemoteDecisionRejectsManifestThatHidesChangedBlob) {
  const auto previous = manifest({file("A.md", 1, 'a', '1')});
  auto remote = previous;
  remote.files[0].blobSha = std::string(40, '2');
  const auto desired = manifest({file("A.md", 2, 'b', '3')});
  EXPECT_EQ(decideRemote(true, std::string(40, 'c'), &previous, std::string(40, 'd'), remote, desired, false),
            RemoteDecision::Conflict);
}

TEST(WriterBackupTypes, RemoteDecisionUsesRecordedHeadOrEquivalentManagedSnapshot) {
  const auto previous = manifest({file("A.md", 1)});
  const auto desired = manifest({file("A.md", 2, 'b')});
  const std::string previousHead(40, 'c');
  EXPECT_EQ(decideRemote(true, previousHead, nullptr, previousHead, previous, desired, false),
            RemoteDecision::SafeUpdate);
  EXPECT_EQ(decideRemote(true, previousHead, &previous, std::string(40, 'd'), previous, desired, false),
            RemoteDecision::SafeUpdate);
}

TEST(WriterBackupTypes, RemoteDecisionRefusesUnknownChangesAndDeletedBranch) {
  const auto previous = manifest({file("A.md", 1)});
  const auto remote = manifest({file("Cloud.md", 1)});
  const auto desired = manifest({file("Local.md", 1)});
  const auto empty = manifest({});
  EXPECT_EQ(decideRemote(true, std::string(40, 'c'), &previous, std::string(40, 'd'), remote, desired, false),
            RemoteDecision::Conflict);
  EXPECT_EQ(decideRemote(false, std::string(40, 'c'), &previous, {}, empty, desired, false), RemoteDecision::Conflict);
  EXPECT_EQ(decideRemote(false, {}, nullptr, {}, empty, desired, false), RemoteDecision::InitialUpdate);
  EXPECT_EQ(decideRemote(true, {}, nullptr, std::string(40, 'd'), remote, desired, true), RemoteDecision::SafeUpdate);
}

TEST(WriterBackupTypes, DisplayStatusPrioritizesActionableFailures) {
  EXPECT_EQ(displayStatus(nullptr), DisplayStatus::SetUp);
  State state;
  state.repository = {1, "owner", "repo", "main"};
  state.lastResult = Result::Success;
  EXPECT_EQ(displayStatus(&state), DisplayStatus::BackedUp);
  state.pendingChanges = true;
  state.lastResult = Result::NoWifi;
  EXPECT_EQ(displayStatus(&state), DisplayStatus::NoWifi);
  state.lastResult = Result::AuthenticationRequired;
  EXPECT_EQ(displayStatus(&state), DisplayStatus::Reconnect);
  state.lastResult = Result::RemoteChanged;
  EXPECT_EQ(displayStatus(&state), DisplayStatus::RemoteChanged);
}
