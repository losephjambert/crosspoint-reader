#include "WriterEditorActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "writer/BleKeyboardClient.h"
#include "writer/WriterMode.h"

namespace {
constexpr int EDITOR_FONT_ID = NOTOSERIF_14_FONT_ID;

class DocumentLock final {
 public:
  explicit DocumentLock(SemaphoreHandle_t mutex) : mutex(mutex) {
    if (mutex) xSemaphoreTake(mutex, portMAX_DELAY);
  }
  ~DocumentLock() {
    if (mutex) xSemaphoreGive(mutex);
  }

 private:
  SemaphoreHandle_t mutex;
};

void requestEditorRender() { activityManager.requestUpdate(true); }
}  // namespace

void WriterEditorActivity::onEnter() {
  Activity::onEnter();
  WRITER_KEYBOARD.setStateChangedCallback(nullptr);
  documentMutex = xSemaphoreCreateMutexStatic(&documentMutexStorage);
  if (!documentMutex) {
    LOG_ERR("WREDIT", "Failed to create document mutex");
    requestUpdate();
    return;
  }
  if (!document.begin(WriterDocumentStore::MAX_DOCUMENT_BYTES)) {
    LOG_ERR("WREDIT", "OOM: %u-byte document buffer", static_cast<unsigned>(WriterDocumentStore::MAX_DOCUMENT_BYTES));
    requestUpdate();
    return;
  }

  loadResult = WriterDocumentStore::load(path, document);
  haveKeyboardConfig = WriterDocumentStore::loadKeyboardConfig(keyboardConfig);
  WRITER_KEYBOARD.setStateChangedCallback(requestEditorRender);
  lastSaveAt = millis();
  requestUpdateAndWait();

  if (loadResult == WriterDocumentStore::LoadResult::Ok && haveKeyboardConfig) {
    reconnectKeyboard();
  }
}

void WriterEditorActivity::onExit() {
  if (dirty) save();
  documentMutex = nullptr;
  Activity::onExit();
}

bool WriterEditorActivity::consumeUserActivity() { return WRITER_KEYBOARD.consumeInputActivity(); }

void WriterEditorActivity::markChanged() {
  dirty = true;
  saveFailed = false;
  lastEditAt = millis();
  pendingRender = true;
}

bool WriterEditorActivity::applyInput(const WriterInput& input) {
  switch (input.type) {
    case WriterInputType::Character:
      if (document.insert(std::string_view(&input.character, 1))) return true;
      capacityReached = true;
      return false;
    case WriterInputType::Enter:
      if (document.insert("\n")) return true;
      capacityReached = true;
      return false;
    case WriterInputType::Tab:
      if (document.insert("    ")) return true;
      capacityReached = true;
      return false;
    case WriterInputType::Backspace:
      return document.backspace();
    case WriterInputType::DeleteForward:
      return document.deleteForward();
    case WriterInputType::MoveLeft:
      return document.moveLeft();
    case WriterInputType::MoveRight:
      return document.moveRight();
    case WriterInputType::MoveUp:
      return document.moveUp();
    case WriterInputType::MoveDown:
      return document.moveDown();
    case WriterInputType::LineStart:
      return document.moveLineStart();
    case WriterInputType::LineEnd:
      return document.moveLineEnd();
    case WriterInputType::DocumentStart:
      document.moveDocumentStart();
      return true;
    case WriterInputType::DocumentEnd:
      document.moveDocumentEnd();
      return true;
    default:
      return false;
  }
}

void WriterEditorActivity::processKeyboardEvents() {
  bool saveRequested = false;
  bool closeRequested = false;
  bool newDraftRequested = false;
  HidKeyEvent event;
  size_t processed = 0;
  while (processed++ < 64 && WRITER_KEYBOARD.popKey(event)) {
    const WriterInput input = translateHidKey(event, capsLock);
    if (event.repeated && (input.type == WriterInputType::Save || input.type == WriterInputType::Close ||
                           input.type == WriterInputType::NewDraft || input.type == WriterInputType::ToggleCapsLock)) {
      continue;
    }
    if (input.type == WriterInputType::ToggleCapsLock) {
      capsLock = !capsLock;
      pendingRender = true;
      continue;
    }
    if (input.type == WriterInputType::Save) {
      saveRequested = true;
      continue;
    }
    if (input.type == WriterInputType::Close) {
      closeRequested = true;
      continue;
    }
    if (input.type == WriterInputType::NewDraft) {
      newDraftRequested = true;
      continue;
    }

    DocumentLock lock(documentMutex);
    if (applyInput(input)) {
      const bool mutation = input.type == WriterInputType::Character || input.type == WriterInputType::Enter ||
                            input.type == WriterInputType::Tab || input.type == WriterInputType::Backspace ||
                            input.type == WriterInputType::DeleteForward;
      if (mutation) {
        capacityReached = document.full();
        markChanged();
      } else {
        lastEditAt = millis();
        pendingRender = true;
      }
    }
  }

  if (saveRequested) save();
  if (newDraftRequested) {
    createNewDraft();
    return;
  }
  if (closeRequested) closeEditor();
}

