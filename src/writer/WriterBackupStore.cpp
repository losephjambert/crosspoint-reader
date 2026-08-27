#include "WriterBackupStore.h"

#include <HalStorage.h>
#include <Logging.h>

#include "WriterBackupJson.h"
#include "WriterDocumentStore.h"

namespace {
constexpr char MODULE[] = "WRCLOUD";
constexpr size_t MAX_STATE_BYTES = 4096;
constexpr size_t MAX_MANIFEST_BYTES = 32 * 1024;
constexpr size_t MAX_OPERATION_BYTES = 4096;

std::string temporaryPath(const char* path) { return std::string(path) + ".tmp"; }
std::string backupPath(const char* path) { return std::string(path) + ".bak"; }

WriterBackupStore::LoadResult readJsonFile(const char* path, const size_t maximumBytes, std::string& json) {
  if (!WriterBackupStore::recoverAtomic(path)) return WriterBackupStore::LoadResult::StorageError;
  if (!Storage.exists(path)) return WriterBackupStore::LoadResult::Missing;
  if (!WriterBackupStore::readBounded(path, maximumBytes, json)) return WriterBackupStore::LoadResult::Corrupt;
  return WriterBackupStore::LoadResult::Ok;
}
}  // namespace

WriterBackupStore::LoadResult WriterBackupStore::loadState(WriterBackup::State& state) {
  std::string json;
  const LoadResult result = readJsonFile(STATE_PATH, MAX_STATE_BYTES, json);
  if (result != LoadResult::Ok) return result;
  if (!WriterBackupJson::parseState(json, state)) {
    LOG_ERR(MODULE, "Invalid cloud backup state");
    return LoadResult::Corrupt;
  }
  return LoadResult::Ok;
}

bool WriterBackupStore::saveState(const WriterBackup::State& state) {
  std::string json;
  return WriterBackupJson::serializeState(state, json) && writeAtomic(STATE_PATH, json);
}

WriterBackupStore::LoadResult WriterBackupStore::loadManifest(WriterBackup::Manifest& manifest) {
  std::string json;
  const LoadResult result = readJsonFile(MANIFEST_PATH, MAX_MANIFEST_BYTES, json);
  if (result != LoadResult::Ok) return result;
  if (!WriterBackupJson::parseLocalManifest(json, manifest)) {
    LOG_ERR(MODULE, "Invalid cloud backup manifest");
    return LoadResult::Corrupt;
  }
  return LoadResult::Ok;
}

bool WriterBackupStore::saveManifest(const WriterBackup::Manifest& manifest) {
  std::string json;
  return WriterBackupJson::serializeLocalManifest(manifest, json) && writeAtomic(MANIFEST_PATH, json);
}

WriterBackupStore::LoadResult WriterBackupStore::loadOperation(WriterBackup::Operation& operation) {
  std::string json;
  const LoadResult result = readJsonFile(OPERATION_PATH, MAX_OPERATION_BYTES, json);
  if (result != LoadResult::Ok) return result;
  if (!WriterBackupJson::parseOperation(json, operation)) {
    LOG_ERR(MODULE, "Invalid cloud operation journal");
    return LoadResult::Corrupt;
  }
  return LoadResult::Ok;
}

bool WriterBackupStore::saveOperation(const WriterBackup::Operation& operation) {
  std::string json;
  return WriterBackupJson::serializeOperation(operation, json) && writeAtomic(OPERATION_PATH, json);
}

bool WriterBackupStore::clearOperation() {
  const std::string temporary = temporaryPath(OPERATION_PATH);
  const std::string backup = backupPath(OPERATION_PATH);
  bool ok = true;
  if (Storage.exists(OPERATION_PATH)) ok = Storage.remove(OPERATION_PATH) && ok;
  if (Storage.exists(temporary.c_str())) ok = Storage.remove(temporary.c_str()) && ok;
  if (Storage.exists(backup.c_str())) ok = Storage.remove(backup.c_str()) && ok;
  return ok;
}

bool WriterBackupStore::markPendingIfConfigured() {
  WriterBackup::State state;
  const LoadResult loaded = loadState(state);
  if (loaded == LoadResult::Missing) return true;
  if (loaded != LoadResult::Ok) return false;
  if (state.pendingChanges && state.lastResult == WriterBackup::Result::Pending) return true;
  state.pendingChanges = true;
  state.lastResult = WriterBackup::Result::Pending;
  return saveState(state);
}

