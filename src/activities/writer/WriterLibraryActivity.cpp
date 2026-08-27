#include "WriterLibraryActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <memory>
#include <utility>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "writer/BleKeyboardClient.h"
#include "writer/WriterBackupStore.h"
#include "writer/WriterFilename.h"
#include "writer/WriterMode.h"

namespace {
void requestWriterRender() { activityManager.requestUpdate(true); }

constexpr StrId TAB_NAME_IDS[] = {StrId::STR_WRITER_DRAFTS, StrId::STR_WRITER_KEYBOARD_TAB};
}  // namespace

void WriterLibraryActivity::onEnter() {
  Activity::onEnter();
  WRITER_KEYBOARD.setStateChangedCallback(nullptr);
  reloadDocuments();
  WriterDocumentStore::loadKeyboardConfig(keyboardConfig);
  selectedIndex[static_cast<int>(Tab::Drafts)] = storageReady ? 1 : 0;
  selectedIndex[static_cast<int>(Tab::Keyboard)] = 1;
  WRITER_KEYBOARD.setStateChangedCallback(requestWriterRender);
  requestUpdate();
}

void WriterLibraryActivity::onExit() {
  documents.clear();
  Activity::onExit();
}

void WriterLibraryActivity::reloadDocuments() { storageReady = WriterDocumentStore::listDocuments(documents); }

void WriterLibraryActivity::activateSelection() {
  if (selectedIndexForTab() == 0) {
    switchTab();
    return;
  }

  const int listIndex = selectedIndexForTab() - 1;
  if (tab == Tab::Keyboard) {
    activityManager.goToWriterKeyboard();
    return;
  }

  if (!storageReady) return;
  if (listIndex == 0) {
    std::string path;
    if (!WriterDocumentStore::createDraft(path)) {
      LOG_ERR("WRLIB", "Failed to create draft");
      requestUpdate();
      return;
    }
    activityManager.goToWriterEditor(std::move(path));
    return;
  }

  if (listIndex == 1) {
    activityManager.goToWriterBackupSettings();
    return;
  }

  const size_t documentIndex = static_cast<size_t>(listIndex - 2);
  if (documentIndex < documents.size()) activityManager.goToWriterEditor(documents[documentIndex].path);
}

void WriterLibraryActivity::switchTab(const int direction) {
  const int count = static_cast<int>(Tab::Count);
  int next = (static_cast<int>(tab) + direction) % count;
  if (next < 0) next += count;
  tab = static_cast<Tab>(next);
  selectedIndexForTab() = std::clamp(selectedIndexForTab(), 0, itemCount());
  renameStatus.clear();
  renameStatusPath.clear();
  requestUpdate();
}

bool WriterLibraryActivity::canRenameSelection() const {
  return tab == Tab::Drafts && storageReady && selectedIndexForTab() >= 3 &&
         static_cast<size_t>(selectedIndexForTab() - 3) < documents.size();
}

void WriterLibraryActivity::promptRename() {
  if (!canRenameSelection()) return;
  const size_t documentIndex = static_cast<size_t>(selectedIndexForTab() - 3);
  const std::string originalPath = documents[documentIndex].path;
  const std::string initialName = WriterFilename::stem(documents[documentIndex].name);

  startActivityForResult(
      std::make_unique<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_WRITER_RENAME_TITLE), initialName,
                                              WriterFilename::MAX_STEM_BYTES + 3, InputType::Text),
      [this, originalPath](const ActivityResult& result) {
        if (result.isCancelled) return;

        const auto& keyboardResult = std::get<KeyboardResult>(result.data);
        std::string renamedPath;
        const auto renameResult = WriterDocumentStore::renameDocument(originalPath, keyboardResult.text, renamedPath);

        renameStatusPath = originalPath;
        switch (renameResult) {
          case WriterDocumentStore::RenameResult::Ok:
          case WriterDocumentStore::RenameResult::Unchanged:
            reloadDocuments();
            if (renameResult == WriterDocumentStore::RenameResult::Ok) renameStatusPath = renamedPath;
            for (size_t i = 0; i < documents.size(); ++i) {
              if (documents[i].path == renameStatusPath) {
                selectedIndexForTab() = static_cast<int>(i) + 3;
                break;
              }
            }
            renameStatus.clear();
            break;
          case WriterDocumentStore::RenameResult::InvalidName:
            renameStatus = tr(STR_WRITER_RENAME_INVALID);
            break;
          case WriterDocumentStore::RenameResult::TooLong:
            renameStatus = tr(STR_WRITER_RENAME_TOO_LONG);
            break;
          case WriterDocumentStore::RenameResult::AlreadyExists:
            renameStatus = tr(STR_WRITER_RENAME_EXISTS);
            break;
          case WriterDocumentStore::RenameResult::NotFound:
            renameStatus = tr(STR_WRITER_RENAME_NOT_FOUND);
            renameStatusPath.clear();
            reloadDocuments();
            selectedIndexForTab() = std::min(selectedIndexForTab(), itemCount());
            break;
          case WriterDocumentStore::RenameResult::StorageError:
            renameStatus = tr(STR_WRITER_RENAME_FAILED);
            break;
        }
        requestUpdate();
      });
}

