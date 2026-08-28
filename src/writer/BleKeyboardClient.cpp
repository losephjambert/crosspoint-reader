#include "BleKeyboardClient.h"

#include <Arduino.h>
#include <Logging.h>
#include <NimBLEDevice.h>
#include <WiFi.h>
#include <esp_system.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {
constexpr char MODULE[] = "WRBLE";
const NimBLEUUID HID_SERVICE_UUID{static_cast<uint16_t>(0x1812)};
const NimBLEUUID HID_REPORT_UUID{static_cast<uint16_t>(0x2A4D)};
const NimBLEUUID HID_PROTOCOL_MODE_UUID{static_cast<uint16_t>(0x2A4E)};
const NimBLEUUID BOOT_KEYBOARD_INPUT_UUID{static_cast<uint16_t>(0x2A22)};

class WriterScanCallbacks final : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice* device) override { WRITER_KEYBOARD.onScanResult(device); }
  void onScanEnd(const NimBLEScanResults&, int) override { WRITER_KEYBOARD.onScanEnd(); }
};

class WriterClientCallbacks final : public NimBLEClientCallbacks {
  void onConnect(NimBLEClient*) override { WRITER_KEYBOARD.onConnected(); }
  void onConnectFail(NimBLEClient*, int reason) override {
    LOG_ERR(MODULE, "Connection failed: %d", reason);
    WRITER_KEYBOARD.onDisconnected(reason);
  }
  void onDisconnect(NimBLEClient*, int reason) override { WRITER_KEYBOARD.onDisconnected(reason); }
  uint32_t onPassKeyDisplay(NimBLEConnInfo&) override { return WRITER_KEYBOARD.onPasskeyDisplay(); }
  void onConfirmPasskey(NimBLEConnInfo& info, const uint32_t value) override {
    WRITER_KEYBOARD.onConfirmPasskey(value);
    NimBLEDevice::injectConfirmPasskey(info, true);
  }
  void onAuthenticationComplete(NimBLEConnInfo& info) override {
    WRITER_KEYBOARD.onAuthenticationComplete(info.isEncrypted());
  }
};

WriterScanCallbacks scanCallbacks;
WriterClientCallbacks clientCallbacks;

// cppcheck-suppress constParameterCallback -- NimBLE fixes this callback signature.
void notificationCallback(NimBLERemoteCharacteristic* characteristic, uint8_t* data, const size_t length, bool) {
  WRITER_KEYBOARD.onNotification(characteristic, data, length);
}

bool isHidAppearance(const uint16_t appearance) { return appearance == 0x03C0 || appearance == 0x03C1; }

void sanitizeDeviceName(char* name) {
  if (!name) return;
  for (size_t index = 0; name[index] != '\0'; ++index) {
    const auto value = static_cast<unsigned char>(name[index]);
    if (value < 0x20 || value == 0x7F) name[index] = ' ';
  }
}
}  // namespace

BleKeyboardClient& BleKeyboardClient::getInstance() {
  static BleKeyboardClient instance;
  return instance;
}

bool BleKeyboardClient::begin() {
  if (initialized) return true;
  if (initializationAttempted) return false;

  if (!keyQueue) {
    keyQueue = xQueueCreateStatic(KEY_QUEUE_LENGTH, sizeof(HidKeyEvent), keyQueueStorage.data(), &keyQueueControl);
    if (!keyQueue) {
      setError("Keyboard queue allocation failed");
      return false;
    }
  }

  LOG_INF(MODULE, "Starting BLE; free=%u maxAlloc=%u", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  if (WiFi.getMode() != WIFI_OFF) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    delay(100);
  }

  initializationAttempted = true;
  if (!NimBLEDevice::init("Xteink Writer")) {
    setError("Could not initialize Bluetooth");
    return false;
  }
  NimBLEDevice::setSecurityAuth(true, true, false);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEDevice::setPower(ESP_PWR_LVL_P6);

  auto* scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&scanCallbacks, false);
  scan->setInterval(100);
  scan->setWindow(60);
  scan->setActiveScan(true);
  // Results are copied into the fixed eight-device list in onScanResult().
  // Keeping NimBLE's heap-backed result vector would retain every nearby advertiser.
  scan->setMaxResults(0);

  initialized = true;
  setState(State::Idle);
  LOG_INF(MODULE, "BLE ready; free=%u maxAlloc=%u", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  return true;
}

