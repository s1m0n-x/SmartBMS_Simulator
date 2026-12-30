#ifndef JBD_BLE_SERVER_H
#define JBD_BLE_SERVER_H

#include <Arduino.h>
#include <NimBLEDevice.h>

enum class JbdAuthState {
    NOT_AUTHENTICATED,
    APP_KEY_RECEIVED,
    CHALLENGE_1_SENT,
    USER_AUTH_OK,
    CHALLENGE_2_SENT,
    ROOT_AUTH_OK
};

class JbdBleServer {
public:
    JbdBleServer();
    void setup();
    void setDeviceName(const char* name);
    const char* getDeviceName() const { return ble_name; }
    void sendNotification(const uint8_t* data, size_t length);
    void handleIncomingData(const uint8_t* data, size_t length);
    
    // Auth internals
    JbdAuthState authState;
    uint8_t randomByte1;
    uint8_t randomByte2;
    
    void processAuthFrame(const uint8_t* data, size_t length);
    void sendAuthResponse(uint8_t command, uint8_t status, const uint8_t* payload = nullptr, size_t payload_len = 0);
    bool verifyUserPassword(const uint8_t* encrypted_pw);
    bool verifyRootPassword(const uint8_t* encrypted_pw);
    uint8_t calculateAuthChecksum(const uint8_t* data, size_t length);

private:
    NimBLEServer* pServer;
    NimBLEService* pService;
    NimBLECharacteristic* pNotifyChar;
    NimBLECharacteristic* pWriteChar;
    
    // Chunking & TX response buffer (off NimBLE callback stack)
    char ble_name[24];
    uint8_t rx_buffer[256];
    uint8_t tx_resp_buf[264];
    size_t rx_length;
    uint32_t last_rx_time;
};

extern JbdBleServer* g_jbdBleServer;
#define jbdBleServer (*g_jbdBleServer)

#endif // JBD_BLE_SERVER_H