int WriterLibraryActivity::itemCount() const {
  if (!storageReady) return 0;
  if (tab == Tab::Keyboard) return 1;
  return 2 + static_cast<int>(documents.size());
}

int& WriterLibraryActivity::selectedIndexForTab() { return selectedIndex[static_cast<int>(tab)]; }

int WriterLibraryActivity::selectedIndexForTab() const { return selectedIndex[static_cast<int>(tab)]; }

std::vector<TabInfo> WriterLibraryActivity::tabs() const {
  std::vector<TabInfo> result;
  result.reserve(static_cast<int>(Tab::Count));
  for (int index = 0; index < static_cast<int>(Tab::Count); ++index) {
    result.push_back({I18N.get(TAB_NAME_IDS[index]), static_cast<int>(tab) == index});
  }
  return result;
}

void WriterLibraryActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    WriterMode::exitToReader();
    return;
  }

  if (renameLongPressFired) {
    if (!mappedInput.isPressed(MappedInputManager::Button::Confirm)) renameLongPressFired = false;
    return;
  }
  if (canRenameSelection() && mappedInput.isPressed(MappedInputManager::Button::Confirm) &&
      mappedInput.getHeldTime() >= RENAME_LONG_PRESS_MS) {
    renameLongPressFired = true;
    promptRename();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateSelection();
    return;
  }

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int tabTop = metrics.topPadding + metrics.headerHeight;
  const int contentTop = tabTop + metrics.tabBarHeight + metrics.verticalSpacing;
  const int contentHeight = renderer.getScreenHeight() - contentTop - metrics.buttonHintsHeight;
  int touchX = 0;
  int touchY = 0;
  if (mappedInput.wasScreenTouchDown(touchX, touchY) || mappedInput.wasScreenTapped(touchX, touchY)) {
    int touchedTab = -1;
    if (GUI.tabIndexFromPoint(renderer, Rect{0, tabTop, renderer.getScreenWidth(), metrics.tabBarHeight}, tabs(),
                              touchX, touchY, touchedTab)) {
      tab = static_cast<Tab>(touchedTab);
      selectedIndexForTab() = 0;
      renameStatus.clear();
      renameStatusPath.clear();
      requestUpdate();
      return;
    }
  }

  int touchedIndex = std::max(0, selectedIndexForTab() - 1);
  const auto touch = handleListTouch(touchedIndex, itemCount(), contentTop, contentHeight, true);
  if (touch != ListTouchResult::None) {
    selectedIndexForTab() = touchedIndex + 1;
    renameStatus.clear();
    renameStatusPath.clear();
    if (touch == ListTouchResult::Activated) activateSelection();
    return;
  }

  const int ringSize = itemCount() + 1;
  buttonNavigator.onNextRelease([this, ringSize] {
    selectedIndexForTab() = ButtonNavigator::nextIndex(selectedIndexForTab(), ringSize);
    renameStatus.clear();
    renameStatusPath.clear();
    requestUpdate();
  });
  buttonNavigator.onPreviousRelease([this, ringSize] {
    selectedIndexForTab() = ButtonNavigator::previousIndex(selectedIndexForTab(), ringSize);
    renameStatus.clear();
    renameStatusPath.clear();
    requestUpdate();
  });
}

std::string WriterLibraryActivity::itemTitle(const int index) const {
  if (tab == Tab::Keyboard) {
    if (keyboardConfig.valid()) return keyboardConfig.name[0] ? keyboardConfig.name : keyboardConfig.address;
    return tr(STR_WRITER_PAIR_KEYBOARD);
  }
  if (index == 0) return tr(STR_WRITER_NEW_DRAFT);
  if (index == 1) return tr(STR_WRITER_CLOUD_BACKUP);
  const size_t documentIndex = static_cast<size_t>(index - 2);
  if (documentIndex >= documents.size()) return {};
  return WriterFilename::stem(documents[documentIndex].name);
}

