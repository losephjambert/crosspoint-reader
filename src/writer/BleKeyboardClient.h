#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "HidKeymap.h"
#include "HidReportDecoder.h"
#include "WriterInputActivity.h"
#include "WriterKeyboardConfig.h"

class NimBLEAdvertisedDevice;
class NimBLEClient;
class NimBLERemoteCharacteristic;

class BleKeyboardClient final {
 public:
  using StateChangedCallback = void (*)();

  static constexpr size_t MAX_DISCOVERED_DEVICES = 8;

  enum class State : uint8_t { Disabled, Idle, Scanning, Connecting, Pairing, Connected, Disconnected, Failed };

  struct Device {
    char address[WriterKeyboardConfig::ADDRESS_CAPACITY] = {};
    char name[WriterKeyboardConfig::NAME_CAPACITY] = {};
    uint8_t addressType = 0;
    int8_t rssi = -127;
  };

  static BleKeyboardClient& getInstance();

  bool begin();
  bool startScan(uint32_t durationMs = 10000);
  void stopScan();
  bool connect(const Device& device);
  bool connect(const WriterKeyboardConfig& config);
  void loop();

  bool popKey(HidKeyEvent& event);
  bool consumeInputActivity() { return inputActivity.consume(); }
  size_t copyDiscoveredDevices(Device* output, size_t capacity) const;
  uint32_t droppedKeyCount() const { return droppedKeys.load(); }
  State state() const { return currentState.load(); }
  uint32_t pairingPasskey() const { return passkey.load(); }
  bool isConnected() const { return currentState.load() == State::Connected; }
  bool wasStarted() const { return initializationAttempted; }
  const char* lastError() const { return errorMessage; }

  void setStateChangedCallback(StateChangedCallback callback) { stateChangedCallback.store(callback); }

  // NimBLE callbacks. Public only so the static adapter objects in the .cpp can forward without heap callbacks.
  void onScanResult(const NimBLEAdvertisedDevice* advertisedDevice);
  void onScanEnd();
  void onConnected();
  void onDisconnected(int reason);
  void onAuthenticationComplete(bool encrypted);
  uint32_t onPasskeyDisplay();
  void onConfirmPasskey(uint32_t value);
  void onNotification(NimBLERemoteCharacteristic* characteristic, const uint8_t* data, size_t length);

 private:
  static constexpr size_t KEY_QUEUE_LENGTH = 64;
  static constexpr uint32_t REPEAT_DELAY_MS = 500;
  static constexpr uint32_t REPEAT_INTERVAL_MS = 45;

  BleKeyboardClient() = default;
  BleKeyboardClient(const BleKeyboardClient&) = delete;
  BleKeyboardClient& operator=(const BleKeyboardClient&) = delete;

  bool connectAddress(const char* address, uint8_t addressType);
  bool subscribeToKeyboardReports();
  bool enqueueKey(const HidKeyEvent& event);
  void setState(State state);
  void setError(const char* message);
  void notifyStateChanged() const;

  bool initialized = false;
  bool initializationAttempted = false;
  std::atomic<State> currentState{State::Disabled};
  std::atomic<uint32_t> passkey{0};
  std::atomic<uint32_t> droppedKeys{0};
  char errorMessage[80] = {};

  std::array<Device, MAX_DISCOVERED_DEVICES> discoveredDevices{};
  size_t discoveredDeviceCount = 0;
  mutable portMUX_TYPE deviceMux = portMUX_INITIALIZER_UNLOCKED;

  QueueHandle_t keyQueue = nullptr;
  StaticQueue_t keyQueueControl{};
  std::array<uint8_t, KEY_QUEUE_LENGTH * sizeof(HidKeyEvent)> keyQueueStorage{};
  WriterInputActivity inputActivity;

  std::array<uint8_t, 6> previousKeys{};
  uint8_t heldUsage = 0;
  uint8_t heldModifiers = 0;
  uint32_t heldSince = 0;
  uint32_t lastRepeatAt = 0;
  mutable portMUX_TYPE keyMux = portMUX_INITIALIZER_UNLOCKED;

  NimBLEClient* client = nullptr;
  std::atomic<StateChangedCallback> stateChangedCallback{nullptr};
};

#define WRITER_KEYBOARD BleKeyboardClient::getInstance()
