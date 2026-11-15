#pragma once
#include "Arduino.h"
#include <deque>
typedef void *QueueHandle_t;
inline std::deque<char> &bq() { static std::deque<char> q; return q; }
inline QueueHandle_t xQueueCreate(int, int) { return &bq(); }
inline int xQueueSend(QueueHandle_t, const char *c, int) { bq().push_back(*c); return 1; }
inline int xQueueReceive(QueueHandle_t, char *c, int) { if (bq().empty()) return 0; *c = bq().front(); bq().pop_front(); return 1; }
inline int uxQueueMessagesWaiting(QueueHandle_t) { return bq().size(); }
struct BLEUUID { BLEUUID(uint16_t) {} };
struct BLEDescriptor {}; struct BLE2902 : BLEDescriptor {};
struct BLECharacteristic;
struct BLECharacteristicCallbacks { virtual void onWrite(BLECharacteristic *) {} virtual ~BLECharacteristicCallbacks() {} };
struct BLECharacteristic {
  enum { PROPERTY_READ = 1, PROPERTY_WRITE = 2, PROPERTY_NOTIFY = 4, PROPERTY_WRITE_NR = 8 };
  std::string sent;
  String getValue() { return String(); }
  void setValue(uint8_t *d, size_t n) { sent.append((char *)d, n); }
  void notify() {}
  void addDescriptor(BLEDescriptor *) {}
  void setCallbacks(BLECharacteristicCallbacks *) {}
};
struct BLEServer;
struct BLEServerCallbacks { virtual void onConnect(BLEServer *) {} virtual void onDisconnect(BLEServer *) {} virtual ~BLEServerCallbacks() {} };
struct BLEService { BLECharacteristic *createCharacteristic(BLEUUID, int) { return new BLECharacteristic(); } void start() {} };
struct BLEServer { void setCallbacks(BLEServerCallbacks *) {} BLEService *createService(BLEUUID) { return new BLEService(); } void startAdvertising() {} };
struct BLEAdvertising { void addServiceUUID(BLEUUID) {} void setScanResponse(bool) {} };
struct BLEDevice {
  static void init(const char *) {}
  static BLEServer *createServer() { return new BLEServer(); }
  static BLEAdvertising *getAdvertising() { static BLEAdvertising a; return &a; }
  static void startAdvertising() {}
};
