#include "WriterBackupSettingsActivity.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <WiFi.h>

#include <algorithm>
#include <memory>

#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/ActivityManager.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/reader/QrDisplayActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/GitHubBackupClient.h"
#include "network/GitHubHttpTransport.h"
#include "writer/GitHubTokenStore.h"
#include "writer/WriterBackupCoordinator.h"
#include "writer/WriterBackupStore.h"

void WriterBackupSettingsActivity::onEnter() {
  Activity::onEnter();
  reload();
  requestUpdate();
}

void WriterBackupSettingsActivity::onExit() {
  Activity::onExit();
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    WiFi.mode(WIFI_OFF);
    delay(30);
    silentRestart();
  }
}

void WriterBackupSettingsActivity::reload() {
  configured_ = WriterBackupStore::loadState(state_) == WriterBackupStore::LoadResult::Ok && state_.configured();
  selected_ = std::clamp(selected_, 0, std::max(0, itemCount() - 1));
}

bool WriterBackupSettingsActivity::sourceOverrideVisible() const {
  return configured_ && state_.lastResult == WriterBackup::Result::RemoteChanged;
}

int WriterBackupSettingsActivity::itemCount() const { return configured_ ? (sourceOverrideVisible() ? 5 : 4) : 2; }

std::string WriterBackupSettingsActivity::title(const int index) const {
  if (!configured_) {
    return index == 0 ? tr(STR_WRITER_CLOUD_INSTALL_APP) : tr(STR_WRITER_CLOUD_CONNECT_GITHUB);
  }
  switch (index) {
    case 0:
      return tr(STR_WRITER_CLOUD_BACK_UP_NOW);
    case 1:
      return tr(STR_WRITER_CLOUD_RESTORE);
    case 2:
      return tr(STR_WRITER_CLOUD_CHANGE_REPO);
    case 3:
      return sourceOverrideVisible() ? tr(STR_WRITER_CLOUD_USE_LOCAL) : tr(STR_WRITER_CLOUD_DISCONNECT);
    case 4:
      return tr(STR_WRITER_CLOUD_DISCONNECT);
    default:
      return {};
  }
}

std::string WriterBackupSettingsActivity::subtitle(const int index) const {
  if (!message_.empty() && index == selected_) return message_;
  if (!configured_) {
    return index == 0 ? tr(STR_WRITER_CLOUD_INSTALL_HINT) : tr(STR_WRITER_CLOUD_CONNECT_HINT);
  }
  if (index == 0) {
    switch (WriterBackup::displayStatus(&state_)) {
      case WriterBackup::DisplayStatus::BackedUp:
        return tr(STR_WRITER_CLOUD_BACKED_UP);
      case WriterBackup::DisplayStatus::NoWifi:
        return tr(STR_WRITER_CLOUD_NO_WIFI);
      case WriterBackup::DisplayStatus::Reconnect:
        return tr(STR_WRITER_CLOUD_RECONNECT);
      case WriterBackup::DisplayStatus::RemoteChanged:
        return tr(STR_WRITER_CLOUD_CHANGED);
      case WriterBackup::DisplayStatus::Pending:
        return tr(STR_WRITER_CLOUD_PENDING);
      default:
        return tr(STR_WRITER_CLOUD_ERROR);
    }
  }
  if (index == 1) return state_.repository.owner + "/" + state_.repository.name;
  if (index == 2) return state_.repository.owner + "/" + state_.repository.name;
  return "";
}

void WriterBackupSettingsActivity::startBackup() {
  const auto staged =
      WriterBackupCoordinator::stageBackup(WriterBackup::PostAction::Home, WriterBackup::CloseReason::Manual);
  if (staged == WriterBackupCoordinator::StageResult::NoChanges) {
    message_ = tr(STR_WRITER_CLOUD_BACKED_UP);
    requestUpdate();
    return;
  }
  if (staged != WriterBackupCoordinator::StageResult::Staged) {
    message_ = tr(STR_WRITER_CLOUD_STORAGE_ERROR);
    requestUpdate();
    return;
  }
  delay(50);
  ESP.restart();
}

void WriterBackupSettingsActivity::startSourceOverride() {
  startActivityForResult(
      std::make_unique<ConfirmationActivity>(renderer, mappedInput, tr(STR_WRITER_CLOUD_USE_LOCAL),
                                             tr(STR_WRITER_CLOUD_USE_LOCAL_BODY_1)),
      [this](const ActivityResult& first) {
        if (first.isCancelled) return;
        startActivityForResult(
            std::make_unique<ConfirmationActivity>(renderer, mappedInput, tr(STR_WRITER_CLOUD_USE_LOCAL),
                                                   tr(STR_WRITER_CLOUD_USE_LOCAL_BODY_2)),
            [this](const ActivityResult& second) {
              if (second.isCancelled) return;
              const auto staged = WriterBackupCoordinator::stageBackup(WriterBackup::PostAction::Home,
                                                                       WriterBackup::CloseReason::Manual, true);
              if (staged != WriterBackupCoordinator::StageResult::Staged) {
                message_ = tr(STR_WRITER_CLOUD_STORAGE_ERROR);
                requestUpdate();
                return;
              }
              delay(50);
              ESP.restart();
            });
      });
}

