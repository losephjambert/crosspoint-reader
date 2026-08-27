#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "activities/Activity.h"
#include "writer/HidKeymap.h"
#include "writer/WriterBuffer.h"
#include "writer/WriterDocumentStore.h"
#include "writer/WriterKeyboardConfig.h"

class WriterEditorActivity final : public Activity {
 public:
  WriterEditorActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string documentPath)
      : Activity("WriterEditor", renderer, mappedInput), path(std::move(documentPath)) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return true; }
  bool prepareForSessionClose() override { return !dirty || save(); }
  bool handleHomeGesture() override;

 private:
  struct LineSpan {
    uint16_t start = 0;
    uint16_t end = 0;
  };

  static constexpr size_t MAX_LAYOUT_LINES = 160;
  static constexpr size_t LAYOUT_LOOKBACK_BYTES = 4096;
  static constexpr size_t LAYOUT_LOOKBACK_NEWLINES = 60;
  static constexpr uint32_t RENDER_IDLE_MS = 220;
  static constexpr uint32_t RENDER_MAX_LATENCY_MS = 900;
  static constexpr uint32_t AUTOSAVE_IDLE_MS = 1800;
  static constexpr uint32_t AUTOSAVE_MIN_INTERVAL_MS = 7000;
  static constexpr uint32_t AUTOSAVE_MAX_INTERVAL_MS = 30000;

  void processKeyboardEvents();
  bool applyInput(const WriterInput& input);
  bool save();
  void closeEditor();
  void createNewDraft();
  void reconnectKeyboard();
  void markChanged();

  size_t buildLayout(int maxWidth);
  size_t findLayoutStart() const;
  size_t fittingLineEnd(size_t start, size_t hardEnd, int maxWidth);
  int measureRange(size_t start, size_t end);
  void drawDocument(int x, int y, int width, int height);
  const char* documentTitle() const;

  std::string path;
  WriterBuffer document;
  WriterKeyboardConfig keyboardConfig;
  WriterDocumentStore::LoadResult loadResult = WriterDocumentStore::LoadResult::ReadError;
  std::array<LineSpan, MAX_LAYOUT_LINES> layout{};
  size_t layoutLineCount = 0;
  size_t cursorLine = 0;

  StaticSemaphore_t documentMutexStorage{};
  SemaphoreHandle_t documentMutex = nullptr;

  bool haveKeyboardConfig = false;
  bool capsLock = false;
  bool dirty = false;
  bool saveFailed = false;
  bool capacityReached = false;
  bool pendingRender = false;
  uint32_t lastEditAt = 0;
  uint32_t lastSaveAt = 0;
  uint32_t lastRenderRequestAt = 0;
  uint32_t observedDroppedKeys = 0;
};