bool BleKeyboardClient::startScan(const uint32_t durationMs) {
  if (!begin()) return false;
  if (isConnected()) return true;

  stopScan();
  {
    portENTER_CRITICAL(&deviceMux);
    discoveredDeviceCount = 0;
    portEXIT_CRITICAL(&deviceMux);
  }
  NimBLEDevice::getScan()->clearResults();
  setState(State::Scanning);
  if (!NimBLEDevice::getScan()->start(durationMs, false, true)) {
    setError("Could not start keyboard scan");
    return false;
  }
  LOG_INF(MODULE, "Scanning for BLE keyboards");
  return true;
}

void BleKeyboardClient::stopScan() {
  if (!initialized) return;
  auto* scan = NimBLEDevice::getScan();
  if (scan->isScanning()) scan->stop();
  if (state() == State::Scanning) setState(State::Idle);
}

bool BleKeyboardClient::connect(const Device& device) { return connectAddress(device.address, device.addressType); }

bool BleKeyboardClient::connect(const WriterKeyboardConfig& config) {
  if (!config.valid()) {
    setError("Saved keyboard configuration is invalid");
    return false;
  }
  return connectAddress(config.address, config.addressType);
}

bool BleKeyboardClient::connectAddress(const char* address, const uint8_t addressType) {
  if (!begin()) return false;
  stopScan();
  xQueueReset(keyQueue);
  portENTER_CRITICAL(&keyMux);
  previousKeys.fill(0);
  heldUsage = 0;
  heldModifiers = 0;
  heldSince = 0;
  lastRepeatAt = 0;
  portEXIT_CRITICAL(&keyMux);
  passkey = 0;
  setState(State::Connecting);

  const NimBLEAddress peer{std::string(address), addressType};
  if (!client) {
    client = NimBLEDevice::createClient(peer);
    if (!client) {
      setError("Could not allocate BLE client");
      return false;
    }
    client->setClientCallbacks(&clientCallbacks, false);
    client->setConnectionParams(12, 24, 0, 200);
    client->setConnectTimeout(8000);
    client->setConnectRetries(1);
  } else {
    client->setPeerAddress(peer);
  }

  LOG_INF(MODULE, "Connecting to %s; free=%u", address, ESP.getFreeHeap());
  if (!client->connect(peer, true, false, false)) {
    setError("Keyboard connection failed");
    return false;
  }
  if (!client->secureConnection(false)) {
    setError("Keyboard pairing failed");
    client->disconnect();
    return false;
  }
  if (!subscribeToKeyboardReports()) {
    setError("No compatible keyboard input report");
    client->disconnect();
    return false;
  }

  setState(State::Connected);
  LOG_INF(MODULE, "Keyboard connected; free=%u maxAlloc=%u", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  return true;
}

bool BleKeyboardClient::subscribeToKeyboardReports() {
  if (!client || !client->isConnected()) return false;
  auto* service = client->getService(HID_SERVICE_UUID);
  if (!service) {
    LOG_ERR(MODULE, "Keyboard does not expose the HID service; error=%d", client->getLastError());
    return false;
  }

  // getCharacteristics() without refresh only returns NimBLE's current cache. A report-protocol
  // keyboard can therefore look empty after getService(), because none of its 0x2A4D report
  // characteristics have been requested individually. Discover the whole HID service so every
  // input report (including multiple report IDs) is available for subscription.
  const auto& characteristics = service->getCharacteristics(true);
  LOG_INF(MODULE, "Discovered %u HID characteristic(s)", static_cast<unsigned>(characteristics.size()));

  NimBLERemoteCharacteristic* protocolMode = nullptr;
  NimBLERemoteCharacteristic* bootInput = nullptr;
  for (auto* characteristic : characteristics) {
    if (!characteristic) continue;
    if (characteristic->getUUID() == HID_PROTOCOL_MODE_UUID) protocolMode = characteristic;
    if (characteristic->getUUID() == BOOT_KEYBOARD_INPUT_UUID) bootInput = characteristic;
  }

  const bool protocolModeWritable =
      protocolMode && (protocolMode->canWrite() || protocolMode->canWriteNoResponse());
  if (protocolModeWritable) {
    const uint8_t reportMode = 1;
    if (!protocolMode->writeValue(&reportMode, sizeof(reportMode), protocolMode->canWrite())) {
      LOG_ERR(MODULE, "Could not select HID report protocol; error=%d", client->getLastError());
    }
  }

  size_t subscriptions = 0;
  for (auto* characteristic : characteristics) {
    if (!characteristic || characteristic->getUUID() != HID_REPORT_UUID || !characteristic->canNotify()) continue;
    if (characteristic->subscribe(true, notificationCallback)) {
      ++subscriptions;
    } else {
      LOG_ERR(MODULE, "Could not subscribe to HID report handle %u; error=%d", characteristic->getHandle(),
              client->getLastError());
    }
  }
  LOG_INF(MODULE, "Subscribed to %u HID report characteristic(s)", static_cast<unsigned>(subscriptions));
  if (subscriptions != 0) return true;

  if (bootInput && bootInput->canNotify()) {
    bool bootModeSelected = !protocolMode;
    if (protocolModeWritable) {
      const uint8_t bootMode = 0;
      bootModeSelected = protocolMode->writeValue(&bootMode, sizeof(bootMode), protocolMode->canWrite());
    }
    if (bootModeSelected && bootInput->subscribe(true, notificationCallback)) {
      LOG_INF(MODULE, "Subscribed using HID boot keyboard protocol");
      return true;
    }
    LOG_ERR(MODULE, "Could not subscribe using HID boot protocol; error=%d", client->getLastError());
  }

  return false;
}

void BleKeyboardClient::loop() {
  if (!isConnected()) return;

  uint8_t usage = 0;
  uint8_t modifiers = 0;
  uint32_t pressedAt = 0;
  uint32_t previousRepeat = 0;
  portENTER_CRITICAL(&keyMux);
  usage = heldUsage;
  modifiers = heldModifiers;
  pressedAt = heldSince;
  previousRepeat = lastRepeatAt;
  portEXIT_CRITICAL(&keyMux);

  if (usage == 0) return;
  const uint32_t now = millis();
  if (now - pressedAt < REPEAT_DELAY_MS || now - previousRepeat < REPEAT_INTERVAL_MS) return;
  if (enqueueKey({modifiers, usage, true})) {
    portENTER_CRITICAL(&keyMux);
    if (heldUsage == usage) lastRepeatAt = now;
    portEXIT_CRITICAL(&keyMux);
  }
}

bool BleKeyboardClient::popKey(HidKeyEvent& event) { return keyQueue && xQueueReceive(keyQueue, &event, 0) == pdTRUE; }

bool BleKeyboardClient::enqueueKey(const HidKeyEvent& event) {
  inputActivity.signal();
  if (keyQueue && xQueueSend(keyQueue, &event, 0) == pdTRUE) return true;
  droppedKeys.fetch_add(1);
  return false;
}

void BleKeyboardClient::onNotification(NimBLERemoteCharacteristic*, const uint8_t* data, const size_t length) {
  std::array<uint8_t, 6> priorKeys;
  portENTER_CRITICAL(&keyMux);
  priorKeys = previousKeys;
  portEXIT_CRITICAL(&keyMux);

  const DecodedHidReport report = decodeHidKeyboardReport(data, length, priorKeys);
  if (!report.valid) return;
  for (size_t index = 0; index < report.pressedCount; ++index) {
    enqueueKey({report.modifiers, report.pressed[index], false});
  }

  portENTER_CRITICAL(&keyMux);
  previousKeys = report.keys;
  if (report.pressedCount != 0) {
    heldUsage = report.pressed[report.pressedCount - 1];
    heldModifiers = report.modifiers;
    heldSince = millis();
    lastRepeatAt = heldSince;
  } else if (heldUsage != 0 && !hidReportContainsUsage(report.keys, heldUsage)) {
    heldUsage = 0;
    heldModifiers = 0;
    heldSince = 0;
    lastRepeatAt = 0;
  }
  portEXIT_CRITICAL(&keyMux);
}

void BleKeyboardClient::onScanResult(const NimBLEAdvertisedDevice* device) {
  if (!device) return;
  const bool advertisesHid = device->isAdvertisingService(HID_SERVICE_UUID);
  const bool hidAppearance = device->haveAppearance() && isHidAppearance(device->getAppearance());
  if (!advertisesHid && !hidAppearance) return;

  Device found;
  const std::string address = device->getAddress().toString();
  const std::string name = device->haveName() ? device->getName() : std::string{};
  snprintf(found.address, sizeof(found.address), "%s", address.c_str());
  snprintf(found.name, sizeof(found.name), "%s", name.empty() ? address.c_str() : name.c_str());
  sanitizeDeviceName(found.name);
  found.addressType = device->getAddressType();
  found.rssi = device->getRSSI();

  portENTER_CRITICAL(&deviceMux);
  for (size_t index = 0; index < discoveredDeviceCount; ++index) {
    if (strcmp(discoveredDevices[index].address, found.address) == 0) {
      discoveredDevices[index] = found;
      portEXIT_CRITICAL(&deviceMux);
      notifyStateChanged();
      return;
    }
  }
  if (discoveredDeviceCount < discoveredDevices.size()) {
    discoveredDevices[discoveredDeviceCount++] = found;
  }
  portEXIT_CRITICAL(&deviceMux);
  notifyStateChanged();
}

void BleKeyboardClient::onScanEnd() {
  if (state() == State::Scanning) setState(State::Idle);
}

void BleKeyboardClient::onConnected() {
  LOG_INF(MODULE, "BLE link established");
  notifyStateChanged();
}

void BleKeyboardClient::onDisconnected(const int reason) {
  LOG_INF(MODULE, "Keyboard disconnected: %d", reason);
  portENTER_CRITICAL(&keyMux);
  previousKeys.fill(0);
  heldUsage = 0;
  heldModifiers = 0;
  heldSince = 0;
  lastRepeatAt = 0;
  portEXIT_CRITICAL(&keyMux);
  if (state() != State::Failed) setState(State::Disconnected);
}

void BleKeyboardClient::onAuthenticationComplete(const bool encrypted) {
  if (!encrypted) {
    setError("Keyboard encryption failed");
    return;
  }
  setState(State::Connecting);
}

uint32_t BleKeyboardClient::onPasskeyDisplay() {
  const uint32_t value = esp_random() % 1000000;
  passkey = value;
  setState(State::Pairing);
  return value;
}

void BleKeyboardClient::onConfirmPasskey(const uint32_t value) {
  passkey = value;
  setState(State::Pairing);
}

size_t BleKeyboardClient::copyDiscoveredDevices(Device* output, const size_t capacity) const {
  if (!output || capacity == 0) return 0;
  portENTER_CRITICAL(&deviceMux);
  const size_t count = std::min(capacity, discoveredDeviceCount);
  memcpy(output, discoveredDevices.data(), count * sizeof(Device));
  portEXIT_CRITICAL(&deviceMux);
  return count;
}

void BleKeyboardClient::setState(const State newState) {
  currentState = newState;
  if (newState != State::Failed) errorMessage[0] = '\0';
  notifyStateChanged();
}

void BleKeyboardClient::setError(const char* message) {
  snprintf(errorMessage, sizeof(errorMessage), "%s", message ? message : "Bluetooth error");
  currentState = State::Failed;
  LOG_ERR(MODULE, "%s", errorMessage);
  notifyStateChanged();
}

void BleKeyboardClient::notifyStateChanged() const {
  const StateChangedCallback callback = stateChangedCallback.load();
  if (callback) callback();
}
