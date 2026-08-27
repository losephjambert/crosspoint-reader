#include "WriterBackupActivity.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <I18n.h>
#include <Logging.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <memory>

#include "MappedInputManager.h"
#include "PowerTransitions.h"
#include "SilentRestart.h"
#include "WifiCredentialStore.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/GitHubBackupClient.h"
#include "network/GitHubHttpTransport.h"
#include "writer/WriterBackupCoordinator.h"
#include "writer/WriterBackupStore.h"

namespace {
constexpr char MODULE[] = "WRCLOUD";

void eraseSecret(std::string& value) {
  if (!value.empty()) std::fill(value.begin(), value.end(), '\0');
  value.clear();
}
}  // namespace

void WriterBackupActivity::onEnter() {
  Activity::onEnter();
  if (WriterBackupStore::loadOperation(operation_) != WriterBackupStore::LoadResult::Ok ||
      operation_.type == WriterBackup::OperationType::None) {
    fail(GitHubClientError::LocalStorage);
    return;
  }
  operationStartedAt_ = millis();
  if (!WriterBackupCoordinator::githubAppConfigured()) {
    fail(GitHubClientError::InvalidConfiguration);
    return;
  }
  if (!gpio.isUsbConnected() && powerManager.getBatteryPercentage() <= CRITICAL_BATTERY_PERCENT) {
    fail(GitHubClientError::Cancelled);
    WriterBackupStore::recordResult(WriterBackup::Result::LowBattery, true);
    return;
  }
  beginSavedWifi();
}

void WriterBackupActivity::onExit() {
  Activity::onExit();
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    WiFi.mode(WIFI_OFF);
    delay(30);
    if (!leaving_) silentRestart();
  }
}

bool WriterBackupActivity::isInteractive() const { return operation_.closeReason == WriterBackup::CloseReason::Manual; }

void WriterBackupActivity::beginSavedWifi() {
  state_ = State::Connecting;
  error_ = GitHubClientError::None;
  completionHandled_ = false;
  cancelRequested_.store(false, std::memory_order_relaxed);
  {
    RenderLock lock(*this);
    WIFI_STORE.loadFromFile();
  }
  std::string ssid = WIFI_STORE.getLastConnectedSsid();
  auto credential = ssid.empty() ? std::optional<WifiCredential>{} : WIFI_STORE.findCredential(ssid);
  if (!credential && WIFI_STORE.getCredentialCount() != 0) credential = WIFI_STORE.getCredentialAt(0);
  if (!credential) {
    if (isInteractive()) {
      openWifiSelection();
    } else {
      fail(GitHubClientError::NoWifi);
    }
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(30);
  WiFi.begin(credential->ssid.c_str(), credential->password.c_str());
  wifiStartedAt_ = millis();
  requestUpdate();
}

void WriterBackupActivity::openWifiSelection() {
  state_ = State::WifiSelection;
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) { wifiSelectionComplete(!result.isCancelled); });
}

void WriterBackupActivity::wifiSelectionComplete(const bool connected) {
  if (!connected || WiFi.status() != WL_CONNECTED) {
    fail(GitHubClientError::NoWifi);
    return;
  }
  startWorker();
}

void WriterBackupActivity::startWorker() {
  state_ = State::Running;
  error_ = GitHubClientError::None;
  workerFinished_.store(false, std::memory_order_relaxed);
  completionHandled_ = false;
  cancelRequested_.store(false, std::memory_order_relaxed);
  timedOut_ = false;
  sleepRequested_ = false;
  leaveAfterCancel_ = false;
  operationStartedAt_ = millis();
  {
    RenderLock lock(*this);
    progressStage_ = operation_.type == WriterBackup::OperationType::Restore ? tr(STR_WRITER_CLOUD_RESTORING)
                                                                             : tr(STR_WRITER_CLOUD_BACKING_UP);
    progressCurrent_ = 0;
    progressTotal_ = 0;
  }
  requestUpdateAndWait();
  if (xTaskCreate(&WriterBackupActivity::workerTrampoline, "WriterCloud", 12288, this, 1, nullptr) != pdPASS) {
    fail(GitHubClientError::LocalStorage);
  }
}

void WriterBackupActivity::workerTrampoline(void* context) {
  static_cast<WriterBackupActivity*>(context)->runWorker();
  vTaskDelete(nullptr);
}

