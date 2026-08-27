#include "GitHubBackupClient.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

#include "GitHubApiParser.h"
#include "GitHubBase64.h"
#include "GitHubHttpPolicy.h"
#include "writer/GitHubTokenStore.h"
#include "writer/WriterBackupJson.h"
#include "writer/WriterBackupSha256.h"
#include "writer/WriterBackupStore.h"
#include "writer/WriterDocumentStore.h"

// HalStorage's legacy macro is still avoided here so storage I/O is explicit.
#undef Storage

namespace {
using namespace WriterBackup;

constexpr char MODULE[] = "GHBACKUP";
constexpr char API_ROOT[] = "https://api.github.com";
constexpr char OAUTH_DEVICE_URL[] = "https://github.com/login/device/code";
constexpr char OAUTH_TOKEN_URL[] = "https://github.com/login/oauth/access_token";
constexpr char REMOTE_MANIFEST_NAME[] = ".xteink-backup.json";
constexpr size_t REMOTE_MANIFEST_LIMIT = 24 * 1024;
constexpr size_t TREE_RESPONSE_LIMIT = 96 * 1024;
constexpr uint64_t RESTORE_FREE_SPACE_MARGIN = 64 * 1024;

bool cancelled(const std::atomic<bool>* flag) { return flag && flag->load(std::memory_order_relaxed); }

void eraseSecret(std::string& value) {
  if (!value.empty()) std::fill(value.begin(), value.end(), '\0');
  value.clear();
}

std::string repositoryRoot(const Repository& repository) {
  return "/repos/" + GitHubHttpPolicy::percentEncodePathSegment(repository.owner) + "/" +
         GitHubHttpPolicy::percentEncodePathSegment(repository.name);
}

bool serialize(const JsonDocument& document, std::string& json) {
  json.clear();
  json.reserve(measureJson(document) + 1);
  return serializeJson(document, json) != 0;
}

GitHubClientError transportError(const GitHubTransport::Response& response) {
  if (response.error == GitHubTransport::Error::Cancelled) return GitHubClientError::Cancelled;
  if (!response.transportOk()) return GitHubClientError::Network;
  if (response.status == 401) return GitHubClientError::Authentication;
  if (response.status == 403 || response.status == 429) return GitHubClientError::RateLimited;
  if (response.status == 404) return GitHubClientError::RepositoryUnavailable;
  if (response.status == 409 || response.status == 422) return GitHubClientError::RemoteChanged;
  if (response.status == 408 || response.status >= 500) return GitHubClientError::Network;
  return GitHubClientError::InvalidResponse;
}

void beginBlobBody(std::string& body, const size_t bytes) {
  body.clear();
  body.reserve(40 + GitHubBase64::encodedLength(bytes));
  body = "{\"content\":\"";
}

void finishBlobBody(std::string& body) { body += "\",\"encoding\":\"base64\"}"; }

bool buildBlobBody(const uint8_t* bytes, const size_t length, std::string& body) {
  beginBlobBody(body, length);
  if (!GitHubBase64::appendEncoded(body, bytes, length)) return false;
  finishBlobBody(body);
  return true;
}

bool buildFileBlobBody(const std::string& path, const size_t expectedBytes, std::string& body) {
  HalFile file;
  if (!HalStorage::getInstance().openFileForRead(MODULE, path, file)) return false;
  const size_t size = file.fileSize();
  if (size != expectedBytes || size > MAX_FILE_BYTES) {
    file.close();
    return false;
  }
  beginBlobBody(body, size);
  uint8_t buffer[1023];  // Divisible by 3 so independently encoded full chunks concatenate correctly.
  size_t total = 0;
  while (total < size) {
    const size_t wanted = std::min(sizeof(buffer), size - total);
    const int count = file.read(buffer, wanted);
    if (count < 0 || static_cast<size_t>(count) != wanted ||
        !GitHubBase64::appendEncoded(body, buffer, static_cast<size_t>(count))) {
      file.close();
      body.clear();
      return false;
    }
    total += static_cast<size_t>(count);
  }
  file.close();
  finishBlobBody(body);
  return true;
}

bool hashFile(const std::string& path, uint32_t& bytes, std::string& hash) {
  HalFile file;
  if (!HalStorage::getInstance().openFileForRead(MODULE, path, file)) return false;
  const size_t size = file.fileSize();
  if (size > MAX_FILE_BYTES) {
    file.close();
    return false;
  }
  WriterBackupSha256 sha;
  uint8_t buffer[1024];
  size_t total = 0;
  while (total < size) {
    const size_t wanted = std::min(sizeof(buffer), size - total);
    const int count = file.read(buffer, wanted);
    if (count <= 0) {
      file.close();
      return false;
    }
    sha.update(buffer, static_cast<size_t>(count));
    total += static_cast<size_t>(count);
  }
  file.close();
  bytes = static_cast<uint32_t>(size);
  hash = sha.finishHex();
  return true;
}

bool writerDirectoryIsEmpty() {
  auto directory = HalStorage::getInstance().open(WriterDocumentStore::DOCUMENT_DIRECTORY);
  if (!directory || !directory.isDirectory()) return false;
  directory.rewindDirectory();
  for (auto entry = directory.openNextFile(); entry; entry = directory.openNextFile()) {
    // Restore refuses every pre-existing file, including hidden atomic-save
    // remnants and non-Markdown files that the normal Drafts list ignores.
    return false;
  }
  return true;
}

bool hasRestoreSpace(const Manifest& manifest) {
  uint64_t required = RESTORE_FREE_SPACE_MARGIN;
  for (const auto& file : manifest.files) required += file.bytes;
  const uint64_t total = HalStorage::getInstance().totalBytes();
  const uint64_t used = HalStorage::getInstance().usedBytes();
  return total != 0 && used <= total && total - used >= required;
}

std::string draftPath(const std::string& name) {
  return std::string(WriterDocumentStore::DOCUMENT_DIRECTORY) + "/" + name;
}
std::string restorePath(const std::string& name) {
  return std::string(WriterBackupStore::RESTORE_DIRECTORY) + "/" + name;
}

const GitHubTreeEntry* findEntry(const std::vector<GitHubTreeEntry>& entries, const std::string& path,
                                 const char* type = nullptr) {
  const auto found = std::find_if(entries.begin(), entries.end(), [&path, type](const GitHubTreeEntry& entry) {
    return entry.path == path && (!type || entry.type == type);
  });
  return found == entries.end() ? nullptr : &*found;
}

}  // namespace

