#include "ant_ble_server.h"
#include "bms_common.h"
#include "mode_manager.h"

#define ANT_SERVICE_UUID           "FFE0"
#define ANT_CHARACTERISTIC_MAIN    "FFE1"

AntBLEServer* g_antBleServer = nullptr;

static const char* getAntCommandName(uint8_t cmd) {
    switch(cmd) {
        case 0x01: return "Read Status";
        case 0x11: return "Status Resp";
        case 0x02: return "Read Settings";
        case 0x12: return "Settings Resp";
        case 0x03: return "System Log";
        case 0x04: case 0x05: case 0x07: return "V2 Telemetry";
        case 0x14: case 0x15: case 0x17: return "V2 Tel Resp";
        case 0x51: case 0x56: return "Write Settings";
        case 0x61: case 0x66: return "Write Resp";
        case 0x22: return "Ack";
        case 0x43: return "Auth";
        default: return "Other/Unknown";
    }
}

AntBLEServer::AntBLEServer() {
    pServer = nullptr;
    pAntService = nullptr;
    pMainCharacteristic = nullptr;
    deviceConnected = false;
    oldDeviceConnected = false;
    canNotify = false;
    rx_len = 0;
}

AntBLEServer::~AntBLEServer() {}

void AntBLEServer::init() {
    NimBLEDevice::init("ANT-vBMS");
    NimBLEDevice::setPower(ESP_PWR_LVL_P9); // Max TX power
    NimBLEDevice::setSecurityAuth(false, false, false);
    NimBLEDevice::setMTU(255); // Important for larger payloads

    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(this);

    pAntService = pServer->createService(ANT_SERVICE_UUID);

    pMainCharacteristic = pAntService->createCharacteristic(
        ANT_CHARACTERISTIC_MAIN,
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::NOTIFY
    );
    pMainCharacteristic->setCallbacks(this);

    pAntService->start();

    NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(pAntService->getUUID());
    pAdvertising->setScanResponse(true);
    pAdvertising->setMinPreferred(0x06);
    pAdvertising->setMaxPreferred(0x12);
    pAdvertising->start();

    Serial.println("[ANT BLE] Server Initialized. Advertising as 'ANT-vBMS'");
}

void AntBLEServer::update(uint32_t delta_ms) {
    (void)delta_ms;
    // Handle disconnect/connect state transitions without blocking main loop
    if (!deviceConnected && oldDeviceConnected) {
        oldDeviceConnected = deviceConnected;
        canNotify = false;
        rx_len = 0;
        advRestartPending = true;
        advRestartMs = millis();
        statusLed.setState(LED_STATE_ADV);
    }
    if (advRestartPending && !deviceConnected && (millis() - advRestartMs >= 250)) {
        advRestartPending = false;
        pServer->startAdvertising();
        Serial.println("[ANT BLE] Client disconnected. Advertising restarted.");
    }
    if (deviceConnected && !oldDeviceConnected) {
        oldDeviceConnected = deviceConnected;
        advRestartPending = false;
        Serial.println("[ANT BLE] Client connected.");
        statusLed.setState(LED_STATE_CONNECTED);
        canNotify = true;
    }
}

void AntBLEServer::onConnect(NimBLEServer* pServer, ble_gap_conn_desc* desc) {
    deviceConnected = true;
}

void AntBLEServer::onDisconnect(NimBLEServer* pServer) {
    deviceConnected = false;
    antBmsSim.resetAuth();
}

void AntBLEServer::onWrite(NimBLECharacteristic* pCharacteristic) {
    std::string value = pCharacteristic->getValue();
    size_t len = value.length();
    const uint8_t* data = (const uint8_t*)value.data();

    if (len == 0) return;
    

    // 1. Preamble flushing
    if (len >= 2 && data[0] == 0x7E && data[1] == 0xA1) {
        rx_len = 0; // reset buffer if new preamble found
    }
    
    // 2. Buffer Appending
    if (rx_len + len <= sizeof(rx_buffer)) {
        memcpy(&rx_buffer[rx_len], data, len);
        rx_len += len;
    } else {
        rx_len = 0; // Buffer Overflow Guard
        Serial.println("[ANT BLE] RX Buffer Overflow. Dropping packet.");
        return;
    }
    
    // 3. Terminal Sequence Check
    if (rx_len >= 10 && rx_buffer[rx_len - 2] == 0xAA && rx_buffer[rx_len - 1] == 0x55) {
        // Unified Logging Inbound (zero-heap, minimal NimBLE stack)
        uint8_t req_cmd = rx_buffer[2];
        uint16_t req_addr = rx_buffer[3] | (rx_buffer[4] << 8);
        uint8_t req_payload_len = rx_buffer[5];
        bool is_spam = (req_cmd == 0x01 || req_cmd == 0x02 || req_cmd == 0x04 || req_cmd == 0x05 || req_cmd == 0x07);
        if (protocol_log_level == 2 || (protocol_log_level == 1 && !is_spam)) {
            size_t rx_avail = rx_len - 10;
            size_t log_rx_len = (req_payload_len < rx_avail) ? req_payload_len : rx_avail;
            Serial.printf("[ANT -> SIM] Cmd: 0x%02X (%s) | Addr: 0x%04X | Len: 0x%02X | Data: ",
                          req_cmd, getAntCommandName(req_cmd), req_addr, req_payload_len);
            bms_print_hex_bytes(&rx_buffer[6], log_rx_len, 32);
            Serial.println("| Chk: OK");
        }
        
        size_t r_len = antBmsSim.processBleRequest(rx_buffer, rx_len, tx_buffer, sizeof(tx_buffer));
        
        if (r_len >= 10 && canNotify) {
            uint8_t tx_cmd = tx_buffer[2];
            bool is_tx_spam = (tx_cmd == 0x11 || tx_cmd == 0x12 || tx_cmd == 0x14 || tx_cmd == 0x15 || tx_cmd == 0x17);
            if (protocol_log_level == 2 || (protocol_log_level == 1 && !is_tx_spam)) {
                uint16_t tx_addr = tx_buffer[3] | (tx_buffer[4] << 8);
                uint8_t tx_payload_len = tx_buffer[5];
                size_t tx_avail = r_len - 10;
                size_t log_tx_len = (tx_payload_len < tx_avail) ? tx_payload_len : tx_avail;
                Serial.printf("[SIM -> ANT] Cmd: 0x%02X (%s) | Addr: 0x%04X | Len: 0x%02X | Data: ",
                              tx_cmd, getAntCommandName(tx_cmd), tx_addr, tx_payload_len);
                bms_print_hex_bytes(&tx_buffer[6], log_tx_len, 32);
                Serial.println("| Chk: OK");
            }
            
            // Manually slice response into 20-byte chunks for default BLE MTU compatibility
            size_t offset = 0;
            while (offset < r_len) {
                size_t chunk_size = r_len - offset;
                if (chunk_size > 20) chunk_size = 20;
                
                pMainCharacteristic->setValue(&tx_buffer[offset], chunk_size);
                pMainCharacteristic->notify();
                offset += chunk_size;
                if (offset < r_len) {
                    delay(2);
                }
            }
        }
        
        rx_len = 0; // Reset after processing
    }
}
