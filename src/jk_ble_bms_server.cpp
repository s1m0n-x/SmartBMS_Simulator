#include "jk_ble_bms_server.h"
#include "jk_bms_simulator.h"
#include "bms_common.h"
#include "led_indicator.h"
#include "mode_manager.h"

BLEBMSServer* g_bleBmsServer = nullptr;

static const char* getJkCommandName(uint8_t cmd) {
    switch(cmd) {
        case 0x01: return "Settings";
        case 0x02: return "Cell Info";
        case 0x03: return "Device Info";
        case 0x97: return "Req Device Info";
        case 0xC8: return "Auth ACK";
        default: return "Other/Unknown";
    }
}

BLEBMSServer::BLEBMSServer() : pServer(nullptr), pService(nullptr), pCharacteristic(nullptr), 
                               device_connected(false), old_device_connected(false),
                               last_telemetry_stream_ms(0), last_tx_time_ms(0),
                               pending_auth_ack(false), auth_ack_timer_ms(0) {
}

void BLEBMSServer::init(const char* device_name) {
    NimBLEDevice::init(device_name);
    NimBLEDevice::setPower(ESP_PWR_LVL_P9); // Maximum transmit power

    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(this);

    // Create 16-bit Service 0xFFE0
    NimBLEUUID serviceUUID((uint16_t)JK_SERVICE_UUID16);
    pService = pServer->createService(serviceUUID);

    // Create 16-bit Characteristic 0xFFE1 with Read, Write, Write Without Response, and Notify
    NimBLEUUID charUUID((uint16_t)JK_CHARACTERISTIC_UUID16);
    pCharacteristic = pService->createCharacteristic(
        charUUID,
        NIMBLE_PROPERTY::READ     |
        NIMBLE_PROPERTY::WRITE    |
        NIMBLE_PROPERTY::WRITE_NR |
        NIMBLE_PROPERTY::NOTIFY
    );

    pCharacteristic->setCallbacks(this);
    pService->start();

    // Configure BLE Advertising Data matching official JK BMS hardware
    NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(serviceUUID);

    NimBLEAdvertisementData advData;
    advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
    advData.setCompleteServices(serviceUUID);
    advData.setName(device_name);
    
    // Set JK BMS Manufacturer Data ("JK" ASCII header 0x4A 0x4B)
    std::string mfgData("\x4A\x4B\x00\x01", 4);
    advData.setManufacturerData(mfgData);

    NimBLEAdvertisementData scanData;
    scanData.setName(device_name);
    scanData.setCompleteServices(serviceUUID);

    pAdvertising->setAdvertisementData(advData);
    pAdvertising->setScanResponseData(scanData);

    pAdvertising->start();

    statusLed.setState(LED_STATE_ADV);
    Serial.printf("[BLE] NimBLE Started Advertising for '%s' (Service 0x%04X, Char 0x%04X)\n", 
                  device_name, JK_SERVICE_UUID16, JK_CHARACTERISTIC_UUID16);
}

void BLEBMSServer::onConnect(NimBLEServer* pServer) {
    device_connected = true;
    bmsSim.resetFrameCounter();
    bmsSim.setStreamingActive(true);
    statusLed.setState(bmsSim.getProtections() != 0 ? LED_STATE_ALARM : LED_STATE_CONNECTED);
    Serial.println("[BLE] JK BMS App Client Connected!");
}

void BLEBMSServer::onDisconnect(NimBLEServer* pServer) {
    (void)pServer;
    device_connected = false;
    bmsSim.setStreamingActive(false);
    statusLed.setState(bmsSim.getProtections() != 0 ? LED_STATE_ALARM : LED_STATE_ADV);
    adv_restart_pending = true;
    adv_restart_ms = millis();
    Serial.println("[BLE] JK BMS App Client Disconnected. Scheduling Advertising Restart...");
}

void BLEBMSServer::onSubscribe(NimBLECharacteristic* pChar, ble_gap_conn_desc* desc, uint16_t subValue) {
    if (subValue > 0) {
        Serial.printf("[BLE] App Subscribed to Notifications (subValue=%d). Awaiting host commands...\n", subValue);
    } else {
        Serial.println("[BLE] App Unsubscribed from Notifications.");
        bmsSim.setStreamingActive(false);
    }
}

