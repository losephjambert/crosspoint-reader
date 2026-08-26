#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "activities/Activity.h"
#include "components/themes/BaseTheme.h"
#include "util/ButtonNavigator.h"
#include "writer/WriterDocumentStore.h"

class WriterLibraryActivity final : public Activity {
 public:
  WriterLibraryActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("WriterLibrary", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool handleHomeGesture() override;

 private:
  enum class Tab : uint8_t { Drafts, Keyboard, Count };
  static constexpr uint32_t RENAME_LONG_PRESS_MS = 1000;

  void reloadDocuments();
  void activateSelection();
  void switchTab(int direction = 1);
  void promptRename();
  bool canRenameSelection() const;
  int itemCount() const;
  int& selectedIndexForTab();
  int selectedIndexForTab() const;
  std::string itemTitle(int index) const;
  std::string itemSubtitle(int index) const;
  std::vector<TabInfo> tabs() const;

  ButtonNavigator buttonNavigator;
  std::vector<WriterDocumentInfo> documents;
  WriterKeyboardConfig keyboardConfig;
  Tab tab = Tab::Drafts;
  int selectedIndex[static_cast<int>(Tab::Count)] = {1, 1};
  bool storageReady = false;
  bool renameLongPressFired = false;
  std::string renameStatusPath;
  std::string renameStatus;
};
