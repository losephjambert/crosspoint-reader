#include "HidKeymap.h"

namespace {
constexpr uint8_t MOD_LEFT_CTRL = 0x01;
constexpr uint8_t MOD_LEFT_SHIFT = 0x02;
constexpr uint8_t MOD_LEFT_ALT = 0x04;
constexpr uint8_t MOD_RIGHT_CTRL = 0x10;
constexpr uint8_t MOD_RIGHT_SHIFT = 0x20;
constexpr uint8_t MOD_RIGHT_ALT = 0x40;

char punctuationForUsage(const uint8_t usage, const bool shifted) {
  switch (usage) {
    case 0x1E:
      return shifted ? '!' : '1';
    case 0x1F:
      return shifted ? '@' : '2';
    case 0x20:
      return shifted ? '#' : '3';
    case 0x21:
      return shifted ? '$' : '4';
    case 0x22:
      return shifted ? '%' : '5';
    case 0x23:
      return shifted ? '^' : '6';
    case 0x24:
      return shifted ? '&' : '7';
    case 0x25:
      return shifted ? '*' : '8';
    case 0x26:
      return shifted ? '(' : '9';
    case 0x27:
      return shifted ? ')' : '0';
    case 0x2C:
      return ' ';
    case 0x2D:
      return shifted ? '_' : '-';
    case 0x2E:
      return shifted ? '+' : '=';
    case 0x2F:
      return shifted ? '{' : '[';
    case 0x30:
      return shifted ? '}' : ']';
    case 0x31:
      return shifted ? '|' : '\\';
    case 0x33:
      return shifted ? ':' : ';';
    case 0x34:
      return shifted ? '"' : '\'';
    case 0x35:
      return shifted ? '~' : '`';
    case 0x36:
      return shifted ? '<' : ',';
    case 0x37:
      return shifted ? '>' : '.';
    case 0x38:
      return shifted ? '?' : '/';
    default:
      return '\0';
  }
}
}  // namespace

WriterInput translateHidKey(const HidKeyEvent& event, const bool capsLock) {
  const bool ctrl = (event.modifiers & (MOD_LEFT_CTRL | MOD_RIGHT_CTRL)) != 0;
  const bool alt = (event.modifiers & (MOD_LEFT_ALT | MOD_RIGHT_ALT)) != 0;
  const bool shifted = (event.modifiers & (MOD_LEFT_SHIFT | MOD_RIGHT_SHIFT)) != 0;

  if (ctrl && !alt) {
    switch (event.usage) {
      case 0x16:  // S
        return {WriterInputType::Save};
      case 0x14:  // Q
        return {WriterInputType::Close};
      case 0x11:  // N
        return {WriterInputType::NewDraft};
      case 0x4A:  // Home
        return {WriterInputType::DocumentStart};
      case 0x4D:  // End
        return {WriterInputType::DocumentEnd};
      default:
        return {};
    }
  }

  if (ctrl || alt) return {};

  switch (event.usage) {
    case 0x28:
      return {WriterInputType::Enter};
    case 0x29:
      return {WriterInputType::Close};
    case 0x2A:
      return {WriterInputType::Backspace};
    case 0x2B:
      return {WriterInputType::Tab};
    case 0x39:
      return {WriterInputType::ToggleCapsLock};
    case 0x4A:
      return {WriterInputType::LineStart};
    case 0x4C:
      return {WriterInputType::DeleteForward};
    case 0x4D:
      return {WriterInputType::LineEnd};
    case 0x4F:
      return {WriterInputType::MoveRight};
    case 0x50:
      return {WriterInputType::MoveLeft};
    case 0x51:
      return {WriterInputType::MoveDown};
    case 0x52:
      return {WriterInputType::MoveUp};
    default:
      break;
  }

  if (event.usage >= 0x04 && event.usage <= 0x1D) {
    const bool uppercase = shifted != capsLock;
    const char base = static_cast<char>('a' + event.usage - 0x04);
    return {WriterInputType::Character, static_cast<char>(uppercase ? base - ('a' - 'A') : base)};
  }

  const char punctuation = punctuationForUsage(event.usage, shifted);
  if (punctuation != '\0') return {WriterInputType::Character, punctuation};
  return {};
}