struct GitHubBackupClient::RemoteSnapshot {
  bool branchExists = false;
  bool writerTreeExists = false;
  bool manifestExists = false;
  bool integrityMismatch = false;
  std::string head;
  std::string rootTree;
  std::string writerTree;
  Manifest manifest;
  std::vector<GitHubTreeEntry> writerEntries;
};

GitHubTransport::Response GitHubBackupClient::api(const GitHubTransport::Method method, const std::string& path,
                                                  const std::string& accessToken, std::string body,
                                                  const size_t responseLimit, const char* accept,
                                                  const std::atomic<bool>* cancelledFlag) {
  GitHubTransport::Request request;
  request.method = method;
  request.url = std::string(API_ROOT) + path;
  request.bearerToken = accessToken;
  request.body = std::move(body);
  request.accept = accept;
  request.maximumResponseBytes = responseLimit;
  request.cancelled = cancelledFlag;
  for (int attempt = 0; attempt < 2; ++attempt) {
    request.bearerToken = accessToken;
    auto response = transport_.perform(request);
    eraseSecret(request.bearerToken);
    const bool retryableGet = method == GitHubTransport::Method::Get && attempt == 0 &&
                              (!response.transportOk() || response.status == 408 || response.status >= 500) &&
                              !cancelled(cancelledFlag);
    if (!retryableGet) return response;
  }
  return {};
}

GitHubClientError GitHubBackupClient::requestDeviceCode(const std::string& clientId, GitHubDeviceCode& code) {
  if (clientId.empty() || clientId.size() > 128) return GitHubClientError::InvalidConfiguration;
  GitHubTransport::Request request;
  request.method = GitHubTransport::Method::Post;
  request.url = OAUTH_DEVICE_URL;
  request.contentType = "application/x-www-form-urlencoded";
  request.accept = "application/json";
  request.body = "client_id=" + GitHubHttpPolicy::formEncode(clientId);
  request.maximumResponseBytes = 4096;
  auto response = transport_.perform(request);
  const GitHubClientError status = response.successful() ? GitHubClientError::None : transportError(response);
  const bool parsed = status == GitHubClientError::None && GitHubApiParser::parseDeviceCode(response.body, code);
  eraseSecret(response.body);
  return status != GitHubClientError::None ? status
                                           : (parsed ? GitHubClientError::None : GitHubClientError::InvalidResponse);
}

GitHubClientError GitHubBackupClient::pollDeviceCode(const std::string& clientId, const std::string& deviceCode,
                                                     GitHubTokenPollResult& result) {
  if (clientId.empty() || clientId.size() > 128 || deviceCode.empty() || deviceCode.size() > 128) {
    return GitHubClientError::InvalidConfiguration;
  }
  GitHubTransport::Request request;
  request.method = GitHubTransport::Method::Post;
  request.url = OAUTH_TOKEN_URL;
  request.contentType = "application/x-www-form-urlencoded";
  request.accept = "application/json";
  request.body = "client_id=" + GitHubHttpPolicy::formEncode(clientId) +
                 "&device_code=" + GitHubHttpPolicy::formEncode(deviceCode) +
                 "&grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code";
  request.maximumResponseBytes = 4096;
  auto response = transport_.perform(request);
  const GitHubClientError status = response.successful() ? GitHubClientError::None : transportError(response);
  const bool parsed = status == GitHubClientError::None && GitHubApiParser::parseTokenPoll(response.body, result);
  eraseSecret(request.body);
  eraseSecret(response.body);
  return status != GitHubClientError::None ? status
                                           : (parsed ? GitHubClientError::None : GitHubClientError::InvalidResponse);
}

