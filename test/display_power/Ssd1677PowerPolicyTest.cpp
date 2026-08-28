#include <gtest/gtest.h>

#include "freeink-sdk/libs/display/FreeInkDisplay/src/driver/Ssd1677PowerPolicy.h"

namespace {

using freeink::detail::ssd1677UpdateSequence;

TEST(Ssd1677PowerPolicy, KeepsConfiguredSequenceWhenPowerDownIsNotRequested) {
  EXPECT_EQ(ssd1677UpdateSequence(0xFC, false), 0xFC);
}

TEST(Ssd1677PowerPolicy, AddsPowerDownBitsToX4FastSequence) {
  EXPECT_EQ(ssd1677UpdateSequence(0xFC, true), 0xFF);
}

TEST(Ssd1677PowerPolicy, PreservesSequenceThatAlreadyPowersDown) {
  EXPECT_EQ(ssd1677UpdateSequence(0xF7, true), 0xF7);
  EXPECT_EQ(ssd1677UpdateSequence(0xFF, true), 0xFF);
}

}  // namespace
