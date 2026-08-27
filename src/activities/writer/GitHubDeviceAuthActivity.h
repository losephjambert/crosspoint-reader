#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "activities/Activity.h"
#include "network/GitHubApiTypes.h"
#include "util/ButtonNavigator.h"

class GitHubDeviceAuthActivity final : public Activity {
 public:
  GitHubDeviceAuthActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("GitHubDeviceAuth", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override;

 private:
  enum class State { Wifi, RequestingCode, Waiting, LoadingRepositories, Repositories, Error };

  void wifiComplete(bool connected);
  void requestCode();
  void poll();
  void fail(const std::string& message);
  void chooseRepository();

  State state_ = State::Wifi;
  GitHubDeviceCode code_;
  std::vector<GitHubRepository> repositories_;
  std::string pendingRefreshToken_;
  ButtonNavigator navigator_;
  std::string error_;
  uint32_t flowStartedAt_ = 0;
  uint32_t lastPollAt_ = 0;
  uint32_t pollIntervalMs_ = 5000;
  int selected_ = 0;
};
