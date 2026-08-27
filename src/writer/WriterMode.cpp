#include "WriterMode.h"

#include <Arduino.h>
#include <Logging.h>

#include "BleKeyboardClient.h"
#include "WriterBackupCoordinator.h"
#include "activities/Activity.h"
#include "activities/ActivityManager.h"

void WriterMode::exitToReader() {
  const auto staged =
      WriterBackupCoordinator::stageBackup(WriterBackup::PostAction::Home, WriterBackup::CloseReason::Home);
  if (staged == WriterBackupCoordinator::StageResult::Staged) {
    LOG_INF("WRITER", "Restarting into cloud backup");
    delay(50);
    ESP.restart();
    return;
  }
  if (staged == WriterBackupCoordinator::StageResult::StorageError) {
    LOG_ERR("WRITER", "Could not stage cloud backup; local drafts remain saved");
  }
  if (WRITER_KEYBOARD.wasStarted()) {
    // NimBLE teardown has shown heap corruption and per-cycle leaks on real X4 forks.
    // A restart is the deterministic boundary that gives Reader mode all BLE memory back.
    LOG_INF("WRITER", "Restarting to reclaim BLE memory for Reader mode");
    delay(50);
    ESP.restart();
    return;
  }
  activityManager.goHome(HomeMenuItem::WRITER);
}
