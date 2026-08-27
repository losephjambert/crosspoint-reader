#include "WriterBackupCoordinator.h"

#include "WriterBackupStore.h"

#ifndef WRITER_GITHUB_CLIENT_ID
#define WRITER_GITHUB_CLIENT_ID ""
#endif

#ifndef WRITER_GITHUB_INSTALL_URL
#define WRITER_GITHUB_INSTALL_URL ""
#endif

namespace {
bool localMutationObserved = false;
}

bool WriterBackupCoordinator::noteLocalMutation() {
  localMutationObserved = true;
  return WriterBackupStore::markPendingIfConfigured();
}

WriterBackupCoordinator::StageResult WriterBackupCoordinator::stageBackup(const WriterBackup::PostAction postAction,
                                                                          const WriterBackup::CloseReason closeReason,
                                                                          const bool useLocalAsSource) {
  WriterBackup::State state;
  const auto loaded = WriterBackupStore::loadState(state);
  if (loaded == WriterBackupStore::LoadResult::Missing) return StageResult::NotConfigured;
  if (loaded != WriterBackupStore::LoadResult::Ok || !state.configured()) return StageResult::StorageError;
  if (!state.pendingChanges && !localMutationObserved) return StageResult::NoChanges;
  WriterBackup::Operation operation;
  operation.type = WriterBackup::OperationType::Backup;
  operation.postAction = postAction;
  operation.closeReason = closeReason;
  operation.useLocalAsSource = useLocalAsSource;
  return WriterBackupStore::saveOperation(operation) ? StageResult::Staged : StageResult::StorageError;
}

bool WriterBackupCoordinator::stageRestore(const WriterBackup::PostAction postAction) {
  WriterBackup::State state;
  if (WriterBackupStore::loadState(state) != WriterBackupStore::LoadResult::Ok || !state.configured()) return false;
  WriterBackup::Operation operation;
  if (WriterBackupStore::loadOperation(operation) != WriterBackupStore::LoadResult::Ok ||
      operation.type != WriterBackup::OperationType::Restore) {
    operation = {};
    operation.type = WriterBackup::OperationType::Restore;
    operation.closeReason = WriterBackup::CloseReason::Manual;
  }
  operation.postAction = postAction;
  operation.paused = false;
  return WriterBackupStore::saveOperation(operation);
}

bool WriterBackupCoordinator::hasPendingOperation(WriterBackup::Operation* operation) {
  WriterBackup::Operation loaded;
  if (WriterBackupStore::loadOperation(loaded) != WriterBackupStore::LoadResult::Ok) return false;
  if (loaded.paused) return false;
  if (operation) *operation = loaded;
  return true;
}

const char* WriterBackupCoordinator::clientId() { return WRITER_GITHUB_CLIENT_ID; }
const char* WriterBackupCoordinator::installationUrl() { return WRITER_GITHUB_INSTALL_URL; }
bool WriterBackupCoordinator::githubAppConfigured() { return clientId()[0] != '\0' && installationUrl()[0] != '\0'; }
