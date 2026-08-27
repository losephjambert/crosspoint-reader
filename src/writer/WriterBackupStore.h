#pragma once

#include <string>

#include "WriterBackupTypes.h"

class WriterBackupStore final {
 public:
  enum class LoadResult { Ok, Missing, Corrupt, StorageError };

  static constexpr char STATE_PATH[] = "/.writer/cloud-backup.json";
  static constexpr char MANIFEST_PATH[] = "/.writer/cloud-manifest.json";
  static constexpr char OPERATION_PATH[] = "/.writer/cloud-operation.json";
  static constexpr char RESTORE_DIRECTORY[] = "/.writer/restore.tmp";

  static LoadResult loadState(WriterBackup::State& state);
  static bool saveState(const WriterBackup::State& state);
  static LoadResult loadManifest(WriterBackup::Manifest& manifest);
  static bool saveManifest(const WriterBackup::Manifest& manifest);
  static LoadResult loadOperation(WriterBackup::Operation& operation);
  static bool saveOperation(const WriterBackup::Operation& operation);
  static bool clearOperation();

  // Mutation hook. An unconfigured device has no cloud state to update and is
  // considered successful. Corrupt configured state fails closed.
  static bool markPendingIfConfigured();
  static bool recordResult(WriterBackup::Result result, bool keepPending = true);
  static bool configureRepository(const WriterBackup::Repository& repository);
  static bool disconnect();

  static bool readBounded(const char* path, size_t maximumBytes, std::string& value);
  static bool writeAtomic(const char* path, const std::string& value);
  static bool recoverAtomic(const char* path);
};
