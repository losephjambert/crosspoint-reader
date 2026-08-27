#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "writer/WriterBackupTypes.h"

enum class GitHubClientError : uint8_t {
  None,
  Cancelled,
  InvalidConfiguration,
  Network,
  Authentication,
  RepositoryUnavailable,
  RateLimited,
  RemoteChanged,
  InvalidResponse,
  LocalStorage,
  NoWifi,
};

struct GitHubDeviceCode {
  std::string deviceCode;
  std::string userCode;
  std::string verificationUri;
  uint32_t expiresIn = 0;
  uint32_t interval = 0;
};

struct GitHubTokens {
  std::string accessToken;
  std::string refreshToken;
  uint32_t expiresIn = 0;
  uint32_t refreshExpiresIn = 0;
};

enum class GitHubTokenPollStatus : uint8_t { Success, Pending, SlowDown, Expired, Denied, Failed };

struct GitHubTokenPollResult {
  GitHubTokenPollStatus status = GitHubTokenPollStatus::Failed;
  GitHubTokens tokens;
};

struct GitHubRepository {
  WriterBackup::Repository repository;
  bool isPrivate = false;
  bool archived = false;
  bool canPush = false;
};

struct GitHubTreeEntry {
  std::string path;
  std::string type;
  std::string sha;
  uint32_t size = 0;
};