void WriterBackupActivity::runWorker() {
  HalPowerManager::Lock powerLock;
  GitHubHttpTransport transport;
  GitHubBackupClient client(transport);
  std::string accessToken;
  GitHubClientError result = client.refreshAccessToken(WriterBackupCoordinator::clientId(), accessToken);
  if (result == GitHubClientError::None) {
    const auto progress = [this](const char* stage, const size_t current, const size_t total) {
      updateProgress(stage, current, total);
    };
    result = operation_.type == WriterBackup::OperationType::Restore
                 ? client.restore(accessToken, &cancelRequested_, progress)
                 : client.backup(accessToken, &cancelRequested_, progress, operation_.useLocalAsSource);
  }
  eraseSecret(accessToken);
  error_ = result;
  workerFinished_.store(true, std::memory_order_release);
  requestUpdate(true);
}

void WriterBackupActivity::updateProgress(const char* stage, const size_t current, const size_t total) {
  {
    RenderLock lock(*this);
    progressStage_ = stage ? stage : "";
    progressCurrent_ = current;
    progressTotal_ = total;
  }
  requestUpdate(true);
}

void WriterBackupActivity::fail(const GitHubClientError error) {
  error_ = error;
  state_ = State::Error;
  const WriterBackup::Result result = GitHubBackupClient::backupResultForError(error);
  if (result != WriterBackup::Result::Cancelled || operation_.closeReason != WriterBackup::CloseReason::Manual) {
    WriterBackupStore::recordResult(result, true);
  }
  if (!isInteractive()) {
    WriterBackupStore::clearOperation();
    postActionPending_ = true;
  }
  requestUpdate();
}

void WriterBackupActivity::handleWorkerCompletion() {
  if (completionHandled_ || !workerFinished_.load(std::memory_order_acquire)) return;
  completionHandled_ = true;
  if (leaveAfterCancel_ && error_ == GitHubClientError::Cancelled) {
    bool journalUpdated = false;
    if (operation_.type == WriterBackup::OperationType::Restore) {
      operation_.paused = true;
      journalUpdated = WriterBackupStore::saveOperation(operation_);
    } else {
      journalUpdated =
          WriterBackupStore::recordResult(WriterBackup::Result::Cancelled, true) && WriterBackupStore::clearOperation();
    }
    if (!journalUpdated) {
      fail(GitHubClientError::LocalStorage);
      return;
    }
    state_ = State::Error;
    postActionPending_ = true;
    requestUpdate();
    return;
  }
  if (sleepRequested_ && error_ == GitHubClientError::Cancelled) {
    if (operation_.type == WriterBackup::OperationType::Backup) {
      WriterBackupStore::recordResult(WriterBackup::Result::Cancelled, true);
      WriterBackupStore::clearOperation();
    }
    state_ = State::Error;
    postActionPending_ = true;
    requestUpdate();
    return;
  }
  if (timedOut_ && error_ == GitHubClientError::Cancelled) error_ = GitHubClientError::Network;
  if (error_ != GitHubClientError::None) {
    fail(error_);
    return;
  }
  WriterBackupStore::clearOperation();
  state_ = State::Complete;
  postActionPending_ = true;
  requestUpdate();
}

void WriterBackupActivity::retry() {
  if (WiFi.status() == WL_CONNECTED) {
    startWorker();
  } else {
    openWifiSelection();
  }
}

void WriterBackupActivity::cancelOrLeave() {
  if (state_ == State::Running) {
    leaveAfterCancel_ = true;
    cancelRequested_.store(true, std::memory_order_relaxed);
    {
      RenderLock lock(*this);
      progressStage_ = tr(STR_WRITER_CLOUD_LOCAL_ONLY);
    }
    requestUpdate();
    return;
  }
  bool journalUpdated = false;
  if (operation_.type == WriterBackup::OperationType::Restore) {
    operation_.paused = true;
    journalUpdated = WriterBackupStore::saveOperation(operation_);
  } else {
    journalUpdated = WriterBackupStore::clearOperation();
  }
  if (!journalUpdated) {
    fail(GitHubClientError::LocalStorage);
    return;
  }
  leaving_ = true;
  silentRestart();
}

void WriterBackupActivity::completePostAction() {
  if (!postActionPending_) return;
  postActionPending_ = false;
  leaving_ = true;
  if (sleepRequested_ || operation_.postAction == WriterBackup::PostAction::Sleep) {
    enterDeepSleep(operation_.closeReason == WriterBackup::CloseReason::AutomaticSleep);
  } else {
    silentRestart();
  }
}

bool WriterBackupActivity::handleHomeGesture() {
  cancelOrLeave();
  return true;
}

