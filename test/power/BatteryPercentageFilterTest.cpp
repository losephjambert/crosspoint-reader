#include <gtest/gtest.h>

#include "BatteryPercentageFilter.h"

TEST(BatteryPercentageFilterTest, SeedsFromFirstSampleAndClampsInvalidHighValues) {
  BatteryPercentageFilter filter;

  EXPECT_FALSE(filter.hasSample());
  EXPECT_EQ(filter.percentage(), 0);
  EXPECT_EQ(filter.updateStableSample(120, false), 100);
  EXPECT_TRUE(filter.hasSample());
}

TEST(BatteryPercentageFilterTest, ReadingCachedPercentageDoesNotAdvanceFilter) {
  BatteryPercentageFilter filter;
  ASSERT_EQ(filter.updateStableSample(80, false), 80);

  EXPECT_EQ(filter.percentage(), 80);
  EXPECT_EQ(filter.percentage(), 80);
  EXPECT_EQ(filter.percentage(), 80);
}

TEST(BatteryPercentageFilterTest, KeepsLowestStableSampleWhileRunningOnBattery) {
  BatteryPercentageFilter filter;
  ASSERT_EQ(filter.updateStableSample(80, false), 80);

  EXPECT_EQ(filter.updateStableSample(60, false), 60);
  EXPECT_EQ(filter.updateStableSample(90, false), 60);
  EXPECT_EQ(filter.updateStableSample(50, false), 50);
}

TEST(BatteryPercentageFilterTest, NewDischargeSessionCanRiseAfterCharging) {
  BatteryPercentageFilter filter;
  ASSERT_EQ(filter.updateStableSample(20, false), 20);

  EXPECT_EQ(filter.updateStableSample(100, true), 20);
  EXPECT_EQ(filter.updateStableSample(95, false), 95);
  EXPECT_EQ(filter.updateStableSample(97, false), 95);
}

TEST(BatteryPercentageFilterTest, FreezesEstimateWhileExternalPowerRemainsConnected) {
  BatteryPercentageFilter filter;
  ASSERT_EQ(filter.updateStableSample(50, false), 50);

  EXPECT_EQ(filter.updateStableSample(95, true), 50);
  EXPECT_EQ(filter.updateStableSample(100, true), 50);
  EXPECT_EQ(filter.updateStableSample(40, true), 50);
}

TEST(BatteryPercentageFilterTest, ReseedsInsteadOfCountingDownAfterUsbIsRemoved) {
  BatteryPercentageFilter filter;
  ASSERT_EQ(filter.updateStableSample(100, true), 100);

  EXPECT_EQ(filter.updateStableSample(50, false), 50);
  EXPECT_EQ(filter.percentage(), 50);
  EXPECT_EQ(filter.updateStableSample(50, false), 50);
}

TEST(BatteryPercentageFilterTest, PowerTransitionCanBeObservedWithoutTakingAChargerSample) {
  BatteryPercentageFilter filter;
  ASSERT_EQ(filter.updateStableSample(50, false), 50);

  filter.observePowerSource(true);
  EXPECT_EQ(filter.percentage(), 50);
  filter.observePowerSource(false);
  EXPECT_TRUE(filter.needsBatteryReseed());
  EXPECT_EQ(filter.updateStableSample(80, false), 80);
  EXPECT_FALSE(filter.needsBatteryReseed());
}

TEST(BatteryPercentageFilterTest, RequiresTheFullPostLoadSettleInterval) {
  EXPECT_FALSE(BatteryPercentageFilter::sampleIsSettled(2999, 1000, 2000));
  EXPECT_TRUE(BatteryPercentageFilter::sampleIsSettled(3000, 1000, 2000));
}

TEST(BatteryPercentageFilterTest, SettleIntervalHandlesMillisWraparound) {
  constexpr uint32_t LAST_HIGH_LOAD = UINT32_MAX - 49;

  EXPECT_FALSE(BatteryPercentageFilter::sampleIsSettled(99, LAST_HIGH_LOAD, 150));
  EXPECT_TRUE(BatteryPercentageFilter::sampleIsSettled(100, LAST_HIGH_LOAD, 150));
}

TEST(BatteryPercentageFilterTest, DoesNotSampleOnExternalPowerEvenWhenIntervalElapsed) {
  EXPECT_FALSE(BatteryPercentageFilter::sampleIsDue(600000, 0, true, false, true, 300000));
  EXPECT_FALSE(BatteryPercentageFilter::sampleIsDue(600000, 0, true, true, true, 300000));
}

TEST(BatteryPercentageFilterTest, BatterySamplingRequiresIntervalUnlessReseedIsPending) {
  EXPECT_FALSE(BatteryPercentageFilter::sampleIsDue(299999, 0, true, false, false, 300000));
  EXPECT_TRUE(BatteryPercentageFilter::sampleIsDue(300000, 0, true, false, false, 300000));
  EXPECT_TRUE(BatteryPercentageFilter::sampleIsDue(1, 0, false, false, false, 300000));
  EXPECT_TRUE(BatteryPercentageFilter::sampleIsDue(1, 0, true, true, false, 300000));
}

TEST(BatteryPercentageFilterTest, SamplingIntervalHandlesMillisWraparound) {
  constexpr uint32_t LAST_SAMPLE = UINT32_MAX - 99;

  EXPECT_FALSE(BatteryPercentageFilter::sampleIsDue(199, LAST_SAMPLE, true, false, false, 300));
  EXPECT_TRUE(BatteryPercentageFilter::sampleIsDue(200, LAST_SAMPLE, true, false, false, 300));
}
