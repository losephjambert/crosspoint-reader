#pragma once

#include <algorithm>
#include <cstdint>

class BatteryPercentageFilter final {
 public:
  void observePowerSource(const bool externalPower) {
    if (!powerSourceKnown) {
      wasExternalPower = externalPower;
      powerSourceKnown = true;
      return;
    }

    if (wasExternalPower && !externalPower && initialized) {
      // ADC voltage while charging is not a battery-only state-of-charge
      // measurement. Re-establish the baseline once the unplugged cell settles.
      reseedOnNextBatterySample = true;
    }
    wasExternalPower = externalPower;
  }

  uint16_t updateStableSample(const uint16_t sample, const bool externalPower) {
    observePowerSource(externalPower);
    const uint16_t clampedSample = std::min<uint16_t>(sample, 100);
    const uint16_t scaledSample = clampedSample * SCALE;

    if (!initialized) {
      cachedTenths = scaledSample;
      initialized = true;
    } else if (externalPower) {
      // A charger raises terminal voltage toward 4.2 V even when the cell is not
      // full. Preserve the last estimate and let the charging icon communicate
      // that external power is present instead of walking the percentage to 100.
      return percentage();
    } else if (reseedOnNextBatterySample) {
      cachedTenths = scaledSample;
      reseedOnNextBatterySample = false;
    } else if (scaledSample < cachedTenths) {
      // A settled battery-only sample is our best available measurement on an
      // ADC-only device. Keep the lowest measurement in this discharge session
      // rather than smoothing it toward a stale, charger-inflated value.
      cachedTenths = scaledSample;
    }

    return percentage();
  }

  uint16_t percentage() const { return initialized ? cachedTenths / SCALE : 0; }
  bool hasSample() const { return initialized; }
  bool needsBatteryReseed() const { return reseedOnNextBatterySample; }

  static constexpr bool sampleIsSettled(const uint32_t now, const uint32_t lastHighLoadAt,
                                        const uint32_t settleMs) {
    return now - lastHighLoadAt >= settleMs;
  }

  static constexpr bool sampleIsDue(const uint32_t now, const uint32_t lastSampleAt,
                                    const bool hasSampleTimestamp, const bool forceBatteryReseed,
                                    const bool externalPower, const uint32_t minimumIntervalMs) {
    if (externalPower) return false;
    return forceBatteryReseed || !hasSampleTimestamp || now - lastSampleAt >= minimumIntervalMs;
  }

 private:
  static constexpr uint16_t SCALE = 10;
  uint16_t cachedTenths = 0;
  bool initialized = false;
  bool powerSourceKnown = false;
  bool wasExternalPower = false;
  bool reseedOnNextBatterySample = false;
};
