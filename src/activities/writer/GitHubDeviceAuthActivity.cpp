#include "GitHubDeviceAuthActivity.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <WiFi.h>

#include <algorithm>
#include <memory>

#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/GitHubBackupClient.h"
#include "network/GitHubHttpTransport.h"
#include "util/QrUtils.h"
#include "writer/GitHubTokenStore.h"
#include "writer/WriterBackupCoordinator.h"
#include "writer/WriterBackupStore.h"

namespace {
void eraseSecret(std::string& value) {
  if (!value.empty()) std::fill(value.begin(), value.end(), '\0');
  value.clear();
}
}  // namespace

void GitHubDeviceAuthActivity::onEnter() {
  Activity::onEnter();
  if (!WriterBackupCoordinator::githubAppConfigured()) {
    fail(tr(STR_WRITER_CLOUD_APP_MISSING));
    return;
  }
  WiFi.mode(WIFI_STA);
  state_ = State::Wifi;
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) { wifiComplete(!result.isCancelled); });
}

void GitHubDeviceAuthActivity::onExit() {
  Activity::onExit();
  eraseSecret(code_.deviceCode);
  eraseSecret(pendingRefreshToken_);
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    silentRestart();
  }
}

bool GitHubDeviceAuthActivity::preventAutoSleep() { return state_ != State::Error; }

void GitHubDeviceAuthActivity::wifiComplete(const bool connected) {
  if (!connected) {
    fail(tr(STR_WIFI_CONN_FAILED));
    return;
  }
  requestCode();
}

void GitHubDeviceAuthActivity::requestCode() {
  state_ = State::RequestingCode;
  requestUpdateAndWait();
  GitHubHttpTransport transport;
  GitHubBackupClient client(transport);
  const auto error = client.requestDeviceCode(WriterBackupCoordinator::clientId(), code_);
  if (error != GitHubClientError::None) {
    fail(tr(STR_WRITER_CLOUD_AUTH_FAILED));
    return;
  }
  flowStartedAt_ = millis();
  lastPollAt_ = flowStartedAt_;
  pollIntervalMs_ = code_.interval * 1000;
  state_ = State::Waiting;
  requestUpdate();
}

void GitHubDeviceAuthActivity::poll() {
  lastPollAt_ = millis();
  GitHubHttpTransport transport;
  GitHubBackupClient client(transport);
  GitHubTokenPollResult result;
  const auto error = client.pollDeviceCode(WriterBackupCoordinator::clientId(), code_.deviceCode, result);
  if (error != GitHubClientError::None) {
    fail(tr(STR_WRITER_CLOUD_AUTH_FAILED));
    return;
  }
  switch (result.status) {
    case GitHubTokenPollStatus::Pending:
      return;
    case GitHubTokenPollStatus::SlowDown:
      pollIntervalMs_ += 5000;
      return;
    case GitHubTokenPollStatus::Success:
      break;
    case GitHubTokenPollStatus::Expired:
    case GitHubTokenPollStatus::Denied:
    case GitHubTokenPollStatus::Failed:
      fail(tr(STR_WRITER_CLOUD_AUTH_FAILED));
      return;
  }
  eraseSecret(pendingRefreshToken_);
  pendingRefreshToken_ = std::move(result.tokens.refreshToken);
  eraseSecret(result.tokens.refreshToken);
  state_ = State::LoadingRepositories;
  requestUpdateAndWait();
  const auto repositoryError = client.listRepositories(result.tokens.accessToken, repositories_);
  // Access tokens are intentionally kept only on this stack/in RAM.
  eraseSecret(result.tokens.accessToken);
  if (repositoryError != GitHubClientError::None) {
    fail(tr(STR_WRITER_CLOUD_AUTH_FAILED));
    return;
  }
  if (repositories_.empty()) {
    fail(tr(STR_WRITER_CLOUD_NO_REPOS));
    return;
  }
  state_ = State::Repositories;
  selected_ = 0;
  requestUpdate();
}

void GitHubDeviceAuthActivity::fail(const std::string& message) {
  state_ = State::Error;
  error_ = message;
  requestUpdate();
}

