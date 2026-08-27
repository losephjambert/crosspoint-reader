#pragma once

#include "WriterBackupTypes.h"

class WriterBackupCoordinator final {
 public:
  enum class StageResult { NotConfigured, NoChanges, Staged, StorageError };

  // Records a successful local mutation in both durable state and a process-
  // local fallback. The fallback prevents a transient state-file failure from
  // making the same running Writer session look clean at close time.
  static bool noteLocalMutation();
  static StageResult stageBackup(WriterBackup::PostAction postAction, WriterBackup::CloseReason closeReason,
                                 bool useLocalAsSource = false);
  static bool stageRestore(WriterBackup::PostAction postAction = WriterBackup::PostAction::Home);
  static bool hasPendingOperation(WriterBackup::Operation* operation = nullptr);
  static const char* clientId();
  static const char* installationUrl();
  static bool githubAppConfigured();
};
