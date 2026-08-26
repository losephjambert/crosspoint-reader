#include <gtest/gtest.h>

#include "WriterBuffer.h"

TEST(WriterBufferTest, RequiresNonZeroAllocation) {
  WriterBuffer buffer;
  EXPECT_FALSE(buffer.begin(0));
  EXPECT_FALSE(buffer.ready());
}

TEST(WriterBufferTest, InsertsAtCursorAndMaintainsTerminator) {
  WriterBuffer buffer;
  ASSERT_TRUE(buffer.begin(16));
  ASSERT_TRUE(buffer.insert("helo"));
  ASSERT_TRUE(buffer.moveLeft());
  ASSERT_TRUE(buffer.insert("l"));

  EXPECT_STREQ(buffer.data(), "hello");
  EXPECT_EQ(buffer.size(), 5U);
  EXPECT_EQ(buffer.cursorPosition(), 4U);
}

TEST(WriterBufferTest, RejectsOverflowWithoutChangingContent) {
  WriterBuffer buffer;
  ASSERT_TRUE(buffer.begin(4));
  ASSERT_TRUE(buffer.insert("four"));

  EXPECT_FALSE(buffer.insert("!"));
  EXPECT_STREQ(buffer.data(), "four");
  EXPECT_EQ(buffer.cursorPosition(), 4U);
}

TEST(WriterBufferTest, LoadsAtCapacityAndRejectsOversizedInput) {
  WriterBuffer buffer;
  ASSERT_TRUE(buffer.begin(4));
  ASSERT_TRUE(buffer.load("1234", 4));
  EXPECT_TRUE(buffer.full());
  EXPECT_STREQ(buffer.data(), "1234");

  EXPECT_FALSE(buffer.load("12345", 5));
  EXPECT_STREQ(buffer.data(), "1234");
}

TEST(WriterBufferTest, BackspaceAndDeleteRespectUtf8Boundaries) {
  WriterBuffer buffer;
  ASSERT_TRUE(buffer.begin(16));
  ASSERT_TRUE(buffer.insert("A\xC3\xA9Z"));
  ASSERT_TRUE(buffer.moveLeft());
  ASSERT_TRUE(buffer.backspace());
  EXPECT_STREQ(buffer.data(), "AZ");
  EXPECT_EQ(buffer.cursorPosition(), 1U);

  ASSERT_TRUE(buffer.deleteForward());
  EXPECT_STREQ(buffer.data(), "A");
  EXPECT_FALSE(buffer.deleteForward());
}

TEST(WriterBufferTest, MovesByCodepointAndLine) {
  WriterBuffer buffer;
  ASSERT_TRUE(buffer.begin(32));
  ASSERT_TRUE(buffer.insert("one\ntw\xC3\xB3\nthree"));

  EXPECT_TRUE(buffer.moveLineStart());
  EXPECT_EQ(buffer.cursorPosition(), 9U);
  EXPECT_TRUE(buffer.moveLeft());
  EXPECT_EQ(buffer.cursorPosition(), 8U);
  EXPECT_TRUE(buffer.moveLineStart());
  EXPECT_EQ(buffer.cursorPosition(), 4U);
  EXPECT_TRUE(buffer.moveLineEnd());
  EXPECT_EQ(buffer.cursorPosition(), 8U);
  EXPECT_TRUE(buffer.moveRight());
  EXPECT_EQ(buffer.cursorPosition(), 9U);

  buffer.moveDocumentStart();
  EXPECT_EQ(buffer.cursorPosition(), 0U);
  buffer.moveDocumentEnd();
  EXPECT_EQ(buffer.cursorPosition(), buffer.size());
}

TEST(WriterBufferTest, MovesVerticallyByCodepointColumn) {
  WriterBuffer buffer;
  ASSERT_TRUE(buffer.begin(32));
  ASSERT_TRUE(buffer.insert("ab\n\xC3\xA9xtra\nz"));
  EXPECT_TRUE(buffer.moveUp());
  EXPECT_EQ(buffer.cursorPosition(), 5U);
  EXPECT_TRUE(buffer.moveUp());
  EXPECT_EQ(buffer.cursorPosition(), 1U);
  EXPECT_FALSE(buffer.moveUp());

  EXPECT_TRUE(buffer.moveDown());
  EXPECT_EQ(buffer.cursorPosition(), 5U);
  EXPECT_TRUE(buffer.moveDown());
  EXPECT_EQ(buffer.cursorPosition(), 11U);
  EXPECT_FALSE(buffer.moveDown());
}

TEST(WriterBufferTest, EmptyOperationsAreNoOps) {
  WriterBuffer buffer;
  ASSERT_TRUE(buffer.begin(8));
  EXPECT_FALSE(buffer.backspace());
  EXPECT_FALSE(buffer.deleteForward());
  EXPECT_FALSE(buffer.moveLeft());
  EXPECT_FALSE(buffer.moveRight());
  EXPECT_FALSE(buffer.moveLineStart());
  EXPECT_FALSE(buffer.moveLineEnd());
}
