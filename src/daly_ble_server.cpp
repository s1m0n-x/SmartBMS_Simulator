#include "daly_ble_server.h"
#include <esp_mac.h>
#include <string.h>
#include "bms_common.h"
#include "daly_bms_simulator.h"
#include "led_indicator.h"
#include "mode_manager.h"

DalyBLEServer* g_dalyBleServer = nullptr;

static const char* getDalyCommandName(uint8_t cmd) {
    switch(cmd) {
        case 0x90: return "Basic Info";
        case 0x91: return "Max/Min Voltage";
        case 0x92: return "Max/Min Temp";
        case 0x93: return "MOS Status";
        case 0x94: return "Status Info";
        case 0x95: return "Cell Voltages";
        case 0x96: return "Cell Temps";
        case 0x97: return "Cell Balancers";
        case 0x98: return "Battery Failure";
        default: return "Other/Unknown";
    }
}

// GATT UUIDs for Daly Smart BMS
#define DALY_SERVICE_UUID           "0000FFF0-0000-1000-8000-00805F9B34FB"
#define DALY_CHARACTERISTIC_NOTIFY  "0000FFF1-0000-1000-8000-00805F9B34FB"
#define DALY_CHARACTERISTIC_WRITE   "0000FFF2-0000-1000-8000-00805F9B34FB"

DalyBLEServer::DalyBLEServer() {
    pServer = nullptr;
    pDalyService = nullptr;
    pNotifyCharacteristic = nullptr;
    pWriteCharacteristic = nullptr;
    deviceConnected = false;
    oldDeviceConnected = false;
    canNotify = false;
}

DalyBLEServer::~DalyBLEServer() {}

void DalyBLEServer::init() {
    Serial.println("Initializing Daly BLE Server...");

    // Default BMS Bridge name (matches DL- filter in Red & Green Daly Apps)
    const char* devName = "DL-vBMS";
    
    NimBLEDevice::init(devName);
    NimBLEDevice::setPower(ESP_PWR_LVL_P9); // Max TX power
    NimBLEDevice::setSecurityAuth(false, false, false);
    NimBLEDevice::setMTU(255); // Important for larger payloads

    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(this);

    pDalyService = pServer->createService(DALY_SERVICE_UUID);

    pNotifyCharacteristic = pDalyService->createCharacteristic(
        DALY_CHARACTERISTIC_NOTIFY,
        NIMBLE_PROPERTY::NOTIFY
    );
    pNotifyCharacteristic->setCallbacks(this);

    pWriteCharacteristic = pDalyService->createCharacteristic(
        DALY_CHARACTERISTIC_WRITE,
        NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE
    );
    pWriteCharacteristic->setCallbacks(this);

    pDalyService->start();

    NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
    // Use 16-bit 0xFFF0 UUID (4B) and omit min/max preferred conn interval (6B) so Flags+UUID+Name+mfgData fit in 31B ADV
    pAdvertising->addServiceUUID(NimBLEUUID((uint16_t)0xFFF0));

    // Build Manufacturer Data required by Red App
    // Format: [CompanyID 0x0106] [0x00] [MAC 6 bytes] [0x44 0x4C ('DL')]
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_BT);
    char mfgRaw[11] = {
        (char)0x06, (char)0x01, (char)0x00,
        (char)mac[0], (char)mac[1], (char)mac[2],
        (char)mac[3], (char)mac[4], (char)mac[5],
        (char)0x44, (char)0x4C
    };
    pAdvertising->setManufacturerData(std::string(mfgRaw, sizeof(mfgRaw)));

    pAdvertising->setScanResponse(true);
    pAdvertising->start();

    Serial.println("[BLE] Daly BMS Advertising started as 'DL-vBMS'");
}

void DalyBLEServer::update(uint32_t delta_ms) {
    (void)delta_ms;
    if (!deviceConnected && oldDeviceConnected) {
        oldDeviceConnected = deviceConnected;
        canNotify = false;
        advRestartPending = true;
        advRestartMs = millis();
        statusLed.setState(LED_STATE_ADV);
    }
    if (advRestartPending && !deviceConnected && (millis() - advRestartMs >= 250)) {
        advRestartPending = false;
        if (!NimBLEDevice::getAdvertising()->isAdvertising()) {
            pServer->startAdvertising();
        }
        Serial.println("[BLE] Daly BMS App Client Disconnected. Advertising restarted.");
    }
    if (deviceConnected && !oldDeviceConnected) {
        oldDeviceConnected = deviceConnected;
        advRestartPending = false;
        Serial.println("[BLE] Daly BMS App Client Connected!");
        statusLed.setState(LED_STATE_CONNECTED);
    }
}

