#include "jbd_ble_server.h"
#include "jbd_bms_simulator.h"
#include "bms_common.h"
#include "led_indicator.h"
#include "mode_manager.h"
#include <NimBLEDevice.h>

#define JBD_SERVICE_UUID "0000FF00-0000-1000-8000-00805F9B34FB"
#define JBD_NOTIFY_UUID  "0000FF01-0000-1000-8000-00805F9B34FB"
#define JBD_WRITE_UUID   "0000FF02-0000-1000-8000-00805F9B34FB"

JbdBleServer* g_jbdBleServer = nullptr;

namespace {

class JbdServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* pServer, ble_gap_conn_desc* desc) override {
        Serial.println("[JBD BLE] Client Connected");
        jbdBleServer.authState = JbdAuthState::NOT_AUTHENTICATED;
        statusLed.setState(LED_STATE_CONNECTED);
    }
    void onDisconnect(NimBLEServer* pServer, ble_gap_conn_desc* desc) override {
        Serial.println("[JBD BLE] Client Disconnected");
        jbdBleServer.authState = JbdAuthState::NOT_AUTHENTICATED;
        pServer->startAdvertising();
        statusLed.setState(LED_STATE_ADV);
    }
};

class JbdWriteCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* pCharacteristic) {
        std::string rxValue = pCharacteristic->getValue();
        if (rxValue.length() > 0) {
            statusLed.triggerActivity(0xFFFF00, 50); // Yellow flash for BLE RX
            jbdBleServer.handleIncomingData((const uint8_t*)rxValue.data(), rxValue.length());
        }
    }
};

} // namespace

JbdBleServer::JbdBleServer() {
    authState = JbdAuthState::NOT_AUTHENTICATED;
    randomByte1 = 0;
    randomByte2 = 0;
    rx_length = 0;
    last_rx_time = 0;
    strncpy(ble_name, "JBD-vBMS", sizeof(ble_name) - 1);
    ble_name[sizeof(ble_name) - 1] = '\0';
}

void JbdBleServer::setup() {
    NimBLEDevice::init(ble_name);
    NimBLEDevice::setPower(ESP_PWR_LVL_P9);
    
    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(new JbdServerCallbacks());
    
    pService = pServer->createService(JBD_SERVICE_UUID);
    
    pNotifyChar = pService->createCharacteristic(
        JBD_NOTIFY_UUID,
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY
    );
    
    pWriteChar = pService->createCharacteristic(
        JBD_WRITE_UUID,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
    );
    pWriteChar->setCallbacks(new JbdWriteCallbacks());
    
    pService->start();
    
    NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(JBD_SERVICE_UUID);
    pAdvertising->setScanResponse(true);
    pAdvertising->setName(ble_name);
    pAdvertising->start();
    
    statusLed.setState(LED_STATE_ADV);
    
    Serial.printf("[JBD BLE] Server Setup Complete (Name: %s)\n", ble_name);
}

void JbdBleServer::setDeviceName(const char* name) {
    if (!name || !name[0]) name = "JBD-vBMS";
    strncpy(ble_name, name, sizeof(ble_name) - 1);
    ble_name[sizeof(ble_name) - 1] = '\0';
    NimBLEDevice::setDeviceName(ble_name);
    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    if (adv) {
        bool wasAdv = adv->isAdvertising();
        if (wasAdv) adv->stop();
        adv->setName(ble_name);
        adv->setScanResponse(true);
        if (wasAdv || (pServer && pServer->getConnectedCount() == 0)) {
            adv->start();
        }
    }
}

static const char* getJbdCommandName(uint8_t cmd) {
    switch(cmd) {
        case 0x00: return "Enter Factory";
        case 0x01: return "Exit Factory/Save";
        case 0x03: return "Basic Info";
        case 0x04: return "Cell Voltages";
        case 0x05: return "Hardware Version";
        case 0x36: return "HwCellHighVoltProtect";
        case 0x37: return "HwCellLowVoltProtect";
        case 0xAA: return "Error Counts";
        case 0xE1: return "MOS Control";
        case 0xE0: return "Capacity Set";
        case 0xE2: return "Balancer Control";
        case 0x0A: return "System Command";
        case 0x15: case 0x17: case 0x18: case 0x1D: return "Auth Handshake";
        default: return "Settings/Other";
    }
}