void WriterBackupSettingsActivity::startRestore() {
  startActivityForResult(std::make_unique<ConfirmationActivity>(renderer, mappedInput, tr(STR_WRITER_CLOUD_RESTORE),
                                                                tr(STR_WRITER_CLOUD_RESTORE_BODY)),
                         [this](const ActivityResult& result) {
                           if (result.isCancelled) return;
                           if (!WriterBackupCoordinator::stageRestore()) {
                             message_ = tr(STR_WRITER_CLOUD_STORAGE_ERROR);
                             requestUpdate();
                             return;
                           }
                           delay(50);
                           ESP.restart();
                         });
}

void WriterBackupSettingsActivity::disconnect() {
  WiFi.mode(WIFI_STA);
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) {
                           if (!result.isCancelled && WiFi.status() == WL_CONNECTED) {
                             GitHubHttpTransport transport;
                             GitHubBackupClient client(transport);
                             // Revocation is best-effort. Local disconnect must still succeed if
                             // the network or GitHub is unavailable.
                             client.revokeStoredRefreshToken();
                           }
                           const bool tokenCleared = GitHubTokenStore::clear();
                           const bool stateCleared = WriterBackupStore::disconnect();
                           WiFi.disconnect(false);
                           WiFi.mode(WIFI_OFF);
                           if (tokenCleared && stateCleared) {
                             silentRestart();
                             return;
                           }
                           message_ = tr(STR_WRITER_CLOUD_STORAGE_ERROR);
                           reload();
                           requestUpdate();
                         });
}

void WriterBackupSettingsActivity::activate() {
  message_.clear();
  if (!configured_) {
    if (selected_ == 0) {
      if (!WriterBackupCoordinator::githubAppConfigured()) {
        message_ = tr(STR_WRITER_CLOUD_APP_MISSING);
        requestUpdate();
        return;
      }
      startActivityForResult(
          std::make_unique<QrDisplayActivity>(renderer, mappedInput, WriterBackupCoordinator::installationUrl()),
          [this](const ActivityResult&) { requestUpdate(); });
    } else {
      if (!WriterBackupCoordinator::githubAppConfigured()) {
        message_ = tr(STR_WRITER_CLOUD_APP_MISSING);
        requestUpdate();
        return;
      }
      startActivityForResult(
          std::make_unique<ConfirmationActivity>(renderer, mappedInput, tr(STR_WRITER_CLOUD_CONNECT_GITHUB),
                                                 tr(STR_WRITER_CLOUD_PRIVACY_BODY)),
          [](const ActivityResult& result) {
            if (!result.isCancelled) activityManager.goToGitHubDeviceAuth();
          });
    }
    return;
  }
  switch (selected_) {
    case 0:
      startBackup();
      break;
    case 1:
      startRestore();
      break;
    case 2:
      activityManager.goToGitHubDeviceAuth();
      break;
    case 3:
      if (sourceOverrideVisible()) {
        startSourceOverride();
        break;
      }
      [[fallthrough]];
    case 4:
      startActivityForResult(
          std::make_unique<ConfirmationActivity>(renderer, mappedInput, tr(STR_WRITER_CLOUD_DISCONNECT),
                                                 tr(STR_WRITER_CLOUD_DISCONNECT_BODY)),
          [this](const ActivityResult& result) {
            if (result.isCancelled) return;
            disconnect();
          });
      break;
  }
}

void WriterBackupSettingsActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activate();
    return;
  }
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int height = renderer.getScreenHeight() - top - metrics.buttonHintsHeight;
  int touched = selected_;
  const auto touch = handleListTouch(touched, itemCount(), top, height, true);
  if (touch != ListTouchResult::None) {
    selected_ = touched;
    message_.clear();
    if (touch == ListTouchResult::Activated) activate();
    return;
  }
  navigator_.onNextRelease([this] {
    selected_ = ButtonNavigator::nextIndex(selected_, itemCount());
    message_.clear();
    requestUpdate();
  });
  navigator_.onPreviousRelease([this] {
    selected_ = ButtonNavigator::previousIndex(selected_, itemCount());
    message_.clear();
    requestUpdate();
  });
}

void WriterBackupSettingsActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, tr(STR_WRITER_CLOUD_BACKUP));
  const int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int contentHeight = height - top - metrics.buttonHintsHeight;
  GUI.drawList(
      renderer, Rect{0, top, width, contentHeight}, itemCount(), selected_, [this](int index) { return title(index); },
      [this](int index) { return subtitle(index); }, nullptr, nullptr, false);
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
