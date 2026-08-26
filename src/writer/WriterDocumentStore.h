#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "WriterBuffer.h"
#include "WriterKeyboardConfig.h"

struct WriterDocumentInfo {
  std::string name;
  std::string path;
  size_t size = 0;
};

class WriterDocumentStore final {
 public:
  static constexpr size_t MAX_DOCUMENT_BYTES = 32 * 1024;
  static constexpr size_t MAX_DOCUMENTS = 64;
  static constexpr const char* DOCUMENT_DIRECTORY = "/Writer";

  enum class LoadResult { Ok, NotFound, TooLarge, ReadError };
  enum class RenameResult { Ok, Unchanged, InvalidName, TooLong, AlreadyExists, NotFound, StorageError };

  static bool ensureReady();
  static bool listDocuments(std::vector<WriterDocumentInfo>& documents);
  static bool createDraft(std::string& path);
  static RenameResult renameDocument(const std::string& path, const std::string& enteredName,
                                     std::string& renamedPath);
  static LoadResult load(const std::string& path, WriterBuffer& buffer);
  static bool saveAtomic(const std::string& path, const WriterBuffer& buffer);
  static bool recover(const std::string& path);

  static bool loadKeyboardConfig(WriterKeyboardConfig& config);
  static bool saveKeyboardConfig(const WriterKeyboardConfig& config);

 private:
  static bool writeAtomicBytes(const char* path, const void* bytes, size_t length);
};
