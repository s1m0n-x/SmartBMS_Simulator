#ifndef JK_BLE_BMS_SERVER_H
#define JK_BLE_BMS_SERVER_H

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <mutex>

#define JK_SERVICE_UUID16        0xFFE0
#define JK_CHARACTERISTIC_UUID16 0xFFE1

class BLEBMSServer : public NimBLEServerCallbacks, public NimBLECharacteristicCallbacks {
public:
    BLEBMSServer();
    void init(const char* device_name = "jK-vBMS");
    void update();
    void sendFrameNotifications(const uint8_t* frame_data, size_t len);
    bool isConnected() const { return device_connected; }

    // NimBLEServerCallbacks
    void onConnect(NimBLEServer* pServer) override;
    void onDisconnect(NimBLEServer* pServer) override;

    // NimBLECharacteristicCallbacks
    void onWrite(NimBLECharacteristic* pCharacteristic) override;
    void onSubscribe(NimBLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc, uint16_t subValue) override;

private:
    NimBLEServer* pServer;
    NimBLEService* pService;
    NimBLECharacteristic* pCharacteristic;
    bool device_connected;
    bool old_device_connected;
    bool adv_restart_pending = false;
    uint32_t adv_restart_ms = 0;
    uint32_t last_telemetry_stream_ms;
    uint8_t tx_buffer[512];

    static constexpr size_t TX_RING_CAP = 640;
    uint8_t tx_ring[TX_RING_CAP];
    uint16_t tx_head = 0;
    uint16_t tx_tail = 0;
    uint16_t tx_count = 0;
    std::mutex tx_mutex;
    uint32_t last_tx_time_ms;
    bool pending_auth_ack;
    uint32_t auth_ack_timer_ms;
};

extern BLEBMSServer* g_bleBmsServer;
#define bleBmsServer (*g_bleBmsServer)

#endif // JK_BLE_BMS_SERVER_H