void DalyBLEServer::onConnect(NimBLEServer* pServer) {
    deviceConnected = true;
}

void DalyBLEServer::onDisconnect(NimBLEServer* pServer) {
    deviceConnected = false;
}

void DalyBLEServer::onSubscribe(NimBLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc, uint16_t subValue) {
    if (pCharacteristic->getUUID() == NimBLEUUID(DALY_CHARACTERISTIC_NOTIFY)) {
        if (subValue == 1) {
            canNotify = true;
            Serial.println("[BLE] App Subscribed to Notifications (FFF1). Awaiting commands...");
        } else {
            canNotify = false;
        }
    }
}

void DalyBLEServer::onWrite(NimBLECharacteristic* pCharacteristic) {
    if (pCharacteristic->getUUID() == NimBLEUUID(DALY_CHARACTERISTIC_WRITE)) {
        std::string rxValue = pCharacteristic->getValue();
        size_t rx_len = rxValue.length();
        
        if (rx_len > 0) {
            const uint8_t* req_buf = (const uint8_t*)rxValue.data();
            
            uint8_t req_cmd = 0x00;
            const char* cmd_name = "Unknown";
            bool is_spam = false;
            
            if (rx_len > 0) {
                if (req_buf[0] == 0xA5 && rx_len >= 3) {
                    req_cmd = req_buf[2];
                    cmd_name = getDalyCommandName(req_cmd);
                    is_spam = (req_cmd >= 0x90 && req_cmd <= 0x98);
                } else if ((req_buf[0] == 0x81 || req_buf[0] == 0xD2) && rx_len >= 2) {
                    req_cmd = req_buf[1]; // Modbus Function Code
                    if (req_cmd == 0x03) cmd_name = "Read Holding Regs";
                    else if (req_cmd == 0x06) cmd_name = "Write Single Reg";
                    else if (req_cmd == 0x10) cmd_name = "Write Multi Regs";
                    else cmd_name = "Modbus Func";
                    is_spam = (req_cmd == 0x03); // Read spam
                }
            }
            
            if (protocol_log_level == 2 || (protocol_log_level == 1 && !is_spam)) {
                Serial.printf("[DALY -> SIM] Cmd: 0x%02X (%s) | Data: ", req_cmd, cmd_name);
                bms_print_hex_bytes(req_buf, rx_len, 120);
                Serial.println();
            }
            size_t resp_len = dalyBmsSim.processRequest(req_buf, rx_len, tx_resp_buf, sizeof(tx_resp_buf));
            
            if (resp_len > 0) {
                statusLed.triggerActivity(0xFFFF00, 50); // Yellow flash for BLE RX
                sendResponse(tx_resp_buf, resp_len);
            }
        }
    }
}

void DalyBLEServer::sendResponse(const uint8_t* data, size_t length) {
    if (deviceConnected && canNotify && pNotifyCharacteristic) {
        uint8_t tx_cmd = 0x00;
        const char* cmd_name = "Unknown";
        bool is_spam = false;
        
        if (length > 0) {
            if (data[0] == 0xA5 && length >= 3) {
                tx_cmd = data[2];
                cmd_name = getDalyCommandName(tx_cmd);
                is_spam = (tx_cmd >= 0x90 && tx_cmd <= 0x98);
            } else if ((data[0] == 0x51 || data[0] == 0xD2) && length >= 2) {
                tx_cmd = data[1]; // Modbus Function Code
                if (tx_cmd == 0x03) cmd_name = "Read Holding Regs";
                else if (tx_cmd == 0x06) cmd_name = "Write Single Reg";
                else if (tx_cmd == 0x10) cmd_name = "Write Multi Regs";
                else cmd_name = "Modbus Func";
                is_spam = (tx_cmd == 0x03);
            }
        }
        
        if (protocol_log_level == 2 || (protocol_log_level == 1 && !is_spam)) {
            Serial.printf("[SIM -> DALY] Cmd: 0x%02X (%s) | Data: ", tx_cmd, cmd_name);
            bms_print_hex_bytes(data, length, 120);
            Serial.println();
        }
        pNotifyCharacteristic->setValue(data, length);
        pNotifyCharacteristic->notify();
    }
}
