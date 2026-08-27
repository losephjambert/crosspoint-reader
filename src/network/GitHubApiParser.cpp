#include "GitHubApiParser.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cstring>

namespace GitHubApiParser {
namespace {
constexpr size_t MAX_INSTALLATIONS = 20;
constexpr size_t MAX_REPOSITORIES = 100;

bool parse(const std::string& json, JsonDocument& document) {
  return !json.empty() && !deserializeJson(document, json);
}

bool stringField(JsonVariantConst value, std::string& destination, const size_t maximum,
                 const bool allowEmpty = false) {
  if (!value.is<const char*>()) return false;
  const char* text = value.as<const char*>();
  if (!text) return false;
  const size_t length = strlen(text);
  if ((!allowEmpty && length == 0) || length > maximum) return false;
  destination.assign(text, length);
  return true;
}
}  // namespace

bool parseDeviceCode(const std::string& json, GitHubDeviceCode& code) {
  JsonDocument document;
  if (!parse(json, document) || !document.is<JsonObjectConst>()) return false;
  JsonObjectConst root = document.as<JsonObjectConst>();
  GitHubDeviceCode parsed;
  if (!stringField(root["device_code"], parsed.deviceCode, 128) ||
      !stringField(root["user_code"], parsed.userCode, 16) ||
      !stringField(root["verification_uri"], parsed.verificationUri, 128) ||
      parsed.verificationUri != "https://github.com/login/device" || !root["expires_in"].is<uint32_t>() ||
      !root["interval"].is<uint32_t>()) {
    return false;
  }
  parsed.expiresIn = root["expires_in"].as<uint32_t>();
  parsed.interval = root["interval"].as<uint32_t>();
  if (parsed.expiresIn == 0 || parsed.expiresIn > 3600 || parsed.interval == 0 || parsed.interval > 60) return false;
  code = std::move(parsed);
  return true;
}

bool parseTokenPoll(const std::string& json, GitHubTokenPollResult& result) {
  JsonDocument document;
  if (!parse(json, document) || !document.is<JsonObjectConst>()) return false;
  JsonObjectConst root = document.as<JsonObjectConst>();
  GitHubTokenPollResult parsed;
  if (!root["access_token"].isNull()) {
    if (!stringField(root["access_token"], parsed.tokens.accessToken, WriterBackup::MAX_TOKEN_BYTES) ||
        !stringField(root["refresh_token"], parsed.tokens.refreshToken, WriterBackup::MAX_TOKEN_BYTES) ||
        !root["expires_in"].is<uint32_t>() || !root["refresh_token_expires_in"].is<uint32_t>() ||
        !WriterBackup::isValidToken(parsed.tokens.accessToken) ||
        !WriterBackup::isValidToken(parsed.tokens.refreshToken)) {
      return false;
    }
    parsed.tokens.expiresIn = root["expires_in"].as<uint32_t>();
    parsed.tokens.refreshExpiresIn = root["refresh_token_expires_in"].as<uint32_t>();
    if (parsed.tokens.expiresIn == 0 || parsed.tokens.refreshExpiresIn == 0) return false;
    parsed.status = GitHubTokenPollStatus::Success;
  } else {
    std::string error;
    if (!stringField(root["error"], error, 64)) return false;
    if (error == "authorization_pending") {
      parsed.status = GitHubTokenPollStatus::Pending;
    } else if (error == "slow_down") {
      parsed.status = GitHubTokenPollStatus::SlowDown;
    } else if (error == "expired_token") {
      parsed.status = GitHubTokenPollStatus::Expired;
    } else if (error == "access_denied") {
      parsed.status = GitHubTokenPollStatus::Denied;
    } else {
      parsed.status = GitHubTokenPollStatus::Failed;
    }
  }
  result = std::move(parsed);
  return true;
}

bool parseInstallationIds(const std::string& json, std::vector<uint64_t>& ids) {
  JsonDocument document;
  if (!parse(json, document) || !document["installations"].is<JsonArrayConst>()) return false;
  JsonArrayConst values = document["installations"].as<JsonArrayConst>();
  if (values.size() > MAX_INSTALLATIONS) return false;
  std::vector<uint64_t> parsed;
  parsed.reserve(values.size());
  for (JsonVariantConst value : values) {
    if (!value.is<JsonObjectConst>() || !value["id"].is<uint64_t>()) return false;
    const uint64_t id = value["id"].as<uint64_t>();
    if (id == 0 || std::find(parsed.begin(), parsed.end(), id) != parsed.end()) return false;
    parsed.push_back(id);
  }
  ids = std::move(parsed);
  return true;
}

bool readRepository(JsonObjectConst item, GitHubRepository& repository, const bool allowUninitialized = false) {
  GitHubRepository parsed;
  if (!item["id"].is<uint64_t>() || !stringField(item["name"], parsed.repository.name, 100) ||
      !item["owner"].is<JsonObjectConst>() || !stringField(item["owner"]["login"], parsed.repository.owner, 100) ||
      !item["private"].is<bool>() || !item["archived"].is<bool>() || !item["permissions"].is<JsonObjectConst>() ||
      !item["permissions"]["push"].is<bool>() ||
      (!item["default_branch"].isNull() &&
       !stringField(item["default_branch"], parsed.repository.defaultBranch, 255))) {
    return false;
  }
  parsed.repository.id = item["id"].as<uint64_t>();
  parsed.isPrivate = item["private"].as<bool>();
  parsed.archived = item["archived"].as<bool>();
  parsed.canPush = item["permissions"]["push"].as<bool>();
  if (parsed.repository.defaultBranch.empty()) {
    if (!allowUninitialized) return false;
    auto validationCopy = parsed.repository;
    validationCopy.defaultBranch = "main";
    if (!validationCopy.valid()) return false;
  } else if (!parsed.repository.valid()) {
    return false;
  }
  repository = std::move(parsed);
  return true;
}

bool parseRepository(const std::string& json, GitHubRepository& repository) {
  JsonDocument document;
  if (!parse(json, document) || !document.is<JsonObjectConst>()) return false;
  return readRepository(document.as<JsonObjectConst>(), repository);
}

bool parseRepositories(const std::string& json, std::vector<GitHubRepository>& repositories) {
  JsonDocument document;
  if (!parse(json, document) || !document["repositories"].is<JsonArrayConst>()) return false;
  JsonArrayConst values = document["repositories"].as<JsonArrayConst>();
  if (values.size() > MAX_REPOSITORIES) return false;
  std::vector<GitHubRepository> parsed;
  parsed.reserve(values.size());
  for (JsonVariantConst value : values) {
    if (!value.is<JsonObjectConst>()) return false;
    GitHubRepository repository;
    if (!readRepository(value.as<JsonObjectConst>(), repository, true)) return false;
    if (!repository.repository.defaultBranch.empty()) parsed.push_back(std::move(repository));
  }
  repositories = std::move(parsed);
  return true;
}

bool parseObjectSha(const std::string& json, std::string& sha) {
  JsonDocument document;
  if (!parse(json, document)) return false;
  std::string parsed;
  JsonVariantConst value = document["object"]["sha"];
  if (value.isNull()) value = document["sha"];
  if (!stringField(value, parsed, 40) || !WriterBackup::isHex(parsed, 40)) return false;
  sha = std::move(parsed);
  return true;
}

bool parseCommitTreeSha(const std::string& json, std::string& sha) {
  JsonDocument document;
  if (!parse(json, document)) return false;
  std::string parsed;
  if (!stringField(document["tree"]["sha"], parsed, 40) || !WriterBackup::isHex(parsed, 40)) return false;
  sha = std::move(parsed);
  return true;
}

bool parseTree(const std::string& json, std::vector<GitHubTreeEntry>& entries, const size_t maximumEntries) {
  JsonDocument document;
  if (!parse(json, document) || !document["tree"].is<JsonArrayConst>() || !document["truncated"].is<bool>() ||
      document["truncated"].as<bool>()) {
    return false;
  }
  JsonArrayConst values = document["tree"].as<JsonArrayConst>();
  if (values.size() > maximumEntries) return false;
  std::vector<GitHubTreeEntry> parsed;
  parsed.reserve(values.size());
  for (JsonVariantConst value : values) {
    if (!value.is<JsonObjectConst>()) return false;
    GitHubTreeEntry entry;
    if (!stringField(value["path"], entry.path, 255) || !stringField(value["type"], entry.type, 16) ||
        !stringField(value["sha"], entry.sha, 40) || !WriterBackup::isHex(entry.sha, 40) ||
        (!value["size"].isNull() && !value["size"].is<uint32_t>())) {
      return false;
    }
    if (entry.type != "blob" && entry.type != "tree") return false;
    if (!value["size"].isNull()) entry.size = value["size"].as<uint32_t>();
    parsed.push_back(std::move(entry));
  }
  entries = std::move(parsed);
  return true;
}

}  // namespace GitHubApiParser