GitHubClientError GitHubBackupClient::refreshAccessToken(const std::string& clientId, std::string& accessToken) {
  accessToken.clear();
  std::string refreshToken;
  if (clientId.empty() || clientId.size() > 128 || !GitHubTokenStore::loadRefreshToken(refreshToken)) {
    return GitHubClientError::Authentication;
  }
  GitHubTransport::Request request;
  request.method = GitHubTransport::Method::Post;
  request.url = OAUTH_TOKEN_URL;
  request.contentType = "application/x-www-form-urlencoded";
  request.accept = "application/json";
  request.body = "client_id=" + GitHubHttpPolicy::formEncode(clientId) +
                 "&grant_type=refresh_token&refresh_token=" + GitHubHttpPolicy::formEncode(refreshToken);
  request.maximumResponseBytes = 4096;
  auto response = transport_.perform(request);
  eraseSecret(request.body);
  eraseSecret(refreshToken);
  if (!response.successful()) {
    const GitHubClientError error = transportError(response);
    eraseSecret(response.body);
    return error;
  }
  GitHubTokenPollResult parsed;
  if (!GitHubApiParser::parseTokenPoll(response.body, parsed) || parsed.status != GitHubTokenPollStatus::Success) {
    eraseSecret(response.body);
    GitHubTokenStore::clear();
    return GitHubClientError::Authentication;
  }
  eraseSecret(response.body);
  // GitHub invalidates the old refresh token. Persist the rotated value before
  // making any repository request, or a power loss would strand the device.
  if (!GitHubTokenStore::saveRefreshToken(parsed.tokens.refreshToken)) {
    eraseSecret(parsed.tokens.accessToken);
    eraseSecret(parsed.tokens.refreshToken);
    return GitHubClientError::LocalStorage;
  }
  accessToken = std::move(parsed.tokens.accessToken);
  eraseSecret(parsed.tokens.refreshToken);
  return GitHubClientError::None;
}

GitHubClientError GitHubBackupClient::revokeStoredRefreshToken() {
  std::string refreshToken;
  if (!GitHubTokenStore::loadRefreshToken(refreshToken)) return GitHubClientError::Authentication;
  GitHubTransport::Request request;
  request.method = GitHubTransport::Method::Post;
  request.url = std::string(API_ROOT) + "/credentials/revoke";
  request.accept = "application/vnd.github+json";
  request.contentType = "application/vnd.github+json";
  request.body.reserve(refreshToken.size() + 24);
  request.body = "{\"credentials\":[\"";
  request.body += refreshToken;
  request.body += "\"]}";
  request.maximumResponseBytes = 1024;
  const auto response = transport_.perform(request);
  eraseSecret(request.body);
  eraseSecret(refreshToken);
  if (response.transportOk() && response.status == 202) return GitHubClientError::None;
  return transportError(response);
}

GitHubClientError GitHubBackupClient::listRepositories(const std::string& accessToken,
                                                       std::vector<GitHubRepository>& repositories) {
  repositories.clear();
  const auto installations =
      api(GitHubTransport::Method::Get, "/user/installations?per_page=100", accessToken, {}, 32 * 1024);
  if (!installations.successful()) return transportError(installations);
  std::vector<uint64_t> ids;
  if (!GitHubApiParser::parseInstallationIds(installations.body, ids)) return GitHubClientError::InvalidResponse;
  for (const uint64_t id : ids) {
    const std::string path = "/user/installations/" + std::to_string(id) + "/repositories?per_page=100";
    const auto response = api(GitHubTransport::Method::Get, path, accessToken, {}, 96 * 1024);
    if (!response.successful()) return transportError(response);
    std::vector<GitHubRepository> batch;
    if (!GitHubApiParser::parseRepositories(response.body, batch)) return GitHubClientError::InvalidResponse;
    for (auto& repository : batch) {
      if (!repository.isPrivate || repository.archived || !repository.canPush) continue;
      const bool duplicate = std::any_of(repositories.begin(), repositories.end(), [&repository](const auto& existing) {
        return existing.repository.id == repository.repository.id;
      });
      if (!duplicate && repositories.size() < 100) repositories.push_back(std::move(repository));
    }
  }
  std::sort(repositories.begin(), repositories.end(), [](const auto& left, const auto& right) {
    if (left.repository.owner != right.repository.owner) return left.repository.owner < right.repository.owner;
    return left.repository.name < right.repository.name;
  });
  return GitHubClientError::None;
}

