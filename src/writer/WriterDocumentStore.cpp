#include "WriterDocumentStore.h"

#include <FsHelpers.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "WriterBackupCoordinator.h"
#include "WriterFilename.h"

namespace {
constexpr char MODULE[] = "WRSTORE";
constexpr char KEYBOARD_CONFIG_PATH[] = "/.writer/keyboard.cfg";
constexpr char WRITER_STATE_DIRECTORY[] = "/.writer";
constexpr size_t NAME_BUFFER_SIZE = 256;

std::string temporaryPath(const char* path) { return std::string(path) + ".writer.tmp"; }
std::string backupPath(const char* path) { return std::string(path) + ".writer.bak"; }
}  // namespace

bool WriterDocumentStore::ensureReady() {
  if (!Storage.ready()) {
    LOG_ERR(MODULE, "SD card is not ready");
    return false;
  }
  if (!Storage.ensureDirectoryExists(DOCUMENT_DIRECTORY)) {
    LOG_ERR(MODULE, "Failed to create %s", DOCUMENT_DIRECTORY);
    return false;
  }
  if (!Storage.ensureDirectoryExists(WRITER_STATE_DIRECTORY)) {
    LOG_ERR(MODULE, "Failed to create %s", WRITER_STATE_DIRECTORY);
    return false;
  }
  return true;
}

bool WriterDocumentStore::listDocuments(std::vector<WriterDocumentInfo>& documents) {
  documents.clear();
  documents.reserve(MAX_DOCUMENTS);
  if (!ensureReady()) return false;

  auto name = makeUniqueNoThrow<char[]>(NAME_BUFFER_SIZE);
  if (!name) {
    LOG_ERR(MODULE, "OOM: document name buffer");
    return false;
  }

  auto directory = Storage.open(DOCUMENT_DIRECTORY);
  if (!directory || !directory.isDirectory()) {
    LOG_ERR(MODULE, "Cannot open document directory");
    return false;
  }
  directory.rewindDirectory();

  for (auto file = directory.openNextFile(); file && documents.size() < MAX_DOCUMENTS;
       file = directory.openNextFile()) {
    if (file.isDirectory()) continue;
    file.getName(name.get(), NAME_BUFFER_SIZE);
    const std::string_view fileName{name.get()};
    if (fileName.empty() || fileName.front() == '.' || !FsHelpers::hasMarkdownExtension(fileName)) continue;

    WriterDocumentInfo info;
    info.name.assign(fileName);
    info.path.reserve(strlen(DOCUMENT_DIRECTORY) + 1 + fileName.size());
    info.path.assign(DOCUMENT_DIRECTORY);
    info.path.push_back('/');
    info.path.append(fileName);
    info.size = file.fileSize();
    documents.push_back(std::move(info));
  }

  std::sort(documents.begin(), documents.end(),
            [](const WriterDocumentInfo& left, const WriterDocumentInfo& right) { return left.name < right.name; });
  LOG_INF(MODULE, "Listed %u writer documents", static_cast<unsigned>(documents.size()));
  return true;
}

bool WriterDocumentStore::createDraft(std::string& path) {
  if (!ensureReady()) return false;

  char candidate[64];
  for (unsigned index = 1; index <= 999; ++index) {
    snprintf(candidate, sizeof(candidate), "%s/Draft-%03u.md", DOCUMENT_DIRECTORY, index);
    if (Storage.exists(candidate)) continue;
    if (!writeAtomicBytes(candidate, nullptr, 0)) return false;
    path.assign(candidate);
    if (!WriterBackupCoordinator::noteLocalMutation()) {
      LOG_ERR(MODULE, "Draft created, but cloud pending state could not be saved");
    }
    LOG_INF(MODULE, "Created draft %s", candidate);
    return true;
  }

  LOG_ERR(MODULE, "No available draft filename");
  return false;
}

WriterDocumentStore::RenameResult WriterDocumentStore::renameDocument(const std::string& path,
                                                                      const std::string& enteredName,
                                                                      std::string& renamedPath) {
  renamedPath.clear();
  const WriterFilename::Result pathResult = WriterFilename::buildRenamedPath(path, enteredName, renamedPath);
  switch (pathResult) {
    case WriterFilename::Result::Empty:
    case WriterFilename::Result::InvalidCharacter:
    case WriterFilename::Result::ReservedName:
      return RenameResult::InvalidName;
    case WriterFilename::Result::TooLong:
      return RenameResult::TooLong;
    case WriterFilename::Result::InvalidPath:
      renamedPath.clear();
      return RenameResult::NotFound;
    case WriterFilename::Result::Ok:
    case WriterFilename::Result::Unchanged:
      break;
  }

  if (!ensureReady()) {
    renamedPath.clear();
    return RenameResult::StorageError;
  }
  if (!recover(path)) {
    renamedPath.clear();
    return RenameResult::NotFound;
  }
  if (pathResult == WriterFilename::Result::Unchanged) return RenameResult::Unchanged;

  const std::string targetTemporary = temporaryPath(renamedPath.c_str());
  const std::string targetBackup = backupPath(renamedPath.c_str());
  if (Storage.exists(renamedPath.c_str()) || Storage.exists(targetTemporary.c_str()) ||
      Storage.exists(targetBackup.c_str())) {
    renamedPath.clear();
    return RenameResult::AlreadyExists;
  }

  if (!Storage.rename(path.c_str(), renamedPath.c_str())) {
    LOG_ERR(MODULE, "Could not rename %s", path.c_str());
    renamedPath.clear();
    return RenameResult::StorageError;
  }

  LOG_INF(MODULE, "Renamed %s to %s", path.c_str(), renamedPath.c_str());
  if (!WriterBackupCoordinator::noteLocalMutation()) {
    LOG_ERR(MODULE, "Draft renamed, but cloud pending state could not be saved");
  }
  return RenameResult::Ok;
}

