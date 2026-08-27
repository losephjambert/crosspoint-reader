#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "GitHubApiTypes.h"
#include "GitHubHttpTransport.h"

class GitHubBackupClient final {
 public:
  using ProgressCallback = std::function<void(const char* stage, size_t current, size_t total)>;

  explicit GitHubBackupClient(GitHubTransport& transport) : transport_(transport) {}

  GitHubClientError requestDeviceCode(const std::string& clientId, GitHubDeviceCode& code);
  GitHubClientError pollDeviceCode(const std::string& clientId, const std::string& deviceCode,
                                   GitHubTokenPollResult& result);
  GitHubClientError refreshAccessToken(const std::string& clientId, std::string& accessToken);
  GitHubClientError revokeStoredRefreshToken();
  GitHubClientError listRepositories(const std::string& accessToken, std::vector<GitHubRepository>& repositories);

  GitHubClientError backup(const std::string& accessToken, const std::atomic<bool>* cancelled = nullptr,
                           ProgressCallback progress = nullptr, bool useLocalAsSource = false);
  GitHubClientError restore(const std::string& accessToken, const std::atomic<bool>* cancelled = nullptr,
                            ProgressCallback progress = nullptr);

  static WriterBackup::Result backupResultForError(GitHubClientError error);

 private:
  struct RemoteSnapshot;

  GitHubTransport::Response api(GitHubTransport::Method method, const std::string& path, const std::string& accessToken,
                                std::string body = {}, size_t responseLimit = 32 * 1024,
                                const char* accept = "application/vnd.github+json",
                                const std::atomic<bool>* cancelled = nullptr);
  GitHubClientError fetchRemote(const WriterBackup::Repository& repository, const std::string& accessToken,
                                RemoteSnapshot& remote, const std::atomic<bool>* cancelled);
  GitHubClientError fetchAtCommit(const WriterBackup::Repository& repository, const std::string& accessToken,
                                  const std::string& commit, RemoteSnapshot& remote,
                                  const std::atomic<bool>* cancelled);
  GitHubClientError resolveRepository(WriterBackup::State& state, const std::string& accessToken,
                                      const std::atomic<bool>* cancelled);
  GitHubClientError scanLocal(WriterBackup::Manifest& local, const ProgressCallback& progress,
                              const std::atomic<bool>* cancelled);
  GitHubClientError verifyRemoteContents(const WriterBackup::Repository& repository, const std::string& accessToken,
                                         const RemoteSnapshot& remote, const ProgressCallback& progress,
                                         const std::atomic<bool>* cancelled);

  GitHubTransport& transport_;
};
