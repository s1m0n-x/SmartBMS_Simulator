#ifndef MITM_SNIFFER_H
#define MITM_SNIFFER_H

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <deque>
#include <string>
#include <vector>
#include <map>
#include <mutex>

extern uint8_t mitm_log_level;

struct ProxyTxPacket {
    NimBLECharacteristic* pChar;
    std::vector<uint8_t> data;
};

enum class MitmState {
    MENU,
    SCANNING,
    SELECT_DEVICE,
    CONNECTING,
    PROXYING
};

enum class TargetBmsType {
    NONE,
    JBD,
    ANT,
    JK,
    DALY
};

struct ScannedDevice {
    NimBLEAddress address;
    std::string name;
    int rssi;
    std::string mfgData;
    std::vector<std::pair<NimBLEUUID, std::string>> serviceData;
};

class MitmSniffer : public NimBLEClientCallbacks, public NimBLEAdvertisedDeviceCallbacks, public NimBLEServerCallbacks, public NimBLECharacteristicCallbacks {
public:
    static constexpr size_t MITM_MAX_SCANNED_DEVICES = 25;
    static constexpr size_t MITM_MAX_TX_QUEUE = 64;

    MitmSniffer();
    void init();
    void update(uint32_t delta_ms);

    // Callbacks
    void onResult(NimBLEAdvertisedDevice* advertisedDevice) override;
    
    // Client Callbacks (connection to real BMS)
    void onConnect(NimBLEClient* pClient) override;
    void onDisconnect(NimBLEClient* pClient) override;
    
    // Server Callbacks (connection from App)
    void onConnect(NimBLEServer* pServer, ble_gap_conn_desc* desc) override;
    void onDisconnect(NimBLEServer* pServer) override;
    
    // Server Characteristic Callbacks (App writes/reads to us)
    void onRead(NimBLECharacteristic* pCharacteristic) override;
    void onWrite(NimBLECharacteristic* pCharacteristic) override;
    void onSubscribe(NimBLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc, uint16_t subValue) override;

    // Client notification handler (Real BMS notifies us)
    static void notifyCallback(NimBLERemoteCharacteristic* pBLERemoteCharacteristic, uint8_t* pData, size_t length, bool isNotify);

private:
    MitmState currentState;
    TargetBmsType targetType;
    
    NimBLEScan* pBLEScan;
    NimBLEClient* pClient;
    NimBLEServer* pServer;
    
    // Target properties
    NimBLEUUID targetServiceUUID;
    NimBLEUUID targetWriteUUID;
    NimBLEUUID targetNotifyUUID;
    
    // Dynamic mapping maps
    std::map<NimBLECharacteristic*, NimBLERemoteCharacteristic*> charMap;
    std::map<NimBLERemoteCharacteristic*, NimBLECharacteristic*> remoteToLocalMap;
    
    std::vector<ScannedDevice> scannedDevices;
    
    char serial_rx_buf[128];
    uint8_t serial_rx_idx = 0;

    void printMenu();
    void processSerialInput();
    void handleInput(const char* raw_line);
    void startScanning();
    void connectToTarget(NimBLEAddress address);
    void setupProxyServer();
    void setTargetUUIDs();
    
    bool jk_auth_hack = false;
    
    // helper to print hex
    static void printHex(const char* prefix, const uint8_t* data, size_t length);

    std::deque<ProxyTxPacket> tx_queue;
    std::mutex tx_mutex;
    uint32_t last_tx_time_ms = 0;
    
    // JK Specific
    std::vector<uint8_t> jk_rx_buffer;
    void decodeJkTelemetry(const uint8_t* buffer);
};

extern MitmSniffer* g_mitmSniffer;
#define mitmSniffer (*g_mitmSniffer)

#endif // MITM_SNIFFER_H
