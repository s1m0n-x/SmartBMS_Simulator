#pragma once

#include <Arduino.h>
#include <NimBLEDevice.h>
#include "ant_bms_simulator.h"

class AntBLEServer : public NimBLEServerCallbacks, public NimBLECharacteristicCallbacks {
public:
    AntBLEServer();
    ~AntBLEServer();

    void init();
    void update(uint32_t delta_ms);
    bool isConnected() const { return deviceConnected; }

    // NimBLEServerCallbacks
    void onConnect(NimBLEServer* pServer, ble_gap_conn_desc* desc) override;
    void onDisconnect(NimBLEServer* pServer) override;

    // NimBLECharacteristicCallbacks
    void onWrite(NimBLECharacteristic* pCharacteristic) override;

private:
    NimBLEServer* pServer;
    NimBLEService* pAntService;
    NimBLECharacteristic* pMainCharacteristic;

    bool deviceConnected;
    bool oldDeviceConnected;
    bool canNotify;
    bool advRestartPending = false;
    uint32_t advRestartMs = 0;
    
    // Stream Reassembly & TX Response Buffers (off NimBLE callback stack)
    uint8_t rx_buffer[192];
    uint8_t tx_buffer[300];
    uint16_t rx_len;
    
    void processRxBuffer();
};

extern AntBLEServer* g_antBleServer;
#define antBleServer (*g_antBleServer)