bool WriterBackupStore::recordResult(const WriterBackup::Result result, const bool keepPending) {
  WriterBackup::State state;
  if (loadState(state) != LoadResult::Ok) return false;
  state.lastResult = result;
  state.pendingChanges = keepPending;
  return saveState(state);
}

bool WriterBackupStore::configureRepository(const WriterBackup::Repository& repository) {
  if (!repository.valid()) return false;
  WriterBackup::State state;
  state.repository = repository;
  state.pendingChanges = true;
  state.lastResult = WriterBackup::Result::Pending;
  return saveState(state);
}

bool WriterBackupStore::disconnect() {
  if (!clearOperation()) return false;
  bool ok = true;
  for (const char* path : {STATE_PATH, MANIFEST_PATH}) {
    const std::string temporary = temporaryPath(path);
    const std::string backup = backupPath(path);
    if (Storage.exists(path)) ok = Storage.remove(path) && ok;
    if (Storage.exists(temporary.c_str())) ok = Storage.remove(temporary.c_str()) && ok;
    if (Storage.exists(backup.c_str())) ok = Storage.remove(backup.c_str()) && ok;
  }
  return ok;
}

bool WriterBackupStore::readBounded(const char* path, const size_t maximumBytes, std::string& value) {
  value.clear();
  HalFile file;
  if (!Storage.openFileForRead(MODULE, path, file)) return false;
  const size_t size = file.fileSize();
  if (size == 0 || size > maximumBytes) {
    file.close();
    return false;
  }
  value.resize(size);
  const int count = file.read(value.data(), size);
  file.close();
  if (count < 0 || static_cast<size_t>(count) != size) {
    value.clear();
    return false;
  }
  return true;
}

bool WriterBackupStore::writeAtomic(const char* path, const std::string& value) {
  if (!path || !WriterDocumentStore::ensureReady()) return false;
  const std::string temporary = temporaryPath(path);
  const std::string backup = backupPath(path);
  if (Storage.exists(temporary.c_str()) && !Storage.remove(temporary.c_str())) return false;
  {
    auto file = Storage.open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
    if (!file) return false;
    if (file.write(value.data(), value.size()) != value.size()) {
      file.close();
      Storage.remove(temporary.c_str());
      return false;
    }
    file.flush();
  }
  {
    auto file = Storage.open(temporary.c_str(), O_RDONLY);
    if (!file || file.fileSize() != value.size()) {
      file.close();
      Storage.remove(temporary.c_str());
      return false;
    }
  }
  const bool hadCurrent = Storage.exists(path);
  if (Storage.exists(backup.c_str()) && !Storage.remove(backup.c_str())) return false;
  if (hadCurrent && !Storage.rename(path, backup.c_str())) return false;
  if (!Storage.rename(temporary.c_str(), path)) {
    if (hadCurrent) Storage.rename(backup.c_str(), path);
    Storage.remove(temporary.c_str());
    return false;
  }
  if (hadCurrent && Storage.exists(backup.c_str())) Storage.remove(backup.c_str());
  return true;
}

bool WriterBackupStore::recoverAtomic(const char* path) {
  const std::string temporary = temporaryPath(path);
  const std::string backup = backupPath(path);
  const auto source = WriterBackup::chooseAtomicRecoverySource(Storage.exists(path), Storage.exists(temporary.c_str()),
                                                               Storage.exists(backup.c_str()));
  switch (source) {
    case WriterBackup::AtomicRecoverySource::Current:
      if (Storage.exists(temporary.c_str())) Storage.remove(temporary.c_str());
      if (Storage.exists(backup.c_str())) Storage.remove(backup.c_str());
      return true;
    case WriterBackup::AtomicRecoverySource::Temporary:
      if (!Storage.rename(temporary.c_str(), path)) return false;
      if (Storage.exists(backup.c_str())) Storage.remove(backup.c_str());
      return true;
    case WriterBackup::AtomicRecoverySource::Backup:
      return Storage.rename(backup.c_str(), path);
    case WriterBackup::AtomicRecoverySource::Missing:
      return true;
  }
  return false;
}