GitHubClientError GitHubBackupClient::fetchAtCommit(const Repository& repository, const std::string& accessToken,
                                                    const std::string& commit, RemoteSnapshot& remote,
                                                    const std::atomic<bool>* cancelledFlag) {
  if (!repository.valid() || !isHex(commit, 40)) return GitHubClientError::InvalidConfiguration;
  remote = {};
  remote.branchExists = true;
  remote.head = commit;
  const std::string root = repositoryRoot(repository);
  auto response = api(GitHubTransport::Method::Get, root + "/git/commits/" + commit, accessToken, {}, 16 * 1024,
                      "application/vnd.github+json", cancelledFlag);
  if (!response.successful()) return transportError(response);
  if (!GitHubApiParser::parseCommitTreeSha(response.body, remote.rootTree)) return GitHubClientError::InvalidResponse;

  response = api(GitHubTransport::Method::Get, root + "/git/trees/" + remote.rootTree, accessToken, {},
                 TREE_RESPONSE_LIMIT, "application/vnd.github+json", cancelledFlag);
  if (!response.successful()) return transportError(response);
  std::vector<GitHubTreeEntry> rootEntries;
  if (!GitHubApiParser::parseTree(response.body, rootEntries, 512)) return GitHubClientError::InvalidResponse;
  const GitHubTreeEntry* writer = findEntry(rootEntries, "Writer", "tree");
  if (!writer) return GitHubClientError::InvalidResponse;
  remote.writerTreeExists = true;
  remote.writerTree = writer->sha;

  response = api(GitHubTransport::Method::Get, root + "/git/trees/" + remote.writerTree, accessToken, {},
                 TREE_RESPONSE_LIMIT, "application/vnd.github+json", cancelledFlag);
  if (!response.successful()) return transportError(response);
  if (!GitHubApiParser::parseTree(response.body, remote.writerEntries, MAX_FILES + 1)) {
    return GitHubClientError::InvalidResponse;
  }
  const GitHubTreeEntry* manifestEntry = findEntry(remote.writerEntries, REMOTE_MANIFEST_NAME, "blob");
  if (!manifestEntry) return GitHubClientError::InvalidResponse;
  for (const auto& entry : remote.writerEntries) {
    if (entry.path == REMOTE_MANIFEST_NAME) continue;
    if (entry.type != "blob" || !isValidDraftFilename(entry.path) || entry.size > MAX_FILE_BYTES) {
      return GitHubClientError::InvalidResponse;
    }
  }

  const std::string manifestPath = root + "/contents/Writer/" + REMOTE_MANIFEST_NAME + "?ref=" + commit;
  response = api(GitHubTransport::Method::Get, manifestPath, accessToken, {}, REMOTE_MANIFEST_LIMIT,
                 "application/vnd.github.raw+json", cancelledFlag);
  if (!response.successful()) return transportError(response);
  if (!WriterBackupJson::parseRemoteManifest(response.body, remote.manifest)) return GitHubClientError::InvalidResponse;
  remote.manifest.commit = commit;
  for (auto& file : remote.manifest.files) {
    const GitHubTreeEntry* entry = findEntry(remote.writerEntries, file.name, "blob");
    if (!entry) {
      remote.integrityMismatch = true;
      continue;
    }
    if (entry->size != file.bytes) remote.integrityMismatch = true;
    file.blobSha = entry->sha;
  }
  if (remote.manifest.files.size() + 1 != remote.writerEntries.size()) remote.integrityMismatch = true;
  if (!validateManifest(remote.manifest)) return GitHubClientError::InvalidResponse;
  remote.manifestExists = true;
  return GitHubClientError::None;
}

GitHubClientError GitHubBackupClient::fetchRemote(const Repository& repository, const std::string& accessToken,
                                                  RemoteSnapshot& remote, const std::atomic<bool>* cancelledFlag) {
  remote = {};
  if (!repository.valid()) return GitHubClientError::InvalidConfiguration;
  const std::string root = repositoryRoot(repository);
  const std::string backupRef = root + "/git/ref/heads/" + GitHubHttpPolicy::percentEncodePathSegment(BRANCH);
  auto response = api(GitHubTransport::Method::Get, backupRef, accessToken, {}, 16 * 1024,
                      "application/vnd.github+json", cancelledFlag);
  if (response.status == 404 && response.transportOk()) {
    const std::string defaultRef =
        root + "/git/ref/heads/" + GitHubHttpPolicy::percentEncodePathSegment(repository.defaultBranch);
    response = api(GitHubTransport::Method::Get, defaultRef, accessToken, {}, 16 * 1024, "application/vnd.github+json",
                   cancelledFlag);
    if (!response.successful() || !GitHubApiParser::parseObjectSha(response.body, remote.head)) {
      return response.successful() ? GitHubClientError::InvalidResponse : transportError(response);
    }
    response = api(GitHubTransport::Method::Get, root + "/git/commits/" + remote.head, accessToken, {}, 16 * 1024,
                   "application/vnd.github+json", cancelledFlag);
    if (!response.successful() || !GitHubApiParser::parseCommitTreeSha(response.body, remote.rootTree)) {
      return response.successful() ? GitHubClientError::InvalidResponse : transportError(response);
    }
    response = api(GitHubTransport::Method::Get, root + "/git/trees/" + remote.rootTree, accessToken, {},
                   TREE_RESPONSE_LIMIT, "application/vnd.github+json", cancelledFlag);
    std::vector<GitHubTreeEntry> rootEntries;
    if (!response.successful() || !GitHubApiParser::parseTree(response.body, rootEntries, 512)) {
      return response.successful() ? GitHubClientError::InvalidResponse : transportError(response);
    }
    if (findEntry(rootEntries, "Writer") != nullptr) return GitHubClientError::RemoteChanged;
    remote.manifest.ancestryKnown = true;
    return GitHubClientError::None;
  }
  if (!response.successful() || !GitHubApiParser::parseObjectSha(response.body, remote.head)) {
    return response.successful() ? GitHubClientError::InvalidResponse : transportError(response);
  }
  return fetchAtCommit(repository, accessToken, remote.head, remote, cancelledFlag);
}

