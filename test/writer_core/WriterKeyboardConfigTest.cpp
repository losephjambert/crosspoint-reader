#include <gtest/gtest.h>

#include <cstring>

#include "WriterKeyboardConfig.h"

TEST(WriterKeyboardConfigTest, RoundTripsValidConfig) {
  WriterKeyboardConfig original;
  ASSERT_TRUE(original.set("aa:bb:cc:dd:ee:ff", 1, "Pocket Keyboard"));

  char serialized[128];
  const size_t length = original.serialize(serialized, sizeof(serialized));
  ASSERT_GT(length, 0U);

  WriterKeyboardConfig parsed;
  ASSERT_TRUE(WriterKeyboardConfig::parse(serialized, length, parsed));
  EXPECT_STREQ(parsed.address, "aa:bb:cc:dd:ee:ff");
  EXPECT_STREQ(parsed.name, "Pocket Keyboard");
  EXPECT_EQ(parsed.addressType, 1);
}

TEST(WriterKeyboardConfigTest, RejectsInvalidAddressAndType) {
  WriterKeyboardConfig config;
  EXPECT_FALSE(config.set("not-an-address", 0, "Keyboard"));
  EXPECT_FALSE(config.set("aa:bb:cc:dd:ee:ff", 4, "Keyboard"));

  constexpr char malformed[] = "XTEINK_WRITER_KEYBOARD_V1\naa:bb:cc:dd:ee:ff\n9\nKeyboard\n";
  EXPECT_FALSE(WriterKeyboardConfig::parse(malformed, strlen(malformed), config));
}

TEST(WriterKeyboardConfigTest, RejectsUnknownOrTruncatedFormats) {
  WriterKeyboardConfig config;
  constexpr char unknown[] = "XTEINK_WRITER_KEYBOARD_V2\naa:bb:cc:dd:ee:ff\n0\nKeyboard\n";
  constexpr char truncated[] = "XTEINK_WRITER_KEYBOARD_V1\naa:bb:cc:dd:ee:ff\n";
  EXPECT_FALSE(WriterKeyboardConfig::parse(unknown, strlen(unknown), config));
  EXPECT_FALSE(WriterKeyboardConfig::parse(truncated, strlen(truncated), config));
  EXPECT_FALSE(WriterKeyboardConfig::parse(nullptr, 0, config));
}

TEST(WriterKeyboardConfigTest, SanitizesNamesForLineFormat) {
  WriterKeyboardConfig config;
  ASSERT_TRUE(config.set("01:23:45:67:89:ab", 0, "Line one\nLine two"));
  EXPECT_STREQ(config.name, "Line one Line two");
}
