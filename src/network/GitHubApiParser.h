#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "GitHubApiTypes.h"

namespace GitHubApiParser {

bool parseDeviceCode(const std::string& json, GitHubDeviceCode& code);
bool parseTokenPoll(const std::string& json, GitHubTokenPollResult& result);
bool parseInstallationIds(const std::string& json, std::vector<uint64_t>& ids);
bool parseRepository(const std::string& json, GitHubRepository& repository);
bool parseRepositories(const std::string& json, std::vector<GitHubRepository>& repositories);
bool parseObjectSha(const std::string& json, std::string& sha);
bool parseCommitTreeSha(const std::string& json, std::string& sha);
bool parseTree(const std::string& json, std::vector<GitHubTreeEntry>& entries, size_t maximumEntries = 128);

}  // namespace GitHubApiParser
