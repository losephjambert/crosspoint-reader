#include "HalPowerManager.h"

#include <BoardConfig.h>
#include <Logging.h>
#include <PowerManager.h>
#include <WiFi.h>
#include <esp_sleep.h>
#include <soc/soc_caps.h>

#include <cassert>

#include "HalGPIO.h"

HalPowerManager powerManager;  // Singleton instance

namespace {
BatteryMonitor& batteryMonitor() {
  // Construct only after gpio.begin() has selected the runtime X3/X4 profile.
  static BatteryMonitor battery;
  return battery;
}
}  // namespace

void HalPowerManager::begin() {
  if (BoardConfig::ACTIVE.batteryAdc >= 0) {
    pinMode(BoardConfig::ACTIVE.batteryAdc, INPUT);
  }
  normalFreq = getCpuFrequencyMhz();
  modeMutex = xSemaphoreCreateMutex();
  assert(modeMutex != nullptr);
  lastHighLoadAt = millis();
  if (BoardConfig::ACTIVE.batteryGauge.gaugeAddr == 0) {
    _batteryFilter.observePowerSource(gpio.isUsbConnected());
    sampleBatteryPercentage();
  }
}

void HalPowerManager::setPowerSaving(bool enabled) {
  if (normalFreq <= 0) {
    return;  // invalid state
  }

  auto wifiMode = WiFi.getMode();
  if (wifiMode != WIFI_MODE_NULL) {
    // Wifi is active, force disabling power saving
    enabled = false;
  }

  // Note: We don't use mutex here to avoid too much overhead,
  // it's not very important if we read a slightly stale value for currentLockMode
  const LockMode mode = currentLockMode;
  const unsigned long now = millis();

  if (BoardConfig::ACTIVE.batteryGauge.gaugeAddr == 0) {
    const bool externalPower = gpio.isUsbConnected();
    _batteryFilter.observePowerSource(externalPower);
    if (mode == None && enabled &&
        BatteryPercentageFilter::sampleIsSettled(now, lastHighLoadAt, BATTERY_SETTLE_MS) &&
        BatteryPercentageFilter::sampleIsDue(now, _batteryLastPollMs, _batteryHasPollTimestamp,
                                             _batteryFilter.needsBatteryReseed(), externalPower,
                                             BATTERY_SAMPLE_INTERVAL_MS)) {
      sampleBatteryPercentage();
    }
  }

  if (mode == None && enabled && !isLowPower) {
    LOG_DBG("PWR", "Going to low-power mode");
    if (!setCpuFrequencyMhz(LOW_POWER_FREQ)) {
      LOG_DBG("PWR", "Failed to set CPU frequency = %d MHz", LOW_POWER_FREQ);
      return;
    }
    isLowPower = true;

  } else if ((!enabled || mode != None) && isLowPower) {
    LOG_DBG("PWR", "Restoring normal CPU frequency");
    if (!setCpuFrequencyMhz(normalFreq)) {
      LOG_DBG("PWR", "Failed to set CPU frequency = %d MHz", normalFreq);
      return;
    }
    isLowPower = false;
  }

  // Otherwise, no change needed
}

void HalPowerManager::startDeepSleep(HalGPIO& gpio) const {
#ifdef ENABLE_SERIAL_LOG
  // Tear down HWCDC so the host sees a clean disconnect and the peripheral
  // doesn't hold power domains that interfere with USB-powered GPIO wake.
  // logSerial is the raw HWCDC reference; Serial is the MySerialImpl proxy
  // (which doesn't expose end()).
  logSerial.end();
#endif

#if !SOC_PM_SUPPORT_EXT1_WAKEUP
  if (gpio.isXteinkDevice() && !gpio.deviceIsX3()) {
    // X4 GPIO13 is connected to the battery latch MOSFET. Keeping it low powers
    // the MCU off on battery, while the SDK wake source still handles USB power.
    constexpr gpio_num_t GPIO_SPIWP = GPIO_NUM_13;
    gpio_set_direction(GPIO_SPIWP, GPIO_MODE_OUTPUT);
    gpio_set_level(GPIO_SPIWP, 0);
    gpio_hold_en(GPIO_SPIWP);
  }
#endif

  // Cut the gated peripheral rails (touch/SD/EPD on boards like the Sticky) and
  // hold the enables off through deep sleep — otherwise the GT911 and SD card
  // stay powered all through "off" and drain the battery. No-op on boards with
  // no switched rails (X4/X3). Trade-off: no touch-to-wake; wake is the power
  // button. Must run after display.deepSleep() so the panel controller gets its
  // deep-sleep command while its rail is still up (enterDeepSleep() in main.cpp
  // guarantees that ordering).
  freeink::PowerManager::powerDownRailsForSleep();

  // Waits for the power button to be physically released (so holding it doesn't
  // immediately wake the device again), then arms the wake source and sleeps.
  freeink::PowerManager::deepSleepUntilPowerButton();
}

uint16_t HalPowerManager::getBatteryPercentage() const {
  if (BoardConfig::ACTIVE.batteryGauge.gaugeAddr != 0) {
    const unsigned long now = millis();
    if (_batteryLastPollMs != 0 && (now - _batteryLastPollMs) < BATTERY_POLL_MS) {
      return _batteryCachedPercent;
    }

    _batteryLastPollMs = now;
    uint16_t percent = 0;
    if (!batteryMonitor().readPercentageChecked(percent)) {
      return _batteryCachedPercent;
    }
    _batteryCachedPercent = percent;
    return _batteryCachedPercent;
  }

  // ADC voltage is load-sensitive. Rendering must only consume the last stable
  // sample; otherwise every page turn advances the filter and looks like drain.
  _batteryFilter.observePowerSource(gpio.isUsbConnected());
  if (!_batteryFilter.hasSample()) sampleBatteryPercentage();
  return _batteryCachedPercent;
}

void HalPowerManager::sampleBatteryPercentage() const {
  if (BoardConfig::ACTIVE.batteryGauge.gaugeAddr != 0) return;
  const BatteryMonitor::Status status = batteryMonitor().readStatus();
  if (!status.percentageKnown) {
    LOG_DBG("PWR", "Battery stable sample unavailable");
    return;
  }
  const uint16_t rawPercent = status.percentage;
  const bool externalPower = gpio.isUsbConnected();
  _batteryCachedPercent = _batteryFilter.updateStableSample(rawPercent, externalPower);
  _batteryLastPollMs = millis();
  _batteryHasPollTimestamp = true;
  LOG_DBG("PWR", "Battery stable sample: mv=%u raw=%u filtered=%u usb=%u",
          status.millivoltsKnown ? status.millivolts : 0, rawPercent, _batteryCachedPercent,
          externalPower ? 1U : 0U);
}

HalPowerManager::Lock::Lock() {
  xSemaphoreTake(powerManager.modeMutex, portMAX_DELAY);
  // Current limitation: only one lock at a time
  if (powerManager.currentLockMode != None) {
    LOG_ERR("PWR", "Lock already held, ignore");
    valid = false;
  } else {
    powerManager.currentLockMode = NormalSpeed;
    valid = true;
  }
  xSemaphoreGive(powerManager.modeMutex);
  if (valid) {
    // Immediately restore normal CPU frequency if currently in low-power mode
    powerManager.setPowerSaving(false);
  }
}

HalPowerManager::Lock::~Lock() {
  xSemaphoreTake(powerManager.modeMutex, portMAX_DELAY);
  if (valid) {
    powerManager.currentLockMode = None;
    powerManager.lastHighLoadAt = millis();
  }
  xSemaphoreGive(powerManager.modeMutex);
}
