#include <gtest/gtest.h>

#include "network/GitHubApiParser.h"
#include "network/GitHubBase64.h"

TEST(GitHubBase64, StandardVectors) {
  EXPECT_EQ(GitHubBase64::encode(nullptr, 0), "");
  EXPECT_EQ(GitHubBase64::encode(reinterpret_cast<const uint8_t*>("f"), 1), "Zg==");
  EXPECT_EQ(GitHubBase64::encode(reinterpret_cast<const uint8_t*>("fo"), 2), "Zm8=");
  EXPECT_EQ(GitHubBase64::encode(reinterpret_cast<const uint8_t*>("foo"), 3), "Zm9v");
  EXPECT_EQ(GitHubBase64::encode(reinterpret_cast<const uint8_t*>("foobar"), 6), "Zm9vYmFy");
  std::string chunked;
  ASSERT_TRUE(GitHubBase64::appendEncoded(chunked, reinterpret_cast<const uint8_t*>("foo"), 3));
  ASSERT_TRUE(GitHubBase64::appendEncoded(chunked, reinterpret_cast<const uint8_t*>("bar"), 3));
  EXPECT_EQ(chunked, "Zm9vYmFy");
  EXPECT_FALSE(GitHubBase64::appendEncoded(chunked, nullptr, 1));
}

TEST(GitHubApiParser, DeviceCodeValidatesFixedOriginAndBounds) {
  GitHubDeviceCode code;
  ASSERT_TRUE(GitHubApiParser::parseDeviceCode(
      R"({"device_code":"device","user_code":"ABCD-EFGH","verification_uri":"https://github.com/login/device","expires_in":900,"interval":5})",
      code));
  EXPECT_EQ(code.userCode, "ABCD-EFGH");
  EXPECT_FALSE(GitHubApiParser::parseDeviceCode(
      R"({"device_code":"device","user_code":"ABCD-EFGH","verification_uri":"https://evil.test/device","expires_in":900,"interval":5})",
      code));
  EXPECT_FALSE(GitHubApiParser::parseDeviceCode(
      R"({"device_code":"device","user_code":"ABCD-EFGH","verification_uri":"https://github.com/login/device","expires_in":900,"interval":0})",
      code));
}

TEST(GitHubApiParser, TokenPollStatesAndTokens) {
  GitHubTokenPollResult result;
  ASSERT_TRUE(GitHubApiParser::parseTokenPoll(R"({"error":"authorization_pending"})", result));
  EXPECT_EQ(result.status, GitHubTokenPollStatus::Pending);
  ASSERT_TRUE(GitHubApiParser::parseTokenPoll(R"({"error":"slow_down"})", result));
  EXPECT_EQ(result.status, GitHubTokenPollStatus::SlowDown);
  ASSERT_TRUE(GitHubApiParser::parseTokenPoll(
      R"({"access_token":"ghu_access","expires_in":28800,"refresh_token":"ghr_refresh","refresh_token_expires_in":15897600})",
      result));
  EXPECT_EQ(result.status, GitHubTokenPollStatus::Success);
  EXPECT_EQ(result.tokens.refreshToken, "ghr_refresh");
  EXPECT_FALSE(GitHubApiParser::parseTokenPoll(
      R"({"access_token":"bad token","expires_in":28800,"refresh_token":"ghr_refresh","refresh_token_expires_in":15897600})",
      result));
}

TEST(GitHubApiParser, InstallationsRejectDuplicates) {
  std::vector<uint64_t> ids;
  ASSERT_TRUE(GitHubApiParser::parseInstallationIds(R"({"installations":[{"id":1},{"id":2}]})", ids));
  EXPECT_EQ(ids, (std::vector<uint64_t>{1, 2}));
  EXPECT_FALSE(GitHubApiParser::parseInstallationIds(R"({"installations":[{"id":1},{"id":1}]})", ids));
}

TEST(GitHubApiParser, RepositoriesParsePermissionsForFiltering) {
  std::vector<GitHubRepository> repositories;
  ASSERT_TRUE(GitHubApiParser::parseRepositories(
      R"({"repositories":[{"id":7,"name":"backup","owner":{"login":"owner"},"default_branch":"main","private":true,"archived":false,"permissions":{"push":true}}]})",
      repositories));
  ASSERT_EQ(repositories.size(), 1u);
  EXPECT_TRUE(repositories[0].repository.valid());
  EXPECT_TRUE(repositories[0].isPrivate);
  EXPECT_TRUE(repositories[0].canPush);
}

TEST(GitHubApiParser, RepositoriesSkipUninitializedEntriesWithoutHidingValidOnes) {
  std::vector<GitHubRepository> repositories;
  ASSERT_TRUE(GitHubApiParser::parseRepositories(
      R"({"repositories":[{"id":6,"name":"empty","owner":{"login":"owner"},"default_branch":null,"private":true,"archived":false,"permissions":{"push":true}},{"id":7,"name":"backup","owner":{"login":"owner"},"default_branch":"main","private":true,"archived":false,"permissions":{"push":true}}]})",
      repositories));
  ASSERT_EQ(repositories.size(), 1u);
  EXPECT_EQ(repositories[0].repository.id, 7u);
}

TEST(GitHubApiParser, SingleRepositoryPreservesImmutableIdentity) {
  GitHubRepository repository;
  ASSERT_TRUE(GitHubApiParser::parseRepository(
      R"({"id":99,"name":"renamed","owner":{"login":"new-owner"},"default_branch":"trunk","private":true,"archived":false,"permissions":{"push":true}})",
      repository));
  EXPECT_EQ(repository.repository.id, 99u);
  EXPECT_EQ(repository.repository.owner, "new-owner");
  EXPECT_EQ(repository.repository.name, "renamed");
  EXPECT_EQ(repository.repository.defaultBranch, "trunk");
  EXPECT_TRUE(repository.isPrivate);
  EXPECT_TRUE(repository.canPush);
}

TEST(GitHubApiParser, ShasAndTreesAreStrict) {
  const std::string sha(40, 'a');
  std::string parsedSha;
  EXPECT_TRUE(GitHubApiParser::parseObjectSha("{\"object\":{\"sha\":\"" + sha + "\"}}", parsedSha));
  EXPECT_TRUE(GitHubApiParser::parseCommitTreeSha("{\"tree\":{\"sha\":\"" + sha + "\"}}", parsedSha));
  std::vector<GitHubTreeEntry> entries;
  EXPECT_TRUE(GitHubApiParser::parseTree(
      "{\"truncated\":false,\"tree\":[{\"path\":\"Writer\",\"type\":\"tree\",\"sha\":\"" + sha + "\"}]}", entries));
  EXPECT_FALSE(GitHubApiParser::parseTree("{\"truncated\":true,\"tree\":[]}", entries));
  EXPECT_FALSE(GitHubApiParser::parseTree(
      "{\"truncated\":false,\"tree\":[{\"path\":\"x\",\"type\":\"commit\",\"sha\":\"" + sha + "\"}]}", entries));
}