bool WriterEditorActivity::save() {
  if (loadResult != WriterDocumentStore::LoadResult::Ok || !document.ready()) return false;
  DocumentLock lock(documentMutex);
  if (!dirty) return true;
  if (!WriterDocumentStore::saveAtomic(path, document)) {
    saveFailed = true;
    pendingRender = true;
    return false;
  }
  dirty = false;
  saveFailed = false;
  lastSaveAt = millis();
  pendingRender = true;
  return true;
}

void WriterEditorActivity::closeEditor() {
  if (dirty && !save()) return;
  activityManager.goToWriterLibrary();
}

void WriterEditorActivity::createNewDraft() {
  if (dirty && !save()) return;
  std::string newPath;
  if (!WriterDocumentStore::createDraft(newPath)) {
    saveFailed = true;
    pendingRender = true;
    return;
  }
  activityManager.goToWriterEditor(std::move(newPath));
}

void WriterEditorActivity::reconnectKeyboard() {
  if (!haveKeyboardConfig || WRITER_KEYBOARD.isConnected()) return;
  requestUpdateAndWait();
  if (!WRITER_KEYBOARD.connect(keyboardConfig)) {
    LOG_ERR("WREDIT", "Keyboard reconnect failed: %s", WRITER_KEYBOARD.lastError());
  }
  pendingRender = true;
}

void WriterEditorActivity::loop() {
  if (loadResult != WriterDocumentStore::LoadResult::Ok) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) activityManager.goToWriterLibrary();
    return;
  }

  WRITER_KEYBOARD.loop();
  processKeyboardEvents();

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    closeEditor();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) && !WRITER_KEYBOARD.isConnected()) {
    if (haveKeyboardConfig) {
      reconnectKeyboard();
    } else {
      if (dirty && !save()) return;
      activityManager.goToWriterKeyboard();
    }
    return;
  }

  const uint32_t dropped = WRITER_KEYBOARD.droppedKeyCount();
  if (dropped != observedDroppedKeys) {
    LOG_ERR("WREDIT", "Keyboard queue overflow: %u event(s) dropped", static_cast<unsigned>(dropped));
    observedDroppedKeys = dropped;
    pendingRender = true;
  }

  const uint32_t now = millis();
  if (dirty && ((now - lastEditAt >= AUTOSAVE_IDLE_MS && now - lastSaveAt >= AUTOSAVE_MIN_INTERVAL_MS) ||
                now - lastSaveAt >= AUTOSAVE_MAX_INTERVAL_MS)) {
    save();
  }
  if (pendingRender && (now - lastEditAt >= RENDER_IDLE_MS || now - lastRenderRequestAt >= RENDER_MAX_LATENCY_MS)) {
    pendingRender = false;
    lastRenderRequestAt = now;
    requestUpdate();
  }
}

size_t WriterEditorActivity::findLayoutStart() const {
  const size_t cursor = document.cursorPosition();
  if (cursor == 0) return 0;
  const size_t lowerBound = cursor > LAYOUT_LOOKBACK_BYTES ? cursor - LAYOUT_LOOKBACK_BYTES : 0;
  size_t start = cursor;
  size_t newlines = 0;
  while (start > lowerBound && newlines < LAYOUT_LOOKBACK_NEWLINES) {
    --start;
    if (document.data()[start] == '\n') ++newlines;
  }
  if (start > 0 && document.data()[start] == '\n') ++start;
  while (start < cursor && (static_cast<unsigned char>(document.data()[start]) & 0xC0) == 0x80) ++start;
  return start;
}