WriterDocumentStore::LoadResult WriterDocumentStore::load(const std::string& path, WriterBuffer& buffer) {
  if (!recover(path)) return LoadResult::NotFound;

  HalFile file;
  if (!Storage.openFileForRead(MODULE, path, file)) return LoadResult::ReadError;
  const size_t size = file.fileSize();
  if (size > buffer.maxSize()) {
    LOG_ERR(MODULE, "Document too large: %u > %u", static_cast<unsigned>(size),
            static_cast<unsigned>(buffer.maxSize()));
    return LoadResult::TooLarge;
  }

  const int bytesRead = size == 0 ? 0 : file.read(buffer.mutableData(), size);
  if (bytesRead < 0 || static_cast<size_t>(bytesRead) != size) {
    LOG_ERR(MODULE, "Short read: %d/%u", bytesRead, static_cast<unsigned>(size));
    return LoadResult::ReadError;
  }
  if (!buffer.load(buffer.mutableData(), size)) {
    LOG_ERR(MODULE, "Could not initialize document buffer");
    return LoadResult::ReadError;
  }
  LOG_INF(MODULE, "Loaded %s (%u bytes)", path.c_str(), static_cast<unsigned>(size));
  return LoadResult::Ok;
}

bool WriterDocumentStore::saveAtomic(const std::string& path, const WriterBuffer& buffer) {
  if (!buffer.ready()) return false;
  const bool saved = writeAtomicBytes(path.c_str(), buffer.data(), buffer.size());
  if (saved) {
    if (!WriterBackupCoordinator::noteLocalMutation()) {
      LOG_ERR(MODULE, "Draft saved, but cloud pending state could not be saved");
    }
    LOG_INF(MODULE, "Saved %s (%u bytes)", path.c_str(), static_cast<unsigned>(buffer.size()));
  }
  return saved;
}

bool WriterDocumentStore::writeAtomicBytes(const char* path, const void* bytes, const size_t length) {
  if (!path || !ensureReady()) return false;
  const std::string temporary = temporaryPath(path);
  const std::string backup = backupPath(path);

  if (Storage.exists(temporary.c_str()) && !Storage.remove(temporary.c_str())) {
    LOG_ERR(MODULE, "Cannot remove stale temporary file");
    return false;
  }

  {
    auto file = Storage.open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
    if (!file) {
      LOG_ERR(MODULE, "Cannot create temporary file");
      return false;
    }
    if (length != 0 && file.write(bytes, length) != length) {
      LOG_ERR(MODULE, "Short write to temporary file");
      file.close();
      Storage.remove(temporary.c_str());
      return false;
    }
    file.flush();
  }

  {
    auto verification = Storage.open(temporary.c_str(), O_RDONLY);
    if (!verification || verification.fileSize() != length) {
      LOG_ERR(MODULE, "Temporary file verification failed");
      verification.close();
      Storage.remove(temporary.c_str());
      return false;
    }
  }

  const bool hadCurrent = Storage.exists(path);
  if (Storage.exists(backup.c_str()) && !Storage.remove(backup.c_str())) {
    LOG_ERR(MODULE, "Cannot remove stale backup");
    Storage.remove(temporary.c_str());
    return false;
  }
  if (hadCurrent && !Storage.rename(path, backup.c_str())) {
    LOG_ERR(MODULE, "Cannot stage current document backup");
    Storage.remove(temporary.c_str());
    return false;
  }
  if (!Storage.rename(temporary.c_str(), path)) {
    LOG_ERR(MODULE, "Cannot promote temporary document");
    if (hadCurrent) Storage.rename(backup.c_str(), path);
    Storage.remove(temporary.c_str());
    return false;
  }
  if (hadCurrent && !Storage.remove(backup.c_str())) {
    LOG_ERR(MODULE, "Saved document but could not remove backup");
  }
  return true;
}

bool WriterDocumentStore::recover(const std::string& path) {
  const std::string temporary = temporaryPath(path.c_str());
  const std::string backup = backupPath(path.c_str());
  if (Storage.exists(path.c_str())) {
    if (Storage.exists(temporary.c_str())) Storage.remove(temporary.c_str());
    if (Storage.exists(backup.c_str())) Storage.remove(backup.c_str());
    return true;
  }

  if (Storage.exists(temporary.c_str())) {
    if (Storage.rename(temporary.c_str(), path.c_str())) {
      if (Storage.exists(backup.c_str())) Storage.remove(backup.c_str());
      LOG_INF(MODULE, "Recovered document from temporary file");
      return true;
    }
  }
  if (Storage.exists(backup.c_str()) && Storage.rename(backup.c_str(), path.c_str())) {
    LOG_INF(MODULE, "Recovered document from backup");
    return true;
  }
  return false;
}

bool WriterDocumentStore::loadKeyboardConfig(WriterKeyboardConfig& config) {
  char serialized[160];
  const size_t length = Storage.readFileToBuffer(KEYBOARD_CONFIG_PATH, serialized, sizeof(serialized));
  if (length == 0) return false;
  if (!WriterKeyboardConfig::parse(serialized, length, config)) {
    LOG_ERR(MODULE, "Invalid keyboard configuration");
    return false;
  }
  return true;
}

bool WriterDocumentStore::saveKeyboardConfig(const WriterKeyboardConfig& config) {
  char serialized[128];
  const size_t length = config.serialize(serialized, sizeof(serialized));
  if (length == 0) return false;
  return writeAtomicBytes(KEYBOARD_CONFIG_PATH, serialized, length);
}