bool WriterBackupActivity::handleSleepRequest(const bool) {
  if (leaving_) return false;
  sleepRequested_ = true;
  if (state_ == State::Running) {
    cancelRequested_.store(true, std::memory_order_relaxed);
    {
      RenderLock lock(*this);
      progressStage_ = tr(STR_WRITER_CLOUD_LOCAL_ONLY);
    }
    requestUpdate();
    return true;
  }
  if (operation_.type == WriterBackup::OperationType::Backup) {
    WriterBackupStore::recordResult(WriterBackup::Result::Cancelled, true);
    WriterBackupStore::clearOperation();
  }
  state_ = State::Error;
  postActionPending_ = true;
  requestUpdate();
  return true;
}

const char* WriterBackupActivity::errorMessage() const {
  if (!gpio.isUsbConnected() && powerManager.getBatteryPercentage() <= CRITICAL_BATTERY_PERCENT) {
    return tr(STR_WRITER_CLOUD_LOCAL_ONLY);
  }
  switch (error_) {
    case GitHubClientError::NoWifi:
    case GitHubClientError::Network:
      return tr(STR_WRITER_CLOUD_NO_WIFI);
    case GitHubClientError::Authentication:
    case GitHubClientError::InvalidConfiguration:
      return tr(STR_WRITER_CLOUD_RECONNECT);
    case GitHubClientError::RepositoryUnavailable:
    case GitHubClientError::RemoteChanged:
      return tr(STR_WRITER_CLOUD_CHANGED);
    case GitHubClientError::LocalStorage:
      return tr(STR_WRITER_CLOUD_STORAGE_ERROR);
    case GitHubClientError::RateLimited:
    case GitHubClientError::InvalidResponse:
    case GitHubClientError::Cancelled:
    case GitHubClientError::None:
      return tr(STR_WRITER_CLOUD_LOCAL_ONLY);
  }
  return tr(STR_WRITER_CLOUD_ERROR);
}

void WriterBackupActivity::loop() {
  if (state_ == State::Connecting) {
    if (WiFi.status() == WL_CONNECTED) {
      startWorker();
      return;
    }
    if (millis() - wifiStartedAt_ >= WIFI_TIMEOUT_MS) {
      WiFi.disconnect();
      fail(GitHubClientError::NoWifi);
      return;
    }
  }
  if (state_ == State::Running) handleWorkerCompletion();
  if (state_ == State::Running && !cancelRequested_.load(std::memory_order_relaxed)) {
    const uint32_t budget = isInteractive() ? MANUAL_BUDGET_MS : AUTOMATIC_BUDGET_MS;
    if (millis() - operationStartedAt_ >= budget) {
      timedOut_ = true;
      cancelRequested_.store(true, std::memory_order_relaxed);
      {
        RenderLock lock(*this);
        progressStage_ = tr(STR_WRITER_CLOUD_LOCAL_ONLY);
      }
      requestUpdate();
    }
  }
  if (postActionPending_) {
    completePostAction();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    cancelOrLeave();
    return;
  }
  if (state_ == State::Error && mappedInput.wasReleased(MappedInputManager::Button::Confirm)) retry();
}

void WriterBackupActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, tr(STR_WRITER_CLOUD_BACKUP));
  const int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int contentHeight = height - top - metrics.buttonHintsHeight;
  const char* message = nullptr;
  if (state_ == State::Error) {
    message = errorMessage();
  } else if (state_ == State::Complete) {
    message = operation_.type == WriterBackup::OperationType::Restore ? tr(STR_WRITER_CLOUD_RESTORE_COMPLETE)
                                                                      : tr(STR_WRITER_CLOUD_COMPLETE);
  } else if (state_ == State::Connecting || state_ == State::WifiSelection) {
    message = tr(STR_WRITER_CLOUD_NO_WIFI);
  } else {
    message = progressStage_.c_str();
  }
  UITheme::drawCenteredWrappedText(renderer, Rect{20, top, width - 40, contentHeight - 50}, UI_10_FONT_ID, message, 5);
  if (state_ == State::Running && progressTotal_ != 0) {
    GUI.drawProgressBar(renderer,
                        Rect{metrics.contentSidePadding, height - metrics.buttonHintsHeight - 40,
                             width - metrics.contentSidePadding * 2, metrics.progressBarHeight},
                        progressCurrent_, progressTotal_);
  }
  const char* runningBackLabel = operation_.type == WriterBackup::OperationType::Restore
                                     ? tr(STR_WRITER_CLOUD_RESTORE_LATER)
                                     : tr(STR_WRITER_CLOUD_CANCEL_LATER);
  const char* backLabel = state_ == State::Running ? runningBackLabel : tr(STR_BACK);
  const auto labels =
      mappedInput.mapLabels(backLabel, state_ == State::Error && isInteractive() ? tr(STR_RETRY) : "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
