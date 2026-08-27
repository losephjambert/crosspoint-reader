#pragma once

#include <string>

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"
#include "writer/WriterBackupTypes.h"

class WriterBackupSettingsActivity final : public Activity {
 public:
  WriterBackupSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("WriterBackupSettings", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  void reload();
  int itemCount() const;
  std::string title(int index) const;
  std::string subtitle(int index) const;
  void activate();
  void startBackup();
  void startSourceOverride();
  void startRestore();
  void disconnect();
  bool sourceOverrideVisible() const;

  ButtonNavigator navigator_;
  WriterBackup::State state_;
  bool configured_ = false;
  int selected_ = 0;
  std::string message_;
};
