#pragma once

#include <NimBLEDevice.h>
#include <Arduino.h>

class DalyBLEServer : public NimBLEServerCallbacks, public NimBLECharacteristicCallbacks {
public:
    DalyBLEServer();
    ~DalyBLEServer();

    void init();
    void update(uint32_t delta_ms);
    bool isConnected() const { return deviceConnected; }
    void sendResponse(const uint8_t* data, size_t length);

    // Callbacks
    void onConnect(NimBLEServer* pServer) override;
    void onDisconnect(NimBLEServer* pServer) override;
    void onWrite(NimBLECharacteristic* pCharacteristic) override;
    void onSubscribe(NimBLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc, uint16_t subValue) override;

private:
    NimBLEServer* pServer;
    NimBLEService* pDalyService;
    NimBLECharacteristic* pNotifyCharacteristic;
    NimBLECharacteristic* pWriteCharacteristic;
    
    bool deviceConnected;
    bool oldDeviceConnected;
    bool canNotify;
    bool advRestartPending = false;
    uint32_t advRestartMs = 0;
    uint8_t tx_resp_buf[300];
};

extern DalyBLEServer* g_dalyBleServer;
#define dalyBleServer (*g_dalyBleServer)
