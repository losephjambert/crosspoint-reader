#include <gtest/gtest.h>

#include <array>

#include "HidReportDecoder.h"

TEST(HidReportDecoderTest, DecodesBootKeyboardPressTransitions) {
  const std::array<uint8_t, 8> firstReport{0x02, 0, 0x04, 0x05, 0, 0, 0, 0};
  const auto first = decodeHidKeyboardReport(firstReport.data(), firstReport.size(), {});
  ASSERT_TRUE(first.valid);
  EXPECT_EQ(first.modifiers, 0x02);
  ASSERT_EQ(first.pressedCount, 2U);
  EXPECT_EQ(first.pressed[0], 0x04);
  EXPECT_EQ(first.pressed[1], 0x05);

  const std::array<uint8_t, 8> secondReport{0, 0, 0x05, 0x06, 0, 0, 0, 0};
  const auto second = decodeHidKeyboardReport(secondReport.data(), secondReport.size(), first.keys);
  ASSERT_TRUE(second.valid);
  ASSERT_EQ(second.pressedCount, 1U);
  EXPECT_EQ(second.pressed[0], 0x06);
}

TEST(HidReportDecoderTest, AcceptsReportIdPrefixAndRejectsOtherSizes) {
  const std::array<uint8_t, 9> report{7, 0, 0, 0x1D, 0, 0, 0, 0, 0};
  const auto decoded = decodeHidKeyboardReport(report.data(), report.size(), {});
  ASSERT_TRUE(decoded.valid);
  ASSERT_EQ(decoded.pressedCount, 1U);
  EXPECT_EQ(decoded.pressed[0], 0x1D);

  EXPECT_FALSE(decodeHidKeyboardReport(report.data(), 7, {}).valid);
  EXPECT_FALSE(decodeHidKeyboardReport(nullptr, 8, {}).valid);
}

TEST(HidReportDecoderTest, IgnoresRolloverAndReportsReleaseState) {
  const std::array<uint8_t, 8> rollover{0, 0, 1, 1, 1, 1, 1, 1};
  const auto decoded = decodeHidKeyboardReport(rollover.data(), rollover.size(), {});
  ASSERT_TRUE(decoded.valid);
  EXPECT_EQ(decoded.pressedCount, 0U);
  EXPECT_TRUE(hidReportContainsUsage(decoded.keys, 1));

  const std::array<uint8_t, 8> released{};
  const auto release = decodeHidKeyboardReport(released.data(), released.size(), decoded.keys);
  ASSERT_TRUE(release.valid);
  EXPECT_EQ(release.pressedCount, 0U);
  EXPECT_FALSE(hidReportContainsUsage(release.keys, 1));
}