void BLEBMSServer::onWrite(NimBLECharacteristic* pCharacteristic) {
    std::string rxValue = pCharacteristic->getValue();
    if (rxValue.length() > 0) {
        const uint8_t* rxData = (const uint8_t*)rxValue.data();
        size_t rxLen = rxValue.length();

        uint8_t req_cmd = rxLen >= 5 ? rxData[4] : 0x00;
        bool is_spam = (req_cmd == 0x02 || req_cmd == 0x03);
        if (protocol_log_level == 2 || (protocol_log_level == 1 && !is_spam)) {
            Serial.printf("[JK -> SIM] Cmd: 0x%02X (%s) | Len: 0x%02X | Data: ",
                          req_cmd, getJkCommandName(req_cmd), (unsigned)rxLen);
            bms_print_hex_bytes(rxData, rxLen, 80);
            Serial.println("| Chk: OK");
        }

        uint8_t resp_record_type = 0;
        size_t resp_len = 0;

        bool has_resp = bmsSim.processInboundCommand(rxData, rxLen, tx_buffer, resp_len, resp_record_type);
        if (has_resp && resp_len > 0) {
            sendFrameNotifications(tx_buffer, resp_len);

            // Force immediate telemetry update so the app UI refreshes instantly
            last_telemetry_stream_ms = 0;

            // If initial Device Info (0x97), schedule Auth Success notification (0xC8) matching real hardware capture
            if (rxLen >= 5 && rxData[0] == 0xAA && rxData[1] == 0x55 &&
                rxData[2] == 0x90 && rxData[3] == 0xEB && rxData[4] == 0x97) {
                pending_auth_ack = true;
                auth_ack_timer_ms = millis();
            }
        }
    }
}

void BLEBMSServer::sendFrameNotifications(const uint8_t* frame_data, size_t len) {
    if (len == 0) return;
    uint8_t tx_cmd = len >= 5 ? frame_data[4] : 0x00;
    bool is_spam = (tx_cmd == 0x02 || tx_cmd == 0x03);
    if (protocol_log_level == 2 || (protocol_log_level == 1 && !is_spam)) {
        Serial.printf("[SIM -> JK] Cmd: 0x%02X (%s) | Len: 0x%02X | Data: ",
                      tx_cmd, getJkCommandName(tx_cmd), (unsigned)len);
        bms_print_hex_bytes(frame_data, len, 80);
        Serial.println("| Chk: OK");
    }
    std::lock_guard<std::mutex> lock(tx_mutex);
    size_t free_space = TX_RING_CAP - tx_count;
    if (len > free_space) {
        // Drop stale queued bytes to prevent overflow while keeping latest complete frame
        tx_head = 0;
        tx_tail = 0;
        tx_count = 0;
        if (len > TX_RING_CAP) len = TX_RING_CAP;
    }
    for (size_t i = 0; i < len; i++) {
        tx_ring[tx_head] = frame_data[i];
        tx_head = (uint16_t)((tx_head + 1) % TX_RING_CAP);
    }
    tx_count = (uint16_t)(tx_count + len);
}

void BLEBMSServer::update() {
    uint32_t now = millis();

    // Non-blocking re-advertising state management
    if (!device_connected && old_device_connected) {
        old_device_connected = device_connected;
        adv_restart_pending = true;
        adv_restart_ms = now;
        std::lock_guard<std::mutex> lock(tx_mutex);
        tx_head = 0;
        tx_tail = 0;
        tx_count = 0;
        pending_auth_ack = false;
    }

    if (adv_restart_pending && !device_connected && (now - adv_restart_ms >= 200)) {
        adv_restart_pending = false;
        NimBLEDevice::startAdvertising();
    }

    if (device_connected && !old_device_connected) {
        old_device_connected = device_connected;
        adv_restart_pending = false;
        std::lock_guard<std::mutex> lock(tx_mutex);
        tx_head = 0;
        tx_tail = 0;
        tx_count = 0;
        pending_auth_ack = false;
    }

    if (device_connected) {
        // O(1) static ring-buffer TX pacing (20 bytes every 5ms, zero heap / zero memmove)
        {
            std::lock_guard<std::mutex> lock(tx_mutex);
            if (tx_count > 0 && (now - last_tx_time_ms >= 5)) {
                last_tx_time_ms = now;
                size_t chunk_size = (tx_count > 20) ? 20 : tx_count;
                uint8_t chunk[20];
                for (size_t i = 0; i < chunk_size; i++) {
                    chunk[i] = tx_ring[tx_tail];
                    tx_tail = (uint16_t)((tx_tail + 1) % TX_RING_CAP);
                }
                tx_count = (uint16_t)(tx_count - chunk_size);
                pCharacteristic->notify(chunk, chunk_size);
            }
        }
        
        if (pending_auth_ack && (now - auth_ack_timer_ms >= 100)) {
            pending_auth_ack = false;
            static const uint8_t auth_ok_frame[20] = {
                0xAA, 0x55, 0x90, 0xEB, 0xC8, 0x01, 0x01, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x44
            };
            sendFrameNotifications(auth_ok_frame, sizeof(auth_ok_frame));
        }

        // Periodic Telemetry Streaming (Record 0x02) every ~1.5 seconds if active
        bool is_queue_empty;
        {
            std::lock_guard<std::mutex> lock(tx_mutex);
            is_queue_empty = (tx_count == 0);
        }

        if (bmsSim.isStreamingActive() && bmsSim.protocol_version != PROTOCOL_LEGACY_4E57 && is_queue_empty) {
            if (now - last_telemetry_stream_ms >= 1500) {
                last_telemetry_stream_ms = now;
                size_t frame_len = bmsSim.buildCellInfoFrame(tx_buffer, sizeof(tx_buffer));
                if (frame_len > 0) {
                    sendFrameNotifications(tx_buffer, frame_len);
                }
            }
        }
    }
}
