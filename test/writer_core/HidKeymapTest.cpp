#include <gtest/gtest.h>

#include "HidKeymap.h"

TEST(HidKeymapTest, MapsLettersWithShiftAndCapsLock) {
  EXPECT_EQ(translateHidKey({0, 0x04}, false).character, 'a');
  EXPECT_EQ(translateHidKey({0x02, 0x04}, false).character, 'A');
  EXPECT_EQ(translateHidKey({0, 0x04}, true).character, 'A');
  EXPECT_EQ(translateHidKey({0x20, 0x04}, true).character, 'a');
}

TEST(HidKeymapTest, MapsNumbersAndPunctuation) {
  EXPECT_EQ(translateHidKey({0, 0x1E}, false).character, '1');
  EXPECT_EQ(translateHidKey({0x02, 0x1E}, false).character, '!');
  EXPECT_EQ(translateHidKey({0, 0x38}, false).character, '/');
  EXPECT_EQ(translateHidKey({0x20, 0x38}, false).character, '?');
}

TEST(HidKeymapTest, MapsEditingKeys) {
  EXPECT_EQ(translateHidKey({0, 0x28}, false).type, WriterInputType::Enter);
  EXPECT_EQ(translateHidKey({0, 0x2A}, false).type, WriterInputType::Backspace);
  EXPECT_EQ(translateHidKey({0, 0x4C}, false).type, WriterInputType::DeleteForward);
  EXPECT_EQ(translateHidKey({0, 0x50}, false).type, WriterInputType::MoveLeft);
  EXPECT_EQ(translateHidKey({0, 0x4F}, false).type, WriterInputType::MoveRight);
  EXPECT_EQ(translateHidKey({0, 0x52}, false).type, WriterInputType::MoveUp);
  EXPECT_EQ(translateHidKey({0, 0x51}, false).type, WriterInputType::MoveDown);
  EXPECT_EQ(translateHidKey({0, 0x4A}, false).type, WriterInputType::LineStart);
  EXPECT_EQ(translateHidKey({0, 0x4D}, false).type, WriterInputType::LineEnd);
  EXPECT_EQ(translateHidKey({0, 0x39}, false).type, WriterInputType::ToggleCapsLock);
}

TEST(HidKeymapTest, MapsControlCommands) {
  EXPECT_EQ(translateHidKey({0x01, 0x16}, false).type, WriterInputType::Save);
  EXPECT_EQ(translateHidKey({0x10, 0x14}, false).type, WriterInputType::Close);
  EXPECT_EQ(translateHidKey({0x01, 0x11}, false).type, WriterInputType::NewDraft);
  EXPECT_EQ(translateHidKey({0x01, 0x4A}, false).type, WriterInputType::DocumentStart);
  EXPECT_EQ(translateHidKey({0x01, 0x4D}, false).type, WriterInputType::DocumentEnd);
}

TEST(HidKeymapTest, IgnoresUnknownAndAltModifiedKeys) {
  EXPECT_EQ(translateHidKey({0, 0}, false).type, WriterInputType::None);
  EXPECT_EQ(translateHidKey({0x04, 0x04}, false).type, WriterInputType::None);
  EXPECT_EQ(translateHidKey({0x01, 0x04}, false).type, WriterInputType::None);
}