void GitHubDeviceAuthActivity::chooseRepository() {
  if (selected_ < 0 || selected_ >= static_cast<int>(repositories_.size())) return;
  std::string previousRefreshToken;
  const bool hadPreviousToken = GitHubTokenStore::loadRefreshToken(previousRefreshToken);
  if (!GitHubTokenStore::saveRefreshToken(pendingRefreshToken_)) {
    eraseSecret(previousRefreshToken);
    fail(tr(STR_WRITER_CLOUD_STORAGE_ERROR));
    return;
  }
  if (!WriterBackupStore::configureRepository(repositories_[selected_].repository)) {
    if (hadPreviousToken) {
      if (!GitHubTokenStore::saveRefreshToken(previousRefreshToken)) GitHubTokenStore::clear();
    } else {
      GitHubTokenStore::clear();
    }
    eraseSecret(previousRefreshToken);
    fail(tr(STR_WRITER_CLOUD_STORAGE_ERROR));
    return;
  }
  eraseSecret(previousRefreshToken);
  eraseSecret(pendingRefreshToken_);
  const auto staged =
      WriterBackupCoordinator::stageBackup(WriterBackup::PostAction::Home, WriterBackup::CloseReason::Manual);
  if (staged != WriterBackupCoordinator::StageResult::Staged) {
    fail(tr(STR_WRITER_CLOUD_STORAGE_ERROR));
    return;
  }
  delay(50);
  ESP.restart();
}

void GitHubDeviceAuthActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }
  if (state_ == State::Waiting) {
    const uint32_t now = millis();
    if (now - flowStartedAt_ >= code_.expiresIn * 1000UL) {
      fail(tr(STR_WRITER_CLOUD_AUTH_FAILED));
    } else if (now - lastPollAt_ >= pollIntervalMs_) {
      poll();
    }
    return;
  }
  if (state_ != State::Repositories) return;
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    chooseRepository();
    return;
  }
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int height = renderer.getScreenHeight() - top - metrics.buttonHintsHeight;
  int touched = selected_;
  const auto touch = handleListTouch(touched, repositories_.size(), top, height, true);
  if (touch != ListTouchResult::None) {
    selected_ = touched;
    if (touch == ListTouchResult::Activated) chooseRepository();
    return;
  }
  navigator_.onNextRelease([this] {
    selected_ = ButtonNavigator::nextIndex(selected_, repositories_.size());
    requestUpdate();
  });
  navigator_.onPreviousRelease([this] {
    selected_ = ButtonNavigator::previousIndex(selected_, repositories_.size());
    requestUpdate();
  });
}

void GitHubDeviceAuthActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  const char* heading =
      state_ == State::Repositories ? tr(STR_WRITER_CLOUD_REPOSITORY) : tr(STR_WRITER_CLOUD_AUTHORIZING);
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, heading);
  const int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int contentHeight = height - top - metrics.buttonHintsHeight;
  if (state_ == State::Waiting) {
    const int qrSize = std::min(width - 60, contentHeight - 100);
    QrUtils::drawQrCode(renderer, Rect{(width - qrSize) / 2, top, qrSize, qrSize}, code_.verificationUri);
    renderer.drawCenteredText(UI_10_FONT_ID, top + qrSize + 8, tr(STR_WRITER_CLOUD_DEVICE_INSTRUCTION));
    renderer.drawCenteredText(UI_12_FONT_ID, top + qrSize + 32, code_.userCode.c_str(), true, EpdFontFamily::BOLD);
  } else if (state_ == State::Repositories) {
    GUI.drawList(
        renderer, Rect{0, top, width, contentHeight}, repositories_.size(), selected_,
        [this](int index) { return repositories_[index].repository.name; },
        [this](int index) { return repositories_[index].repository.owner; }, nullptr, nullptr, false);
  } else {
    const char* text = state_ == State::Error            ? error_.c_str()
                       : state_ == State::RequestingCode ? tr(STR_WRITER_CLOUD_WAITING)
                                                         : tr(STR_LOADING);
    UITheme::drawCenteredWrappedText(renderer, Rect{20, top, width - 40, contentHeight}, UI_10_FONT_ID, text, 5);
  }
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), state_ == State::Repositories ? tr(STR_SELECT) : "",
                                            state_ == State::Repositories ? tr(STR_DIR_UP) : "",
                                            state_ == State::Repositories ? tr(STR_DIR_DOWN) : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
