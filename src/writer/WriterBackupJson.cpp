#include "WriterBackupJson.h"

#include <ArduinoJson.h>

#include <algorithm>

namespace WriterBackupJson {
namespace {
using namespace WriterBackup;

bool exactString(JsonVariantConst value, std::string& destination, const size_t maximum,
                 const bool allowEmpty = false) {
  if (!value.is<const char*>()) return false;
  const char* text = value.as<const char*>();
  if (!text) return false;
  const size_t length = strlen(text);
  if ((!allowEmpty && length == 0) || length > maximum) return false;
  destination.assign(text, length);
  return true;
}

bool parseJson(const std::string& json, JsonDocument& document) {
  if (json.empty()) return false;
  const DeserializationError error = deserializeJson(document, json);
  return !error && document.is<JsonObjectConst>();
}

bool serialize(const JsonDocument& document, std::string& json) {
  json.clear();
  json.reserve(measureJson(document) + 1);
  return serializeJson(document, json) != 0;
}

void writeFiles(JsonArray files, const Manifest& manifest, const bool includeBlobSha) {
  for (const auto& file : manifest.files) {
    JsonObject item = files.add<JsonObject>();
    item["name"] = file.name;
    item["bytes"] = file.bytes;
    item["sha256"] = file.sha256;
    if (includeBlobSha) item["blobSha"] = file.blobSha;
  }
}

bool readFiles(JsonVariantConst value, Manifest& manifest, const bool requireBlobSha) {
  if (!value.is<JsonArrayConst>()) return false;
  JsonArrayConst files = value.as<JsonArrayConst>();
  if (files.size() > MAX_FILES) return false;
  manifest.files.clear();
  manifest.files.reserve(files.size());
  for (JsonVariantConst itemValue : files) {
    if (!itemValue.is<JsonObjectConst>()) return false;
    JsonObjectConst item = itemValue.as<JsonObjectConst>();
    File file;
    if (!exactString(item["name"], file.name, 124) || !item["bytes"].is<uint32_t>() ||
        !exactString(item["sha256"], file.sha256, 64)) {
      return false;
    }
    file.bytes = item["bytes"].as<uint32_t>();
    if (requireBlobSha) {
      if (!exactString(item["blobSha"], file.blobSha, 40)) return false;
    } else if (!item["blobSha"].isNull() && !exactString(item["blobSha"], file.blobSha, 40)) {
      return false;
    }
    manifest.files.push_back(std::move(file));
  }
  return validateManifest(manifest, requireBlobSha);
}

}  // namespace

bool serializeState(const State& state, std::string& json) {
  if (!state.configured() || (!state.lastSuccessfulCommit.empty() && !isHex(state.lastSuccessfulCommit, 40))) {
    return false;
  }
  JsonDocument document;
  document["schema"] = SCHEMA_VERSION;
  document["provider"] = "github";
  JsonObject repository = document["repository"].to<JsonObject>();
  repository["id"] = state.repository.id;
  repository["owner"] = state.repository.owner;
  repository["name"] = state.repository.name;
  repository["defaultBranch"] = state.repository.defaultBranch;
  repository["branch"] = BRANCH;
  document["lastSuccessfulCommit"] = state.lastSuccessfulCommit;
  document["pendingChanges"] = state.pendingChanges;
  document["lastResult"] = resultName(state.lastResult);
  return serialize(document, json);
}

bool parseState(const std::string& json, State& state) {
  JsonDocument document;
  if (!parseJson(json, document)) return false;
  JsonObjectConst root = document.as<JsonObjectConst>();
  if (!root["schema"].is<uint8_t>() || root["schema"].as<uint8_t>() != SCHEMA_VERSION ||
      !root["provider"].is<const char*>() || strcmp(root["provider"].as<const char*>(), "github") != 0 ||
      !root["repository"].is<JsonObjectConst>() || !root["pendingChanges"].is<bool>()) {
    return false;
  }
  State parsed;
  JsonObjectConst repository = root["repository"].as<JsonObjectConst>();
  if (!repository["id"].is<uint64_t>() || !exactString(repository["owner"], parsed.repository.owner, MAX_OWNER_BYTES) ||
      !exactString(repository["name"], parsed.repository.name, MAX_REPOSITORY_BYTES) ||
      !exactString(repository["defaultBranch"], parsed.repository.defaultBranch, 255) ||
      !repository["branch"].is<const char*>() || strcmp(repository["branch"].as<const char*>(), BRANCH) != 0 ||
      !exactString(root["lastSuccessfulCommit"], parsed.lastSuccessfulCommit, 40, true)) {
    return false;
  }
  parsed.repository.id = repository["id"].as<uint64_t>();
  parsed.pendingChanges = root["pendingChanges"].as<bool>();
  std::string result;
  if (!exactString(root["lastResult"], result, 64) || !parseResult(result, parsed.lastResult) ||
      !parsed.repository.valid() || (!parsed.lastSuccessfulCommit.empty() && !isHex(parsed.lastSuccessfulCommit, 40))) {
    return false;
  }
  state = std::move(parsed);
  return true;
}

bool serializeLocalManifest(const Manifest& manifest, std::string& json) {
  if (!validateManifest(manifest, true)) return false;
  JsonDocument document;
  document["schema"] = SCHEMA_VERSION;
  document["commit"] = manifest.commit;
  writeFiles(document["files"].to<JsonArray>(), manifest, true);
  return serialize(document, json);
}

bool parseLocalManifest(const std::string& json, Manifest& manifest) {
  JsonDocument document;
  if (!parseJson(json, document)) return false;
  JsonObjectConst root = document.as<JsonObjectConst>();
  Manifest parsed;
  parsed.ancestryKnown = true;
  if (!root["schema"].is<uint8_t>() || root["schema"].as<uint8_t>() != SCHEMA_VERSION ||
      !exactString(root["commit"], parsed.commit, 40) || !readFiles(root["files"], parsed, true)) {
    return false;
  }
  manifest = std::move(parsed);
  return true;
}

bool serializeRemoteManifest(const Manifest& manifest, std::string& json) {
  if (!validateManifest(manifest)) return false;
  JsonDocument document;
  document["schema"] = SCHEMA_VERSION;
  document["format"] = "xteink-writer-backup";
  writeFiles(document["files"].to<JsonArray>(), manifest, false);
  return serialize(document, json);
}

bool parseRemoteManifest(const std::string& json, Manifest& manifest) {
  JsonDocument document;
  if (!parseJson(json, document)) return false;
  JsonObjectConst root = document.as<JsonObjectConst>();
  Manifest parsed;
  parsed.ancestryKnown = true;
  if (!root["schema"].is<uint8_t>() || root["schema"].as<uint8_t>() != SCHEMA_VERSION ||
      !root["format"].is<const char*>() || strcmp(root["format"].as<const char*>(), "xteink-writer-backup") != 0 ||
      !readFiles(root["files"], parsed, false)) {
    return false;
  }
  manifest = std::move(parsed);
  return true;
}

bool serializeOperation(const Operation& operation, std::string& json) {
  if (operation.type == OperationType::None ||
      (!operation.remoteCommit.empty() && !isHex(operation.remoteCommit, 40)) || operation.nextFile > MAX_FILES) {
    return false;
  }
  JsonDocument document;
  document["schema"] = SCHEMA_VERSION;
  document["operation"] = operationName(operation.type);
  document["postAction"] = postActionName(operation.postAction);
  document["closeReason"] = closeReasonName(operation.closeReason);
  document["paused"] = operation.paused;
  if (operation.type == OperationType::Backup) {
    document["useLocalAsSource"] = operation.useLocalAsSource;
  } else {
    document["restorePhase"] = restorePhaseName(operation.restorePhase);
    document["remoteCommit"] = operation.remoteCommit;
    document["nextFile"] = operation.nextFile;
  }
  return serialize(document, json);
}

bool parseOperation(const std::string& json, Operation& operation) {
  JsonDocument document;
  if (!parseJson(json, document)) return false;
  JsonObjectConst root = document.as<JsonObjectConst>();
  if (!root["schema"].is<uint8_t>() || root["schema"].as<uint8_t>() != SCHEMA_VERSION) return false;
  Operation parsed;
  std::string value;
  if (!exactString(root["operation"], value, 16) || !WriterBackup::parseOperation(value, parsed.type) ||
      parsed.type == OperationType::None || !exactString(root["postAction"], value, 16) ||
      !WriterBackup::parsePostAction(value, parsed.postAction) || !exactString(root["closeReason"], value, 32) ||
      !WriterBackup::parseCloseReason(value, parsed.closeReason) || !root["paused"].is<bool>()) {
    return false;
  }
  parsed.paused = root["paused"].as<bool>();
  if (parsed.type == OperationType::Backup) {
    if (!root["useLocalAsSource"].is<bool>()) return false;
    parsed.useLocalAsSource = root["useLocalAsSource"].as<bool>();
  } else {
    if (!exactString(root["restorePhase"], value, 16) || !WriterBackup::parseRestorePhase(value, parsed.restorePhase) ||
        !exactString(root["remoteCommit"], parsed.remoteCommit, 40, true) || !root["nextFile"].is<uint8_t>()) {
      return false;
    }
    parsed.nextFile = root["nextFile"].as<uint8_t>();
    if ((!parsed.remoteCommit.empty() && !isHex(parsed.remoteCommit, 40)) || parsed.nextFile > MAX_FILES) return false;
  }
  operation = std::move(parsed);
  return true;
}

}  // namespace WriterBackupJson
