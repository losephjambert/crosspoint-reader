#include "WriterKeyboardActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "writer/WriterDocumentStore.h"
#include "writer/WriterMode.h"

namespace {
void requestPairingRender() { activityManager.requestUpdate(true); }
}  // namespace

void WriterKeyboardActivity::onEnter() {
  Activity::onEnter();
  WRITER_KEYBOARD.setStateChangedCallback(nullptr);
  haveSavedConfig = WriterDocumentStore::loadKeyboardConfig(savedConfig);
  if (!WRITER_KEYBOARD.begin() || !WRITER_KEYBOARD.startScan()) {
    LOG_ERR("WRPAIR", "BLE keyboard scan failed: %s", WRITER_KEYBOARD.lastError());
  }
  refreshDevices();
  WRITER_KEYBOARD.setStateChangedCallback(requestPairingRender);
  requestUpdate();
}

void WriterKeyboardActivity::onExit() {
  WRITER_KEYBOARD.stopScan();
  Activity::onExit();
}

void WriterKeyboardActivity::refreshDevices() {
  const size_t latestCount = WRITER_KEYBOARD.copyDiscoveredDevices(latestDevices.data(), latestDevices.size());
  portENTER_CRITICAL(&devicesMux);
  devices = latestDevices;
  deviceCount = latestCount;
  const int count = static_cast<int>(deviceCount) + (haveSavedConfig ? 1 : 0);
  portEXIT_CRITICAL(&devicesMux);
  if (selectedIndex >= count) selectedIndex = count > 0 ? count - 1 : 0;
}

int WriterKeyboardActivity::itemCount() const {
  portENTER_CRITICAL(&devicesMux);
  const int count = static_cast<int>(deviceCount) + (haveSavedConfig ? 1 : 0);
  portEXIT_CRITICAL(&devicesMux);
  return count;
}

BleKeyboardClient::Device WriterKeyboardActivity::itemAt(const int index) const {
  BleKeyboardClient::Device device;
  if (haveSavedConfig && index == 0) {
    snprintf(device.address, sizeof(device.address), "%s", savedConfig.address);
    snprintf(device.name, sizeof(device.name), "%s", savedConfig.name);
    device.addressType = savedConfig.addressType;
    return device;
  }
  const int discoveredIndex = index - (haveSavedConfig ? 1 : 0);
  portENTER_CRITICAL(&devicesMux);
  if (discoveredIndex >= 0 && static_cast<size_t>(discoveredIndex) < deviceCount) device = devices[discoveredIndex];
  portEXIT_CRITICAL(&devicesMux);
  return device;
}

std::string WriterKeyboardActivity::itemTitle(const int index) const {
  const auto item = itemAt(index);
  return item.name[0] ? item.name : item.address;
}

std::string WriterKeyboardActivity::itemSubtitle(const int index) const {
  if (haveSavedConfig && index == 0) return tr(STR_WRITER_SAVED_KEYBOARD);
  const auto item = itemAt(index);
  char detail[48];
  snprintf(detail, sizeof(detail), tr(STR_WRITER_DEVICE_DETAIL_FORMAT), item.address, item.rssi);
  return detail;
}

void WriterKeyboardActivity::connectSelected() {
  if (connecting || itemCount() == 0) return;
  connecting = true;
  const auto device = itemAt(selectedIndex);
  WRITER_KEYBOARD.stopScan();
  requestUpdateAndWait();

  if (WRITER_KEYBOARD.connect(device)) {
    WriterKeyboardConfig config;
    if (config.set(device.address, device.addressType, device.name) &&
        WriterDocumentStore::saveKeyboardConfig(config)) {
      LOG_INF("WRPAIR", "Saved keyboard %s", device.address);
    } else {
      LOG_ERR("WRPAIR", "Keyboard connected but config save failed");
    }
    activityManager.goToWriterLibrary();
    return;
  }
  connecting = false;
  requestUpdate();
}

void WriterKeyboardActivity::loop() {
  refreshDevices();
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    activityManager.goToWriterLibrary();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (WRITER_KEYBOARD.isConnected()) {
      activityManager.goToWriterLibrary();
    } else {
      connectSelected();
    }
    return;
  }

  if (itemCount() > 0) {
    buttonNavigator.onNextRelease([this] {
      selectedIndex = ButtonNavigator::nextIndex(selectedIndex, itemCount());
      requestUpdate();
    });
    buttonNavigator.onPreviousRelease([this] {
      selectedIndex = ButtonNavigator::previousIndex(selectedIndex, itemCount());
      requestUpdate();
    });
  }
}

void WriterKeyboardActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, tr(STR_WRITER_PAIR_KEYBOARD));
  const int contentTop = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int contentHeight = height - contentTop - metrics.buttonHintsHeight;

  const auto state = WRITER_KEYBOARD.state();
  if (state == BleKeyboardClient::State::Pairing) {
    char passkeyText[96];
    snprintf(passkeyText, sizeof(passkeyText), tr(STR_WRITER_TYPE_PASSKEY_FORMAT),
             static_cast<unsigned>(WRITER_KEYBOARD.pairingPasskey()));
    UITheme::drawCenteredWrappedText(
        renderer, Rect{metrics.contentSidePadding, contentTop, width - metrics.contentSidePadding * 2, contentHeight},
        UI_12_FONT_ID, passkeyText, 5, true, EpdFontFamily::BOLD);
  } else if (state == BleKeyboardClient::State::Connecting || connecting) {
    UITheme::drawCenteredWrappedText(
        renderer, Rect{metrics.contentSidePadding, contentTop, width - metrics.contentSidePadding * 2, contentHeight},
        UI_12_FONT_ID, tr(STR_CONNECTING), 3);
  } else if (state == BleKeyboardClient::State::Failed) {
    UITheme::drawCenteredWrappedText(
        renderer, Rect{metrics.contentSidePadding, contentTop, width - metrics.contentSidePadding * 2, contentHeight},
        UI_12_FONT_ID, tr(STR_WRITER_PAIR_FAILED), 4);
  } else if (WRITER_KEYBOARD.isConnected()) {
    UITheme::drawCenteredWrappedText(
        renderer, Rect{metrics.contentSidePadding, contentTop, width - metrics.contentSidePadding * 2, contentHeight},
        UI_12_FONT_ID, tr(STR_WRITER_KEYBOARD_CONNECTED), 3);
  } else if (itemCount() == 0) {
    const char* message =
        state == BleKeyboardClient::State::Scanning ? tr(STR_WRITER_SCANNING_KEYBOARDS) : tr(STR_WRITER_NO_KEYBOARDS);
    UITheme::drawCenteredWrappedText(
        renderer, Rect{metrics.contentSidePadding, contentTop, width - metrics.contentSidePadding * 2, contentHeight},
        UI_12_FONT_ID, message, 4);
  } else {
    GUI.drawList(
        renderer, Rect{0, contentTop, width, contentHeight}, itemCount(), selectedIndex,
        [this](int index) { return itemTitle(index); }, [this](int index) { return itemSubtitle(index); }, nullptr,
        nullptr, false);
  }

  const char* confirm = itemCount() > 0 || WRITER_KEYBOARD.isConnected() ? tr(STR_SELECT) : "";
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), confirm, tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH, true);
}

bool WriterKeyboardActivity::handleHomeGesture() {
  WriterMode::exitToReader();
  return true;
}
