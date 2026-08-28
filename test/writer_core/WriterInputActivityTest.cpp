#include <gtest/gtest.h>

#include "WriterInputActivity.h"

TEST(WriterInputActivityTest, StartsWithoutPendingActivity) {
  WriterInputActivity activity;

  EXPECT_FALSE(activity.consume());
}

TEST(WriterInputActivityTest, ConsumesEachSignalOnlyOnce) {
  WriterInputActivity activity;

  activity.signal();
  EXPECT_TRUE(activity.consume());
  EXPECT_FALSE(activity.consume());
}

TEST(WriterInputActivityTest, CoalescesSignalsUntilTheyAreConsumed) {
  WriterInputActivity activity;

  activity.signal();
  activity.signal();
  EXPECT_TRUE(activity.consume());
  EXPECT_FALSE(activity.consume());

  activity.signal();
  EXPECT_TRUE(activity.consume());
}
