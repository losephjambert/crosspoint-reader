#pragma once

#include <atomic>
#include <cstddef>
#include <string>

#include "activities/Activity.h"
#include "network/GitHubApiTypes.h"
#include "writer/WriterBackupTypes.h"

class WriterBackupActivity final : public Activity {
 public:
  WriterBackupActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("WriterBackup", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return true; }
  bool handleHomeGesture() override;
  bool handleSleepRequest(bool fromTimeout) override;

 private:
  enum class State : uint8_t { Connecting, WifiSelection, Running, Error, Complete };

  static constexpr uint32_t WIFI_TIMEOUT_MS = 7000;
  static constexpr uint32_t AUTOMATIC_BUDGET_MS = 120000;
  static constexpr uint32_t MANUAL_BUDGET_MS = 300000;
  static constexpr uint16_t CRITICAL_BATTERY_PERCENT = 5;

  void beginSavedWifi();
  void openWifiSelection();
  void wifiSelectionComplete(bool connected);
  void startWorker();
  static void workerTrampoline(void* context);
  void runWorker();
  void updateProgress(const char* stage, size_t current, size_t total);
  void handleWorkerCompletion();
  void fail(GitHubClientError error);
  void cancelOrLeave();
  void retry();
  void completePostAction();
  bool isInteractive() const;
  const char* errorMessage() const;

  WriterBackup::Operation operation_;
  State state_ = State::Connecting;
  GitHubClientError error_ = GitHubClientError::None;
  std::atomic<bool> workerFinished_{false};
  std::atomic<bool> cancelRequested_{false};
  bool completionHandled_ = false;
  bool postActionPending_ = false;
  bool sleepRequested_ = false;
  bool leaveAfterCancel_ = false;
  bool timedOut_ = false;
  bool leaving_ = false;
  uint32_t wifiStartedAt_ = 0;
  uint32_t operationStartedAt_ = 0;
  std::string progressStage_;
  size_t progressCurrent_ = 0;
  size_t progressTotal_ = 0;
};
