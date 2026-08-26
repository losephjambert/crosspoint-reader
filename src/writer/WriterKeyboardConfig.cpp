#include "WriterKeyboardConfig.h"

#include <cstdio>
#include <cstring>

namespace {
constexpr char CONFIG_HEADER[] = "XTEINK_WRITER_KEYBOARD_V1";

bool isHex(const char value) {
  return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f') || (value >= 'A' && value <= 'F');
}

bool isAddress(const char* address) {
  if (!address || strlen(address) != 17) return false;
  for (size_t i = 0; i < 17; ++i) {
    if ((i + 1) % 3 == 0) {
      if (address[i] != ':') return false;
    } else if (!isHex(address[i])) {
      return false;
    }
  }
  return true;
}

void copySanitizedName(char* destination, const size_t capacity, const char* source) {
  if (!destination || capacity == 0) return;
  size_t index = 0;
  if (source) {
    while (source[index] != '\0' && index + 1 < capacity) {
      const char value = source[index];
      destination[index] = (value == '\r' || value == '\n') ? ' ' : value;
      ++index;
    }
  }
  destination[index] = '\0';
}
}  // namespace

bool WriterKeyboardConfig::valid() const { return isAddress(address) && addressType <= 3; }

bool WriterKeyboardConfig::set(const char* newAddress, const uint8_t newAddressType, const char* newName) {
  if (!isAddress(newAddress) || newAddressType > 3) return false;
  memcpy(address, newAddress, sizeof(address));
  addressType = newAddressType;
  copySanitizedName(name, sizeof(name), newName);
  return true;
}

size_t WriterKeyboardConfig::serialize(char* output, const size_t outputCapacity) const {
  if (!valid() || !output || outputCapacity == 0) return 0;
  const int written = snprintf(output, outputCapacity, "%s\n%s\n%u\n%s\n", CONFIG_HEADER, address,
                               static_cast<unsigned>(addressType), name);
  if (written < 0 || static_cast<size_t>(written) >= outputCapacity) return 0;
  return static_cast<size_t>(written);
}

bool WriterKeyboardConfig::parse(const char* input, const size_t inputLength, WriterKeyboardConfig& output) {
  if (!input || inputLength == 0 || inputLength >= 160) return false;

  char copy[160];
  memcpy(copy, input, inputLength);
  copy[inputLength] = '\0';

  char* save = nullptr;
  const char* header = strtok_r(copy, "\r\n", &save);
  const char* parsedAddress = strtok_r(nullptr, "\r\n", &save);
  const char* typeText = strtok_r(nullptr, "\r\n", &save);
  const char* parsedName = strtok_r(nullptr, "\r\n", &save);
  if (!header || !parsedAddress || !typeText || strcmp(header, CONFIG_HEADER) != 0) return false;
  if (strlen(typeText) != 1 || typeText[0] < '0' || typeText[0] > '3') return false;

  WriterKeyboardConfig candidate;
  if (!candidate.set(parsedAddress, static_cast<uint8_t>(typeText[0] - '0'), parsedName ? parsedName : ""))
    return false;
  output = candidate;
  return true;
}