std::string WriterLibraryActivity::itemSubtitle(const int index) const {
  if (tab == Tab::Keyboard) {
    if (WRITER_KEYBOARD.isConnected()) return tr(STR_WRITER_KEYBOARD_CONNECTED);
    if (keyboardConfig.valid()) return tr(STR_WRITER_KEYBOARD_SAVED_HINT);
    return tr(STR_WRITER_KEYBOARD_PAIR_HINT);
  }
  if (index == 0) {
    if (!renameStatus.empty() && renameStatusPath.empty()) return renameStatus;
    return tr(STR_WRITER_NEW_DRAFT_HINT);
  }
  if (index == 1) {
    WriterBackup::State state;
    const WriterBackup::State* statePtr =
        WriterBackupStore::loadState(state) == WriterBackupStore::LoadResult::Ok ? &state : nullptr;
    switch (WriterBackup::displayStatus(statePtr)) {
      case WriterBackup::DisplayStatus::SetUp:
        return tr(STR_WRITER_CLOUD_SET_UP);
      case WriterBackup::DisplayStatus::BackedUp:
        return tr(STR_WRITER_CLOUD_BACKED_UP);
      case WriterBackup::DisplayStatus::Pending:
        return tr(STR_WRITER_CLOUD_PENDING);
      case WriterBackup::DisplayStatus::NoWifi:
        return tr(STR_WRITER_CLOUD_NO_WIFI);
      case WriterBackup::DisplayStatus::Reconnect:
        return tr(STR_WRITER_CLOUD_RECONNECT);
      case WriterBackup::DisplayStatus::RemoteChanged:
        return tr(STR_WRITER_CLOUD_CHANGED);
      case WriterBackup::DisplayStatus::Error:
        return tr(STR_WRITER_CLOUD_ERROR);
    }
  }
  const size_t documentIndex = static_cast<size_t>(index - 2);
  if (documentIndex >= documents.size()) return {};
  const auto& document = documents[documentIndex];
  if (!renameStatus.empty() && document.path == renameStatusPath) return renameStatus;

  char sizeText[96];
  const bool selected = selectedIndexForTab() == index + 1;
  snprintf(sizeText, sizeof(sizeText), selected ? tr(STR_WRITER_BYTES_RENAME_FORMAT) : tr(STR_WRITER_BYTES_FORMAT),
           static_cast<unsigned>(document.size));
  return sizeText;
}

void WriterLibraryActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, tr(STR_WRITER_TITLE));

  const int tabTop = metrics.topPadding + metrics.headerHeight;
  GUI.drawTabBar(renderer, Rect{0, tabTop, width, metrics.tabBarHeight}, tabs(), selectedIndexForTab() == 0);

  const int contentTop = tabTop + metrics.tabBarHeight + metrics.verticalSpacing;
  const int contentHeight = height - contentTop - metrics.buttonHintsHeight;
  if (!storageReady) {
    UITheme::drawCenteredWrappedText(
        renderer, Rect{metrics.contentSidePadding, contentTop, width - metrics.contentSidePadding * 2, contentHeight},
        UI_12_FONT_ID, tr(STR_WRITER_SD_REQUIRED), 4);
  } else {
    GUI.drawList(
        renderer, Rect{0, contentTop, width, contentHeight}, itemCount(), selectedIndexForTab() - 1,
        [this](int index) { return itemTitle(index); }, [this](int index) { return itemSubtitle(index); }, nullptr,
        nullptr, false);
  }

  const bool onTabBar = selectedIndexForTab() == 0;
  const char* confirm = "";
  if (onTabBar) {
    confirm = tab == Tab::Drafts ? tr(STR_WRITER_KEYBOARD_TAB) : tr(STR_WRITER_DRAFTS);
  } else if (tab == Tab::Keyboard) {
    confirm = tr(STR_SELECT);
  } else if (storageReady) {
    confirm = selectedIndexForTab() == 1 ? tr(STR_WRITER_CREATE) : tr(STR_OPEN);
  }
  const auto labels = mappedInput.mapLabels(tr(STR_READER_MODE), confirm, tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}

bool WriterLibraryActivity::handleHomeGesture() {
  WriterMode::exitToReader();
  return true;
}
