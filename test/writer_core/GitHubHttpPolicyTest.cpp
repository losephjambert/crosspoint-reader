#include <gtest/gtest.h>

#include "network/GitHubHttpPolicy.h"

using GitHubHttpPolicy::Origin;

TEST(GitHubHttpPolicy, AllowsOnlyExactGitHubOriginsAndOAuthPaths) {
  EXPECT_EQ(GitHubHttpPolicy::originForUrl("https://github.com/login/device/code"), Origin::OAuth);
  EXPECT_EQ(GitHubHttpPolicy::originForUrl("https://github.com/login/oauth/access_token"), Origin::OAuth);
  EXPECT_EQ(GitHubHttpPolicy::originForUrl("https://api.github.com/user/installations?per_page=100"), Origin::Api);
  EXPECT_EQ(GitHubHttpPolicy::originForUrl("https://github.com/other"), Origin::Invalid);
  EXPECT_EQ(GitHubHttpPolicy::originForUrl("http://api.github.com/user"), Origin::Invalid);
  EXPECT_EQ(GitHubHttpPolicy::originForUrl("https://api.github.com.evil.test/user"), Origin::Invalid);
  EXPECT_EQ(GitHubHttpPolicy::originForUrl("https://api.github.com@evil.test/user"), Origin::Invalid);
  EXPECT_EQ(GitHubHttpPolicy::originForUrl("https://api.github.com/user#fragment"), Origin::Invalid);
  EXPECT_EQ(GitHubHttpPolicy::originForUrl("https://api.github.com/user\r\nAuthorization:x"), Origin::Invalid);
}

TEST(GitHubHttpPolicy, BearerTokensOnlyGoToApiOrigin) {
  EXPECT_TRUE(GitHubHttpPolicy::maySendAuthorization("https://api.github.com/user"));
  EXPECT_FALSE(GitHubHttpPolicy::maySendAuthorization("https://github.com/login/oauth/access_token"));
}

TEST(GitHubHttpPolicy, EncodesPathSegmentsAndForms) {
  EXPECT_EQ(GitHubHttpPolicy::percentEncodePathSegment("owner/name #1"), "owner%2Fname%20%231");
  EXPECT_EQ(GitHubHttpPolicy::formEncode("a b+c&d"), "a+b%2Bc%26d");
  EXPECT_EQ(GitHubHttpPolicy::percentEncodePathSegment("caf\xC3\xA9"), "caf%C3%A9");
}
