#include "HidReportDecoder.h"

#include <algorithm>

bool hidReportContainsUsage(const std::array<uint8_t, 6>& keys, const uint8_t usage) {
  return std::find(keys.begin(), keys.end(), usage) != keys.end();
}

DecodedHidReport decodeHidKeyboardReport(const uint8_t* data, const size_t length,
                                         const std::array<uint8_t, 6>& previousKeys) {
  DecodedHidReport report;
  if (!data) return report;

  const size_t offset = length == 9 ? 1 : 0;
  if (length - offset != 8) return report;

  report.valid = true;
  report.modifiers = data[offset];
  for (size_t index = 0; index < report.keys.size(); ++index) {
    const uint8_t usage = data[offset + 2 + index];
    report.keys[index] = usage;
    if (usage == 0 || usage == 1 || hidReportContainsUsage(previousKeys, usage)) continue;
    report.pressed[report.pressedCount++] = usage;
  }
  return report;
}