GitHubClientError GitHubBackupClient::resolveRepository(State& state, const std::string& accessToken,
                                                        const std::atomic<bool>* cancelledFlag) {
  if (!state.repository.valid()) return GitHubClientError::InvalidConfiguration;
  const auto response = api(GitHubTransport::Method::Get, "/repositories/" + std::to_string(state.repository.id),
                            accessToken, {}, 24 * 1024, "application/vnd.github+json", cancelledFlag);
  if (!response.successful()) return transportError(response);
  GitHubRepository resolved;
  if (!GitHubApiParser::parseRepository(response.body, resolved)) return GitHubClientError::InvalidResponse;
  if (resolved.repository.id != state.repository.id || !resolved.isPrivate || resolved.archived || !resolved.canPush) {
    return GitHubClientError::RepositoryUnavailable;
  }
  if (resolved.repository.owner != state.repository.owner || resolved.repository.name != state.repository.name ||
      resolved.repository.defaultBranch != state.repository.defaultBranch) {
    state.repository = std::move(resolved.repository);
    if (!WriterBackupStore::saveState(state)) return GitHubClientError::LocalStorage;
  }
  return GitHubClientError::None;
}

GitHubClientError GitHubBackupClient::scanLocal(Manifest& local, const ProgressCallback& progress,
                                                const std::atomic<bool>* cancelledFlag) {
  std::vector<WriterDocumentInfo> documents;
  if (!WriterDocumentStore::listDocuments(documents)) return GitHubClientError::LocalStorage;
  if (documents.size() > MAX_FILES) return GitHubClientError::LocalStorage;
  Manifest result;
  result.ancestryKnown = true;
  result.files.reserve(documents.size());
  size_t totalBytes = 0;
  for (size_t index = 0; index < documents.size(); ++index) {
    if (cancelled(cancelledFlag)) return GitHubClientError::Cancelled;
    if (progress) progress("Hashing drafts", index, documents.size());
    const auto& document = documents[index];
    if (!isValidDraftFilename(document.name) || document.size > MAX_FILE_BYTES) return GitHubClientError::LocalStorage;
    File file;
    file.name = document.name;
    if (!hashFile(document.path, file.bytes, file.sha256) || file.bytes != document.size) {
      return GitHubClientError::LocalStorage;
    }
    totalBytes += file.bytes;
    if (totalBytes > MAX_TOTAL_BYTES) return GitHubClientError::LocalStorage;
    result.files.push_back(std::move(file));
  }
  std::sort(result.files.begin(), result.files.end(),
            [](const File& left, const File& right) { return left.name < right.name; });
  if (!validateManifest(result)) return GitHubClientError::LocalStorage;
  local = std::move(result);
  return GitHubClientError::None;
}

GitHubClientError GitHubBackupClient::verifyRemoteContents(const Repository& repository, const std::string& accessToken,
                                                           const RemoteSnapshot& remote,
                                                           const ProgressCallback& progress,
                                                           const std::atomic<bool>* cancelledFlag) {
  const std::string root = repositoryRoot(repository);
  for (size_t index = 0; index < remote.manifest.files.size(); ++index) {
    if (cancelled(cancelledFlag)) return GitHubClientError::Cancelled;
    if (progress) progress("Verifying cloud copy", index, remote.manifest.files.size());
    const File& expected = remote.manifest.files[index];
    const std::string path =
        root + "/contents/Writer/" + GitHubHttpPolicy::percentEncodePathSegment(expected.name) + "?ref=" + remote.head;
    const auto response = api(GitHubTransport::Method::Get, path, accessToken, {}, MAX_FILE_BYTES,
                              "application/vnd.github.raw+json", cancelledFlag);
    if (!response.successful()) return transportError(response);
    if (response.body.size() != expected.bytes) return GitHubClientError::RemoteChanged;
    WriterBackupSha256 hash;
    hash.update(response.body.data(), response.body.size());
    if (hash.finishHex() != expected.sha256) return GitHubClientError::RemoteChanged;
  }
  return GitHubClientError::None;
}

