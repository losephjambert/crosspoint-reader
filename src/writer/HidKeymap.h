#pragma once

#include <cstdint>

struct HidKeyEvent {
  uint8_t modifiers = 0;
  uint8_t usage = 0;
  bool repeated = false;
};

enum class WriterInputType : uint8_t {
  None,
  Character,
  Enter,
  Tab,
  Backspace,
  DeleteForward,
  MoveLeft,
  MoveRight,
  MoveUp,
  MoveDown,
  LineStart,
  LineEnd,
  DocumentStart,
  DocumentEnd,
  Save,
  Close,
  NewDraft,
  ToggleCapsLock,
};

struct WriterInput {
  WriterInputType type = WriterInputType::None;
  char character = '\0';
};

WriterInput translateHidKey(const HidKeyEvent& event, bool capsLock);