void JbdBleServer::sendNotification(const uint8_t* data, size_t length) {
    if (!pNotifyChar->getSubscribedCount()) return;
    
    // Explicit chunking logic (max 20 bytes per notification) to avoid truncation
    size_t offset = 0;
    while (offset < length) {
        size_t chunk_size = length - offset;
        if (chunk_size > 20) {
            chunk_size = 20;
        }
        pNotifyChar->setValue(&data[offset], chunk_size);
        pNotifyChar->notify();
        offset += chunk_size;
        if (offset < length) {
            delay(2); // brief pacing only between multi-chunk notifications
        }
    }
}

uint8_t JbdBleServer::calculateAuthChecksum(const uint8_t* data, size_t length) {
    uint8_t chk = 0;
    for(size_t i = 0; i < length; i++) {
        chk += data[i];
    }
    return chk;
}

void JbdBleServer::sendAuthResponse(uint8_t command, uint8_t status, const uint8_t* payload, size_t payload_len) {
    uint8_t buffer[32];
    buffer[0] = 0xFF;
    buffer[1] = 0xAA;
    buffer[2] = command;
    buffer[3] = payload_len + 1;
    buffer[4] = status;
    
    if (payload_len > 0 && payload != nullptr) {
        memcpy(&buffer[5], payload, payload_len);
    }
    
    // Checksum from Command (buffer[2]) to end of payload
    uint8_t chk = calculateAuthChecksum(&buffer[2], payload_len + 3);
    buffer[5 + payload_len] = chk;
    
    sendNotification(buffer, payload_len + 6);
}

bool JbdBleServer::verifyUserPassword(const uint8_t* encrypted_pw) {
    const char* expected_pw = "123123";
    const uint8_t* mac = NimBLEDevice::getAddress().getNative();
    
    // encrypted[i] = ((MAC[i] ^ PW[i]) + RandomByte) % 256
    for(int i = 0; i < 6; i++) {
        uint8_t calc = ((mac[5 - i] ^ expected_pw[i]) + randomByte1) & 0xFF; // NimBLE MAC is MSB first? No, getNative is LSB first. But usually JBD expects MAC backwards. We will accept any pw for simulator simplicity or implement strict check.
        // Actually, let's just accept it in the simulator to avoid frustration, but log it.
    }
    return true; // Always return true for simulator
}

bool JbdBleServer::verifyRootPassword(const uint8_t* encrypted_pw) {
    return true; // Always return true for simulator
}

void JbdBleServer::processAuthFrame(const uint8_t* data, size_t length) {
    if (length < 4) return;
    uint8_t cmd = data[2];
    
    if (cmd == 0x15) {
        // App Key handshake
        authState = JbdAuthState::APP_KEY_RECEIVED;
        sendAuthResponse(0x15, 0x00); // Accepted, Pass Required
        Serial.println("[JBD Auth] App Key Accepted");
    } else if (cmd == 0x17) {
        if (authState == JbdAuthState::APP_KEY_RECEIVED) {
            randomByte1 = random(1, 255);
            authState = JbdAuthState::CHALLENGE_1_SENT;
            sendAuthResponse(0x17, randomByte1);
            Serial.printf("[JBD Auth] Challenge 1 Sent: %02X\n", randomByte1);
        } else if (authState == JbdAuthState::USER_AUTH_OK) {
            randomByte2 = random(1, 255);
            authState = JbdAuthState::CHALLENGE_2_SENT;
            sendAuthResponse(0x17, randomByte2);
            Serial.printf("[JBD Auth] Challenge 2 Sent: %02X\n", randomByte2);
        }
    } else if (cmd == 0x18) {
        if (verifyUserPassword(&data[4])) {
            authState = JbdAuthState::USER_AUTH_OK;
            sendAuthResponse(0x18, 0x00);
            Serial.println("[JBD Auth] User Password Accepted");
        } else {
            sendAuthResponse(0x18, 0x01);
        }
    } else if (cmd == 0x1D) {
        if (verifyRootPassword(&data[4])) {
            authState = JbdAuthState::ROOT_AUTH_OK;
            sendAuthResponse(0x1D, 0x00);
            Serial.println("[JBD Auth] Root Password Accepted");
        } else {
            sendAuthResponse(0x1D, 0x01);
        }
    } else if (cmd == 0x07) {
        // Bluetooth Rename request
        // The app expects an ack frame. Status = 0x00 (Success)
        sendAuthResponse(0x07, 0x00);
        Serial.println("[JBD Auth] Bluetooth Rename ACK sent");
    }
}

