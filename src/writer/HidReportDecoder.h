#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

struct DecodedHidReport {
  bool valid = false;
  uint8_t modifiers = 0;
  std::array<uint8_t, 6> keys{};
  std::array<uint8_t, 6> pressed{};
  size_t pressedCount = 0;
};

DecodedHidReport decodeHidKeyboardReport(const uint8_t* data, size_t length,
                                         const std::array<uint8_t, 6>& previousKeys);
bool hidReportContainsUsage(const std::array<uint8_t, 6>& keys, uint8_t usage);