GitHubClientError GitHubBackupClient::backup(const std::string& accessToken, const std::atomic<bool>* cancelledFlag,
                                             const ProgressCallback progress, const bool useLocalAsSource) {
  State state;
  if (WriterBackupStore::loadState(state) != WriterBackupStore::LoadResult::Ok || !state.configured()) {
    return GitHubClientError::InvalidConfiguration;
  }
  GitHubClientError error = resolveRepository(state, accessToken, cancelledFlag);
  if (error != GitHubClientError::None) return error;
  Manifest desired;
  error = scanLocal(desired, progress, cancelledFlag);
  if (error != GitHubClientError::None) return error;
  Manifest localAncestry;
  const bool localAncestryKnown = WriterBackupStore::loadManifest(localAncestry) == WriterBackupStore::LoadResult::Ok;
  const std::string root = repositoryRoot(state.repository);

  for (int attempt = 0; attempt < 2; ++attempt) {
    if (cancelled(cancelledFlag)) return GitHubClientError::Cancelled;
    if (progress) progress("Checking cloud copy", 0, desired.files.size());
    RemoteSnapshot remote;
    error = fetchRemote(state.repository, accessToken, remote, cancelledFlag);
    if (error != GitHubClientError::None) return error;

    RemoteDecision decision =
        decideRemote(remote.branchExists, state.lastSuccessfulCommit, localAncestryKnown ? &localAncestry : nullptr,
                     remote.head, remote.manifest, desired, useLocalAsSource);
    bool forceAllFiles = useLocalAsSource;
    if (remote.integrityMismatch) {
      if (!useLocalAsSource) return GitHubClientError::RemoteChanged;
      decision = RemoteDecision::SafeUpdate;
    } else if (forceAllFiles) {
      decision = RemoteDecision::SafeUpdate;
    } else if (decision == RemoteDecision::VerifyDesired) {
      error = verifyRemoteContents(state.repository, accessToken, remote, progress, cancelledFlag);
      if (error != GitHubClientError::None) {
        return error;
      } else {
        decision = RemoteDecision::AdoptDesired;
      }
    }
    const bool mayDelete = decision == RemoteDecision::SafeUpdate;
    if (decision == RemoteDecision::AdoptDesired) {
      desired.commit = remote.head;
      for (auto& file : desired.files) {
        const auto match = std::find_if(remote.manifest.files.begin(), remote.manifest.files.end(),
                                        [&file](const File& item) { return item.name == file.name; });
        if (match != remote.manifest.files.end()) file.blobSha = match->blobSha;
      }
      if (!WriterBackupStore::saveManifest(desired)) return GitHubClientError::LocalStorage;
      state.lastSuccessfulCommit = remote.head;
      state.pendingChanges = false;
      state.lastResult = Result::Success;
      return WriterBackupStore::saveState(state) ? GitHubClientError::None : GitHubClientError::LocalStorage;
    }
    if (decision == RemoteDecision::Conflict) return GitHubClientError::RemoteChanged;

    Plan plan;
    if (forceAllFiles) {
      plan.status = PlanStatus::Ready;
      for (const auto& file : desired.files) plan.changes.push_back({ChangeType::Put, file});
      for (const auto& entry : remote.writerEntries) {
        if (entry.path == REMOTE_MANIFEST_NAME) continue;
        const bool retained = std::any_of(desired.files.begin(), desired.files.end(),
                                          [&entry](const File& file) { return file.name == entry.path; });
        if (!retained) {
          File removed;
          removed.name = entry.path;
          plan.changes.push_back({ChangeType::Remove, std::move(removed)});
        }
      }
    } else {
      plan = buildPlan(desired, remote.manifest, mayDelete);
    }
    if (plan.status == PlanStatus::UnknownAncestry || plan.status == PlanStatus::InvalidSnapshot) {
      return GitHubClientError::RemoteChanged;
    }
    if (plan.status == PlanStatus::NoChanges && remote.manifestExists) {
      return GitHubClientError::None;
    }

    // Preserve blob IDs for unchanged drafts; changed/new entries are filled
    // from the create-blob responses below.
    for (auto& file : desired.files) {
      const auto match = std::find_if(remote.manifest.files.begin(), remote.manifest.files.end(),
                                      [&file](const File& item) { return item.name == file.name; });
      if (match != remote.manifest.files.end() && match->sha256 == file.sha256 && match->bytes == file.bytes) {
        file.blobSha = match->blobSha;
      }
    }

    size_t uploaded = 0;
    for (const auto& change : plan.changes) {
      if (change.type != ChangeType::Put) continue;
      if (cancelled(cancelledFlag)) return GitHubClientError::Cancelled;
      if (progress) progress("Uploading drafts", uploaded, plan.changes.size());
      std::string body;
      if (!buildFileBlobBody(draftPath(change.file.name), change.file.bytes, body)) {
        return GitHubClientError::LocalStorage;
      }
      const auto response = api(GitHubTransport::Method::Post, root + "/git/blobs", accessToken, std::move(body),
                                8 * 1024, "application/vnd.github+json", cancelledFlag);
      std::string sha;
      if (!response.successful() || !GitHubApiParser::parseObjectSha(response.body, sha)) {
        return response.successful() ? GitHubClientError::InvalidResponse : transportError(response);
      }
      auto file = std::find_if(desired.files.begin(), desired.files.end(),
                               [&change](const File& item) { return item.name == change.file.name; });
      if (file == desired.files.end()) return GitHubClientError::LocalStorage;
      file->blobSha = std::move(sha);
      ++uploaded;
    }

    std::string remoteManifestJson;
    if (!validateManifest(desired, true) || !WriterBackupJson::serializeRemoteManifest(desired, remoteManifestJson)) {
      return GitHubClientError::LocalStorage;
    }
    std::string body;
    if (!buildBlobBody(reinterpret_cast<const uint8_t*>(remoteManifestJson.data()), remoteManifestJson.size(), body)) {
      return GitHubClientError::LocalStorage;
    }
    auto response = api(GitHubTransport::Method::Post, root + "/git/blobs", accessToken, std::move(body), 8 * 1024,
                        "application/vnd.github+json", cancelledFlag);
    std::string manifestBlob;
    if (!response.successful() || !GitHubApiParser::parseObjectSha(response.body, manifestBlob)) {
      return response.successful() ? GitHubClientError::InvalidResponse : transportError(response);
    }

    JsonDocument treeDocument;
    treeDocument["base_tree"] = remote.rootTree;
    JsonArray entries = treeDocument["tree"].to<JsonArray>();
    for (const auto& change : plan.changes) {
      JsonObject entry = entries.add<JsonObject>();
      entry["path"] = std::string("Writer/") + change.file.name;
      entry["mode"] = "100644";
      entry["type"] = "blob";
      if (change.type == ChangeType::Remove) {
        entry["sha"] = nullptr;
      } else {
        const auto file = std::find_if(desired.files.begin(), desired.files.end(),
                                       [&change](const File& item) { return item.name == change.file.name; });
        if (file == desired.files.end() || !isHex(file->blobSha, 40)) return GitHubClientError::LocalStorage;
        entry["sha"] = file->blobSha;
      }
    }
    JsonObject manifestEntry = entries.add<JsonObject>();
    manifestEntry["path"] = std::string("Writer/") + REMOTE_MANIFEST_NAME;
    manifestEntry["mode"] = "100644";
    manifestEntry["type"] = "blob";
    manifestEntry["sha"] = manifestBlob;
    if (!serialize(treeDocument, body)) return GitHubClientError::LocalStorage;
    response = api(GitHubTransport::Method::Post, root + "/git/trees", accessToken, std::move(body), 8 * 1024,
                   "application/vnd.github+json", cancelledFlag);
    std::string treeSha;
    if (!response.successful() || !GitHubApiParser::parseObjectSha(response.body, treeSha)) {
      return response.successful() ? GitHubClientError::InvalidResponse : transportError(response);
    }

    JsonDocument commitDocument;
    commitDocument["message"] = "Writer backup (" + std::to_string(desired.files.size()) + " drafts)";
    commitDocument["tree"] = treeSha;
    commitDocument["parents"].to<JsonArray>().add(remote.head);
    if (!serialize(commitDocument, body)) return GitHubClientError::LocalStorage;
    response = api(GitHubTransport::Method::Post, root + "/git/commits", accessToken, std::move(body), 8 * 1024,
                   "application/vnd.github+json", cancelledFlag);
    std::string commitSha;
    if (!response.successful() || !GitHubApiParser::parseObjectSha(response.body, commitSha)) {
      return response.successful() ? GitHubClientError::InvalidResponse : transportError(response);
    }

    JsonDocument refDocument;
    GitHubTransport::Method refMethod;
    std::string refPath;
    if (remote.branchExists) {
      refMethod = GitHubTransport::Method::Patch;
      refPath = root + "/git/refs/heads/" + GitHubHttpPolicy::percentEncodePathSegment(BRANCH);
      refDocument["sha"] = commitSha;
      refDocument["force"] = false;
    } else {
      refMethod = GitHubTransport::Method::Post;
      refPath = root + "/git/refs";
      refDocument["ref"] = std::string("refs/heads/") + BRANCH;
      refDocument["sha"] = commitSha;
    }
    if (!serialize(refDocument, body)) return GitHubClientError::LocalStorage;
    response =
        api(refMethod, refPath, accessToken, std::move(body), 8 * 1024, "application/vnd.github+json", cancelledFlag);
    if (!response.successful()) {
      if ((response.status == 409 || response.status == 422) && attempt == 0) continue;
      return transportError(response);
    }
    std::string confirmed;
    if (!GitHubApiParser::parseObjectSha(response.body, confirmed) || confirmed != commitSha) {
      return GitHubClientError::InvalidResponse;
    }

    desired.commit = commitSha;
    if (!WriterBackupStore::saveManifest(desired)) return GitHubClientError::LocalStorage;
    state.lastSuccessfulCommit = commitSha;
    state.pendingChanges = false;
    state.lastResult = Result::Success;
    return WriterBackupStore::saveState(state) ? GitHubClientError::None : GitHubClientError::LocalStorage;
  }
  return GitHubClientError::RemoteChanged;
}