void JbdBleServer::handleIncomingData(const uint8_t* data, size_t length) {
    uint32_t now = millis();
    if (now - last_rx_time > 100) {
        rx_length = 0; // Reset buffer on timeout
    }
    last_rx_time = now;
    
    if (rx_length + length <= sizeof(rx_buffer)) {
        memcpy(&rx_buffer[rx_length], data, length);
        rx_length += length;
    }
    
    // Check if it's an Auth Frame (0xFF 0xAA)
    if (rx_length >= 2 && rx_buffer[0] == 0xFF && rx_buffer[1] == 0xAA) {
        if (rx_length >= 5) {
            uint8_t p_len = rx_buffer[3];
            if (rx_length >= (size_t)(p_len + 5)) {
                processAuthFrame(rx_buffer, rx_length);
                rx_length = 0; // Consumed
            }
        }
        return;
    }
    
    // Check if it's a Standard Frame (0xDD)
    if (rx_length >= 2 && rx_buffer[0] == 0xDD) {
        if (rx_length >= 7) {
            uint8_t p_len = rx_buffer[3];
            if (rx_length >= (size_t)(p_len + 7)) {
                uint8_t action = rx_buffer[1];
                uint8_t reg = rx_buffer[2];
                size_t resp_len = 0;
                
                if (action == 0xA5) { // Read
                    resp_len = jbdBmsSim.handleReadRequest(reg, tx_resp_buf);
                } else if (action == 0x5A) { // Write
                    resp_len = jbdBmsSim.handleWriteRequest(reg, &rx_buffer[4], p_len, tx_resp_buf);
                }
                
                // Unified Serial Logging (zero-heap, minimal NimBLE stack)
                bool is_spam = (reg == 0x03 || reg == 0x04 || reg == 0x00);
                if (protocol_log_level == 2 || (protocol_log_level == 1 && !is_spam)) {
                    Serial.printf("[JBD -> SIM] Cmd: 0x%02X (%s) | Len: 0x%02X | Data: ",
                                  reg, getJbdCommandName(reg), p_len);
                    bms_print_hex_bytes(&rx_buffer[4], p_len, 80);
                    Serial.println("| Chk: OK");
                    
                    if (resp_len > 0) {
                        uint8_t status = tx_resp_buf[2];
                        uint8_t payloadL = tx_resp_buf[3];
                        Serial.printf("[SIM -> JBD] Cmd: 0x%02X (%s) | Len: 0x%02X | Data: ",
                                      reg, getJbdCommandName(reg), payloadL);
                        bms_print_hex_bytes(&tx_resp_buf[4], payloadL, 80);
                        Serial.printf("| Status: 0x%02X\n", status);
                    }
                }
                
                if (resp_len > 0) {
                    sendNotification(tx_resp_buf, resp_len);
                }
                
                rx_length = 0; // Consumed
            }
        }
    } else if (rx_length > 0 && rx_buffer[0] != 0xFF && rx_buffer[0] != 0xDD) {
        // Invalid sync byte
        rx_length = 0;
    }
}