int WriterEditorActivity::measureRange(const size_t start, const size_t end) {
  if (end <= start) return 0;
  char* bytes = document.mutableData();
  const char saved = bytes[end];
  bytes[end] = '\0';
  const int width = renderer.getTextWidth(EDITOR_FONT_ID, bytes + start);
  bytes[end] = saved;
  return width;
}

size_t WriterEditorActivity::fittingLineEnd(const size_t start, const size_t hardEnd, const int maxWidth) {
  if (start >= hardEnd) return start;
  size_t position = start;
  size_t lastBreak = start;
  const char* bytes = document.data();
  while (position < hardEnd) {
    const size_t previous = position;
    ++position;
    while (position < hardEnd && (static_cast<unsigned char>(bytes[position]) & 0xC0) == 0x80) ++position;
    if (bytes[previous] == ' ' || bytes[previous] == '\t') lastBreak = previous;
    if (measureRange(start, position) <= maxWidth) continue;
    if (previous == start) return position;
    return lastBreak > start ? lastBreak : previous;
  }
  return hardEnd;
}

size_t WriterEditorActivity::buildLayout(const int maxWidth) {
  layoutLineCount = 0;
  cursorLine = 0;
  const size_t length = document.size();
  size_t position = findLayoutStart();
  bool cursorFound = false;

  while (layoutLineCount < layout.size()) {
    if (position == length) {
      layout[layoutLineCount] = {static_cast<uint16_t>(position), static_cast<uint16_t>(position)};
      if (document.cursorPosition() == position) {
        cursorLine = layoutLineCount;
        cursorFound = true;
      }
      ++layoutLineCount;
      break;
    }

    size_t hardEnd = position;
    while (hardEnd < length && document.data()[hardEnd] != '\n') ++hardEnd;
    size_t lineEnd = fittingLineEnd(position, hardEnd, maxWidth);
    if (lineEnd == position && hardEnd > position) ++lineEnd;
    layout[layoutLineCount] = {static_cast<uint16_t>(position), static_cast<uint16_t>(lineEnd)};
    if (document.cursorPosition() >= position && document.cursorPosition() <= lineEnd) {
      cursorLine = layoutLineCount;
      cursorFound = true;
    }
    ++layoutLineCount;

    if (lineEnd < hardEnd) {
      position = lineEnd;
      while (position < hardEnd && document.data()[position] == ' ') ++position;
    } else {
      position = hardEnd < length && document.data()[hardEnd] == '\n' ? hardEnd + 1 : hardEnd;
    }
  }

  if (!cursorFound && layoutLineCount > 0) cursorLine = layoutLineCount - 1;
  return layoutLineCount;
}

void WriterEditorActivity::drawDocument(const int x, const int y, const int width, const int height) {
  const int lineHeight = renderer.getLineHeight(EDITOR_FONT_ID);
  if (lineHeight <= 0) return;
  const size_t visibleLines = std::max(1, height / lineHeight);
  buildLayout(width);
  size_t firstLine = cursorLine > visibleLines * 2 / 3 ? cursorLine - visibleLines * 2 / 3 : 0;
  if (layoutLineCount > visibleLines && firstLine + visibleLines > layoutLineCount) {
    firstLine = layoutLineCount - visibleLines;
  }

  char* bytes = document.mutableData();
  for (size_t row = 0; row < visibleLines && firstLine + row < layoutLineCount; ++row) {
    const LineSpan& line = layout[firstLine + row];
    const int lineY = y + static_cast<int>(row) * lineHeight;
    const char saved = bytes[line.end];
    bytes[line.end] = '\0';
    if (line.end > line.start) renderer.drawText(EDITOR_FONT_ID, x, lineY, bytes + line.start);
    bytes[line.end] = saved;

    if (firstLine + row == cursorLine) {
      const size_t cursor =
          std::clamp(document.cursorPosition(), static_cast<size_t>(line.start), static_cast<size_t>(line.end));
      const int cursorX = x + measureRange(line.start, cursor);
      renderer.drawLine(cursorX, lineY, cursorX, lineY + lineHeight - 3, 3, true);
    }
  }
}

const char* WriterEditorActivity::documentTitle() const {
  const size_t slash = path.rfind('/');
  return path.c_str() + (slash == std::string::npos ? 0 : slash + 1);
}

void WriterEditorActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, documentTitle());

  const int statusY = metrics.topPadding + metrics.headerHeight + 2;
  const int statusHeight = renderer.getLineHeight(SMALL_FONT_ID) + metrics.verticalSpacing;
  const int contentTop = statusY + statusHeight;
  const int contentHeight = height - contentTop - metrics.buttonHintsHeight - metrics.verticalSpacing;

  if (!document.ready()) {
    UITheme::drawCenteredWrappedText(
        renderer, Rect{metrics.contentSidePadding, contentTop, width - metrics.contentSidePadding * 2, contentHeight},
        UI_12_FONT_ID, tr(STR_MEMORY_ERROR), 3);
  } else if (loadResult == WriterDocumentStore::LoadResult::TooLarge) {
    UITheme::drawCenteredWrappedText(
        renderer, Rect{metrics.contentSidePadding, contentTop, width - metrics.contentSidePadding * 2, contentHeight},
        UI_12_FONT_ID, tr(STR_WRITER_TOO_LARGE), 5);
  } else if (loadResult != WriterDocumentStore::LoadResult::Ok) {
    UITheme::drawCenteredWrappedText(
        renderer, Rect{metrics.contentSidePadding, contentTop, width - metrics.contentSidePadding * 2, contentHeight},
        UI_12_FONT_ID, tr(STR_FILE_OPEN_FAILED), 3);
  } else {
    DocumentLock lock(documentMutex);
    char keyboardStatus[96];
    snprintf(keyboardStatus, sizeof(keyboardStatus), "%s", tr(STR_WRITER_KEYBOARD_DISCONNECTED));
    if (WRITER_KEYBOARD.isConnected()) {
      snprintf(keyboardStatus, sizeof(keyboardStatus), "%s", tr(STR_WRITER_KEYBOARD_CONNECTED));
    } else if (WRITER_KEYBOARD.state() == BleKeyboardClient::State::Pairing) {
      snprintf(keyboardStatus, sizeof(keyboardStatus), tr(STR_WRITER_TYPE_PASSKEY_SHORT_FORMAT),
               static_cast<unsigned>(WRITER_KEYBOARD.pairingPasskey()));
    } else if (WRITER_KEYBOARD.state() == BleKeyboardClient::State::Connecting ||
               WRITER_KEYBOARD.state() == BleKeyboardClient::State::Idle) {
      snprintf(keyboardStatus, sizeof(keyboardStatus), "%s", tr(STR_CONNECTING));
    }
    char saveStatus[80];
    const char* stateText = saveFailed        ? tr(STR_WRITER_SAVE_FAILED)
                            : capacityReached ? tr(STR_WRITER_CAPACITY_REACHED)
                            : dirty           ? tr(STR_WRITER_UNSAVED)
                                              : tr(STR_WRITER_SAVED);
    snprintf(saveStatus, sizeof(saveStatus), tr(STR_WRITER_STATUS_FORMAT), stateText,
             static_cast<unsigned>(document.size()), static_cast<unsigned>(document.maxSize()));
    const bool pairing = WRITER_KEYBOARD.state() == BleKeyboardClient::State::Pairing;
    const int saveWidth = pairing ? 0 : renderer.getTextWidth(SMALL_FONT_ID, saveStatus);
    const int keyboardWidth = width - metrics.contentSidePadding * 2 - saveWidth - (pairing ? 0 : 10);
    const auto safeKeyboardStatus = renderer.truncatedText(SMALL_FONT_ID, keyboardStatus, keyboardWidth);
    renderer.drawText(SMALL_FONT_ID, metrics.contentSidePadding, statusY, safeKeyboardStatus.c_str());
    if (!pairing) {
      renderer.drawText(SMALL_FONT_ID,
                        std::max(metrics.contentSidePadding, width - metrics.contentSidePadding - saveWidth), statusY,
                        saveStatus);
    }

    drawDocument(metrics.contentSidePadding, contentTop, width - metrics.contentSidePadding * 2, contentHeight);
  }

  const bool canReconnect = loadResult == WriterDocumentStore::LoadResult::Ok && !WRITER_KEYBOARD.isConnected();
  const auto labels =
      mappedInput.mapLabels(tr(STR_WRITER_DRAFTS), canReconnect ? tr(STR_WRITER_RECONNECT) : "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  // Writer can remain unchanged for minutes. Keep the fast waveform, but include
  // the controller power-off phase so the panel draws nothing between updates.
  renderer.displayBuffer(HalDisplay::FAST_REFRESH, true);
}

bool WriterEditorActivity::handleHomeGesture() {
  if (dirty && !save()) return true;
  WriterMode::exitToReader();
  return true;
}