GitHubClientError GitHubBackupClient::restore(const std::string& accessToken, const std::atomic<bool>* cancelledFlag,
                                              const ProgressCallback progress) {
  State state;
  if (WriterBackupStore::loadState(state) != WriterBackupStore::LoadResult::Ok || !state.configured()) {
    return GitHubClientError::InvalidConfiguration;
  }
  GitHubClientError error = resolveRepository(state, accessToken, cancelledFlag);
  if (error != GitHubClientError::None) return error;
  Operation operation;
  const auto operationLoad = WriterBackupStore::loadOperation(operation);
  if (operationLoad != WriterBackupStore::LoadResult::Ok || operation.type != OperationType::Restore) {
    operation = {};
    operation.type = OperationType::Restore;
    operation.closeReason = CloseReason::Manual;
    operation.postAction = PostAction::Home;
    if (!WriterBackupStore::saveOperation(operation)) return GitHubClientError::LocalStorage;
  }
  const bool freshRestore = operation.remoteCommit.empty();
  if (freshRestore && !writerDirectoryIsEmpty()) return GitHubClientError::RemoteChanged;

  RemoteSnapshot remote;
  if (operation.remoteCommit.empty()) {
    error = fetchRemote(state.repository, accessToken, remote, cancelledFlag);
    if (error != GitHubClientError::None) return error;
    if (!remote.branchExists || !remote.manifestExists) return GitHubClientError::InvalidResponse;
    if (remote.integrityMismatch) return GitHubClientError::RemoteChanged;
    if (HalStorage::getInstance().exists(WriterBackupStore::RESTORE_DIRECTORY) &&
        !HalStorage::getInstance().removeDir(WriterBackupStore::RESTORE_DIRECTORY)) {
      return GitHubClientError::LocalStorage;
    }
    if (!hasRestoreSpace(remote.manifest)) return GitHubClientError::LocalStorage;
    operation.remoteCommit = remote.head;
    operation.restorePhase = RestorePhase::Download;
    operation.nextFile = 0;
    if (!WriterBackupStore::saveOperation(operation)) return GitHubClientError::LocalStorage;
  } else {
    error = fetchAtCommit(state.repository, accessToken, operation.remoteCommit, remote, cancelledFlag);
    if (error != GitHubClientError::None) return error;
    if (remote.integrityMismatch) return GitHubClientError::RemoteChanged;
  }

  if (!HalStorage::getInstance().ensureDirectoryExists(WriterBackupStore::RESTORE_DIRECTORY)) {
    return GitHubClientError::LocalStorage;
  }

  if (operation.restorePhase == RestorePhase::Download) {
    for (size_t index = operation.nextFile; index < remote.manifest.files.size(); ++index) {
      if (cancelled(cancelledFlag)) return GitHubClientError::Cancelled;
      if (progress) progress("Downloading drafts", index, remote.manifest.files.size());
      const File& expected = remote.manifest.files[index];
      const std::string path = repositoryRoot(state.repository) + "/contents/Writer/" +
                               GitHubHttpPolicy::percentEncodePathSegment(expected.name) + "?ref=" + remote.head;
      const auto response = api(GitHubTransport::Method::Get, path, accessToken, {}, MAX_FILE_BYTES,
                                "application/vnd.github.raw+json", cancelledFlag);
      if (!response.successful()) return transportError(response);
      if (response.body.size() != expected.bytes) return GitHubClientError::InvalidResponse;
      WriterBackupSha256 hash;
      hash.update(response.body.data(), response.body.size());
      if (hash.finishHex() != expected.sha256) return GitHubClientError::InvalidResponse;
      const std::string stagedPath = restorePath(expected.name);
      if (!WriterBackupStore::writeAtomic(stagedPath.c_str(), response.body)) return GitHubClientError::LocalStorage;
      operation.nextFile = static_cast<uint8_t>(index + 1);
      if (!WriterBackupStore::saveOperation(operation)) return GitHubClientError::LocalStorage;
    }
    operation.restorePhase = RestorePhase::Promote;
    operation.nextFile = 0;
    if (!WriterBackupStore::saveOperation(operation)) return GitHubClientError::LocalStorage;
  }

  for (size_t index = operation.nextFile; index < remote.manifest.files.size(); ++index) {
    if (cancelled(cancelledFlag)) return GitHubClientError::Cancelled;
    if (progress) progress("Restoring drafts", index, remote.manifest.files.size());
    const File& expected = remote.manifest.files[index];
    const std::string source = restorePath(expected.name);
    const std::string target = draftPath(expected.name);
    if (HalStorage::getInstance().exists(target.c_str())) {
      uint32_t bytes = 0;
      std::string hash;
      if (!hashFile(target, bytes, hash) || bytes != expected.bytes || hash != expected.sha256) {
        return GitHubClientError::RemoteChanged;
      }
      if (HalStorage::getInstance().exists(source.c_str())) HalStorage::getInstance().remove(source.c_str());
    } else if (!HalStorage::getInstance().rename(source.c_str(), target.c_str())) {
      return GitHubClientError::LocalStorage;
    }
    operation.nextFile = static_cast<uint8_t>(index + 1);
    if (!WriterBackupStore::saveOperation(operation)) return GitHubClientError::LocalStorage;
  }

  remote.manifest.commit = remote.head;
  if (!WriterBackupStore::saveManifest(remote.manifest)) return GitHubClientError::LocalStorage;
  state.lastSuccessfulCommit = remote.head;
  state.pendingChanges = false;
  state.lastResult = Result::Success;
  if (!WriterBackupStore::saveState(state) || !WriterBackupStore::clearOperation())
    return GitHubClientError::LocalStorage;
  HalStorage::getInstance().rmdir(WriterBackupStore::RESTORE_DIRECTORY);
  return GitHubClientError::None;
}

Result GitHubBackupClient::backupResultForError(const GitHubClientError error) {
  switch (error) {
    case GitHubClientError::None:
      return Result::Success;
    case GitHubClientError::Cancelled:
      return Result::Cancelled;
    case GitHubClientError::Authentication:
      return Result::AuthenticationRequired;
    case GitHubClientError::RepositoryUnavailable:
      return Result::RepositoryUnavailable;
    case GitHubClientError::RateLimited:
      return Result::RateLimited;
    case GitHubClientError::RemoteChanged:
      return Result::RemoteChanged;
    case GitHubClientError::LocalStorage:
      return Result::StorageError;
    case GitHubClientError::NoWifi:
      return Result::NoWifi;
    case GitHubClientError::InvalidResponse:
      return Result::InvalidRemote;
    case GitHubClientError::Network:
      return Result::NetworkError;
    case GitHubClientError::InvalidConfiguration:
      return Result::AuthenticationRequired;
  }
  return Result::NetworkError;
}
