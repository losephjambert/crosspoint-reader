#pragma once

#include <array>
#include <string>

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"
#include "writer/BleKeyboardClient.h"
#include "writer/WriterKeyboardConfig.h"

class WriterKeyboardActivity final : public Activity {
 public:
  WriterKeyboardActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("WriterKeyboard", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return true; }
  bool handleHomeGesture() override;

 private:
  void refreshDevices();
  void connectSelected();
  int itemCount() const;
  BleKeyboardClient::Device itemAt(int index) const;
  std::string itemTitle(int index) const;
  std::string itemSubtitle(int index) const;

  ButtonNavigator buttonNavigator;
  WriterKeyboardConfig savedConfig;
  std::array<BleKeyboardClient::Device, BleKeyboardClient::MAX_DISCOVERED_DEVICES> devices{};
  std::array<BleKeyboardClient::Device, BleKeyboardClient::MAX_DISCOVERED_DEVICES> latestDevices{};
  size_t deviceCount = 0;
  int selectedIndex = 0;
  bool haveSavedConfig = false;
  bool connecting = false;
  mutable portMUX_TYPE devicesMux = portMUX_INITIALIZER_UNLOCKED;
};
