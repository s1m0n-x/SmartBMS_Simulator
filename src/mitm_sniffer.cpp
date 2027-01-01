#include "mitm_sniffer.h"
#include "mode_manager.h"
#include <esp_mac.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <utility>

uint8_t mitm_log_level = 1;

MitmSniffer* g_mitmSniffer = nullptr;

MitmSniffer::MitmSniffer() {
    currentState = MitmState::MENU;
    targetType = TargetBmsType::NONE;
    pBLEScan = nullptr;
    pClient = nullptr;
    pServer = nullptr;
    serial_rx_buf[0] = '\0';
    serial_rx_idx = 0;
    charMap.clear();
    remoteToLocalMap.clear();
}

void MitmSniffer::init() {
    jk_rx_buffer.reserve(320);
    printMenu();
}

void MitmSniffer::update(uint32_t delta_ms) {
    if (Serial.available() > 0) {
        processSerialInput();
    }
    
    // Process TX Queue with 5ms pacing
    if (currentState == MitmState::PROXYING && pServer != nullptr && pServer->getConnectedCount() > 0) {
        std::lock_guard<std::mutex> lock(tx_mutex);
        if (!tx_queue.empty()) {
            if (millis() - last_tx_time_ms >= 5) {
                last_tx_time_ms = millis();
                ProxyTxPacket pkt = std::move(tx_queue.front());
                tx_queue.pop_front();
                pkt.pChar->setValue(pkt.data.data(), pkt.data.size());
                pkt.pChar->notify();
            }
        }
    } else if (currentState == MitmState::PROXYING && pServer != nullptr && pServer->getConnectedCount() == 0) {
        std::lock_guard<std::mutex> lock(tx_mutex);
        tx_queue.clear();
    }
}

void MitmSniffer::printMenu() {
    Serial.println("\n==================================");
    Serial.println("  BMS MITM PROXY SNIFFER");
    Serial.println("==================================");
    Serial.println("Select target BMS type:");
    Serial.println("1: JBD");
    Serial.println("2: ANT");
    Serial.println("3: JK");
    Serial.println("4: Daly");
    Serial.println("----------------------------------");
    Serial.printf("j: Toggle JK Auth Hack (Currently: %s)\n", jk_auth_hack ? "ON" : "OFF");
    Serial.println("log 0: Mute console (No spam)");
    Serial.println("log 1: Show writes only (Smart mode)");
    Serial.println("log 2: Show all decoded commands");
    Serial.println("log 3: Show full Hex dumps");
    Serial.println("mode <jbd|ant|jk|daly>: Switch to BMS Simulator");
    Serial.println("reboot: Restart proxy");
    Serial.println("==================================");
    Serial.print("Choice: ");
    currentState = MitmState::MENU;
}

void MitmSniffer::processSerialInput() {
    while (Serial.available() > 0) {
        char c = static_cast<char>(Serial.read());
        if (c == '\n' || c == '\r') {
            if (serial_rx_idx > 0) {
                serial_rx_buf[serial_rx_idx] = '\0';
                serial_rx_idx = 0;
                handleInput(serial_rx_buf);
            }
        } else if (c == '\b' || c == 0x7F) {
            if (serial_rx_idx > 0) {
                serial_rx_idx--;
            }
        } else if (serial_rx_idx < sizeof(serial_rx_buf) - 1) {
            serial_rx_buf[serial_rx_idx++] = c;
        }
    }
}

void MitmSniffer::handleInput(const char* raw_line) {
    if (!raw_line) return;
    while (*raw_line && isspace(static_cast<unsigned char>(*raw_line))) {
        raw_line++;
    }
    char line[128];
    strncpy(line, raw_line, sizeof(line) - 1);
    line[sizeof(line) - 1] = '\0';
    size_t len = strlen(line);
    while (len > 0 && isspace(static_cast<unsigned char>(line[len - 1]))) {
        line[--len] = '\0';
    }
    if (len == 0) return;

    // Global commands (work in ALL states; 'json' is completely silent with no echo)
    if (strcasecmp(line, "json") == 0) {
        const char* tname = targetType == TargetBmsType::JBD  ? "jbd"  :
                            targetType == TargetBmsType::ANT  ? "ant"  :
                            targetType == TargetBmsType::JK   ? "jk"   :
                            targetType == TargetBmsType::DALY ? "daly" : "none";
        Serial.printf("JSON:{\"bms\":\"mitm\",\"state\":%d,\"target\":\"%s\",\"log\":%u,\"jk_hack\":%d,\"heap\":%u}\n",
            (int)currentState, tname, (unsigned)mitm_log_level, jk_auth_hack ? 1 : 0, (unsigned)ESP.getFreeHeap());
        return;
    } else if (strncasecmp(line, "log ", 4) == 0) {
        int lvl = atoi(line + 4);
        if (lvl < 0) lvl = 0;
        else if (lvl > 3) lvl = 3;
        mitm_log_level = static_cast<uint8_t>(lvl);
        Serial.printf("Log level set to %u\n", (unsigned)mitm_log_level);
        return;
    } else if (strcasecmp(line, "reboot") == 0) {
        ESP.restart();
        return;
    }

    if (mode_handle_global_cli(line)) {
        return;
    }

    if (currentState == MitmState::MENU) {
        Serial.println(line);
        if (strcasecmp(line, "help") == 0 || strcasecmp(line, "h") == 0 || strcmp(line, "?") == 0) {
            printMenu();
            return;
        } else if (strcasecmp(line, "j") == 0) {
            jk_auth_hack = !jk_auth_hack;
            Serial.printf("JK Auth Hack is now %s\n", jk_auth_hack ? "ON" : "OFF");
            return;
        }

        char* endptr = nullptr;
        long choice = strtol(line, &endptr, 10);
        if (endptr == line || *endptr != '\0') {
            choice = -1;
        }
        switch (choice) {
            case 1: targetType = TargetBmsType::JBD; Serial.println("Selected JBD"); break;
            case 2: targetType = TargetBmsType::ANT; Serial.println("Selected ANT"); break;
            case 3: targetType = TargetBmsType::JK; Serial.println("Selected JK"); break;
            case 4: targetType = TargetBmsType::DALY; Serial.println("Selected Daly"); break;
            default:
                Serial.println("Invalid choice. Type 'help' for menu.");
                return;
        }
        
        setTargetUUIDs();
        startScanning();
    } else if (currentState == MitmState::SELECT_DEVICE) {
        Serial.println(line);
        if (strcasecmp(line, "r") == 0) {
            startScanning();
            return;
        } else if (strcasecmp(line, "help") == 0 || strcasecmp(line, "h") == 0 || strcmp(line, "?") == 0) {
            Serial.println("Commands: [number] connect, 'r' rescan, 'log 0-3' change logging, 'mode <bms>' switch simulator, 'reboot' restart.");
            return;
        }

        char* endptr = nullptr;
        long choice = strtol(line, &endptr, 10);
        if (endptr != line && *endptr == '\0' && choice >= 0 && static_cast<size_t>(choice) < scannedDevices.size()) {
            connectToTarget(scannedDevices[static_cast<size_t>(choice)].address);
        } else {
            Serial.println("Invalid choice. Select from list or 'r' to rescan.");
        }
    }
}

void MitmSniffer::setTargetUUIDs() {
    switch (targetType) {
        case TargetBmsType::JBD:
            targetServiceUUID = NimBLEUUID("0000FF00-0000-1000-8000-00805F9B34FB");
            targetNotifyUUID  = NimBLEUUID("0000FF01-0000-1000-8000-00805F9B34FB");
            targetWriteUUID   = NimBLEUUID("0000FF02-0000-1000-8000-00805F9B34FB");
            break;
        case TargetBmsType::DALY:
            targetServiceUUID = NimBLEUUID("0000FFF0-0000-1000-8000-00805F9B34FB");
            targetNotifyUUID  = NimBLEUUID("0000FFF1-0000-1000-8000-00805F9B34FB");
            targetWriteUUID   = NimBLEUUID("0000FFF2-0000-1000-8000-00805F9B34FB");
            break;
        case TargetBmsType::JK:
        case TargetBmsType::ANT:
            targetServiceUUID = NimBLEUUID((uint16_t)0xFFE0);
            targetNotifyUUID  = NimBLEUUID((uint16_t)0xFFE1);
            targetWriteUUID   = NimBLEUUID((uint16_t)0xFFE1);
            break;
        default:
            break;
    }
}

void MitmSniffer::startScanning() {
    if (pServer == nullptr) {
        setupProxyServer(); // Initialize NimBLE, Server, and Service statically
        
        pClient = NimBLEDevice::createClient();
        pClient->setClientCallbacks(this);
    }

    currentState = MitmState::SCANNING;
    scannedDevices.clear();
    
    Serial.println("Scanning for 5 seconds...");
    
    pBLEScan = NimBLEDevice::getScan();
    pBLEScan->setAdvertisedDeviceCallbacks(this);
    pBLEScan->setActiveScan(true);
    pBLEScan->setInterval(100);
    pBLEScan->setWindow(99);
    
    pBLEScan->start(5, false);
    pBLEScan->clearResults();
    
    currentState = MitmState::SELECT_DEVICE;
    
    Serial.println("\nScan complete. Found devices:");
    if (scannedDevices.empty()) {
        Serial.println("No devices found matching target BMS UUID. Press 'r' to rescan.");
    } else {
        for (size_t i = 0; i < scannedDevices.size(); i++) {
            Serial.printf("[%d] %s (%s) - RSSI: %d\n", 
                          i, 
                          scannedDevices[i].name.c_str(), 
                          scannedDevices[i].address.toString().c_str(), 
                          scannedDevices[i].rssi);
        }
        Serial.println("Enter number to connect, or 'r' to rescan:");
    }
}

void MitmSniffer::onResult(NimBLEAdvertisedDevice* advertisedDevice) {
    if (advertisedDevice == nullptr) return;
    if (scannedDevices.size() >= MITM_MAX_SCANNED_DEVICES) {
        return;
    }

    NimBLEAddress addr = advertisedDevice->getAddress();
    for (const auto& d : scannedDevices) {
        if (d.address == addr) {
            return;
        }
    }

    // Some BMS (like Daly) do not advertise their Service UUIDs.
    // So we add unique discovered devices up to MITM_MAX_SCANNED_DEVICES and let the user pick.
    ScannedDevice dev;
    dev.address = addr;
    dev.name = advertisedDevice->haveName() ? advertisedDevice->getName() : "Unknown";
    dev.rssi = advertisedDevice->getRSSI();
    dev.mfgData = advertisedDevice->getManufacturerData();
    int sDataCount = advertisedDevice->getServiceDataCount();
    for (int i = 0; i < sDataCount; i++) {
        dev.serviceData.push_back({advertisedDevice->getServiceDataUUID(i), advertisedDevice->getServiceData(i)});
    }
    scannedDevices.push_back(std::move(dev));
}

void MitmSniffer::connectToTarget(NimBLEAddress address) {
    currentState = MitmState::CONNECTING;
    Serial.printf("Connecting to %s...\n", address.toString().c_str());
    
    if (pClient->connect(address)) {
        Serial.println("Connected to physical BMS!");
        // --- MAP SERVICES AND CHARACTERISTICS ---
        Serial.println("--- Mapping Physical BMS GATT Table ---");
        charMap.clear();
        remoteToLocalMap.clear();
        
        for (int attempt = 0; attempt < 2 && charMap.empty(); attempt++) {
            if (attempt > 0) {
                delay(250);
            }
            std::vector<NimBLERemoteService*>* pServices = pClient->getServices(true);
            if (pServices != nullptr) {
                for (auto pSvc : *pServices) {
                    NimBLEUUID svcUUID = pSvc->getUUID();
                    if (!svcUUID.equals(targetServiceUUID)) {
                        continue;
                    }
                    NimBLEService* pLocalSvc = pServer->getServiceByUUID(svcUUID);
                    
                    if (pLocalSvc != nullptr) {
                        Serial.printf("Found Matching Service: %s\n", svcUUID.toString().c_str());
                        std::vector<NimBLERemoteCharacteristic*>* pChars = pSvc->getCharacteristics(true);
                        if (pChars != nullptr) {
                            for (auto pRemoteChar : *pChars) {
                                NimBLECharacteristic* pLocalChar = pLocalSvc->getCharacteristic(pRemoteChar->getUUID());
                                if (pLocalChar != nullptr) {
                                    charMap[pLocalChar] = pRemoteChar;
                                    remoteToLocalMap[pRemoteChar] = pLocalChar;
                                    
                                    Serial.printf("  Mapped Characteristic: %s\n", pRemoteChar->getUUID().toString().c_str());
                                    
                                    if (pRemoteChar->getUUID().equals(NimBLEUUID((uint16_t)0xFFE1)) || targetType != TargetBmsType::JK) {
                                        if (pRemoteChar->canNotify() || pRemoteChar->canIndicate()) {
                                            bool isNotify = pRemoteChar->canNotify();
                                            bool subOk = pRemoteChar->subscribe(isNotify, notifyCallback);
                                            // Ensure CCCD (0x2902) is explicitly written (NimBLE-Arduino 1.4.x can skip write if descriptor wasn't cached yet)
                                            NimBLERemoteDescriptor* pDesc = pRemoteChar->getDescriptor(NimBLEUUID((uint16_t)0x2902));
                                            if (pDesc != nullptr) {
                                                uint8_t cccd[2] = { static_cast<uint8_t>(isNotify ? 0x01 : 0x02), 0x00 };
                                                subOk = pDesc->writeValue(cccd, 2, true) || subOk;
                                            }
                                            Serial.printf("    Subscribed to %s: %s\n", isNotify ? "Notify" : "Indicate", subOk ? "OK" : "FAIL");
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        if (charMap.empty()) {
            Serial.println("[MITM] No matching BMS characteristics mapped; disconnecting.");
            pClient->disconnect();
            currentState = scannedDevices.empty() ? MitmState::MENU : MitmState::SELECT_DEVICE;
            return;
        }
        Serial.println("--- Mapping Complete ---");
        
        NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
        
        std::string originalName;
        std::string originalMfgData = "";
        std::vector<std::pair<NimBLEUUID, std::string>> originalServiceData;
        
        for (auto& d : scannedDevices) {
            if (d.address == address) {
                originalName = d.name;
                originalMfgData = d.mfgData;
                originalServiceData = d.serviceData;
                break;
            }
        }

        const char* proxyAdvName = "MITM-c3";
        switch (targetType) {
            case TargetBmsType::JBD:  proxyAdvName = "JBD-c3";  break;
            case TargetBmsType::ANT:  proxyAdvName = "ant-c3";  break;
            case TargetBmsType::JK:   proxyAdvName = "jK-c3";   break;
            case TargetBmsType::DALY: proxyAdvName = "DL-c3";   break;
            default: break;
        }

        if (targetType == TargetBmsType::DALY) {
            // For Daly (Red App), broadcast our OWN ESP32 MAC address in Mfg Data while using distinct proxy name
            uint8_t mac[6];
            esp_read_mac(mac, ESP_MAC_BT);

            std::string mfgData = "";
            mfgData += (char)0x06;
            mfgData += (char)0x01;
            mfgData += (char)0x00;
            for(int i=0; i<6; i++) {
                mfgData += (char)mac[i];
            }
            mfgData += (char)0x44; // 'D'
            mfgData += (char)0x4C; // 'L'

            NimBLEDevice::setDeviceName(proxyAdvName);
            pAdvertising->setName(proxyAdvName);
            pAdvertising->setManufacturerData(mfgData);

            // Re-add the service UUID (Daly Red App checks this in advertising packets)
            pAdvertising->addServiceUUID(targetServiceUUID);
        } else {
            NimBLEDevice::setDeviceName(proxyAdvName);
            pAdvertising->setName(proxyAdvName);
            if (originalMfgData.length() > 0) {
                pAdvertising->setManufacturerData(originalMfgData);
            } else if (targetType == TargetBmsType::JK) {
                // JK App absolutely requires JK Manufacturer Data
                std::string jkMfg("\x4A\x4B\x00\x01", 4);
                pAdvertising->setManufacturerData(jkMfg);
            }
            for (const auto& sd : originalServiceData) {
                pAdvertising->setServiceData(sd.first, sd.second);
            }

            // Re-add the service UUID (essential for app filtering)
            pAdvertising->addServiceUUID(targetServiceUUID);
        }

        pAdvertising->setScanResponse(true);
        pAdvertising->start();
        Serial.printf("Proxy Server is now advertising as '%s' (target '%s'). Waiting for App to connect...\n",
                      proxyAdvName, originalName.c_str());
        currentState = MitmState::PROXYING;
        
    } else {
        Serial.println("Failed to connect.");
        currentState = MitmState::SELECT_DEVICE;
    }
}

void MitmSniffer::setupProxyServer() {
    Serial.println("Initializing BLE Stack...");
    
    const char* proxyName = "PROXY-BMS";
    switch(targetType) {
        case TargetBmsType::JBD:  proxyName = "PROXY-JBD";  break;
        case TargetBmsType::DALY: proxyName = "PROXY-DALY"; break;
        case TargetBmsType::JK:   proxyName = "PROXY-JK";   break;
        case TargetBmsType::ANT:  proxyName = "PROXY-ANT";  break;
        default: break;
    }
    
    NimBLEDevice::init(proxyName);
    NimBLEDevice::setPower(ESP_PWR_LVL_P9); // Max TX power
    NimBLEDevice::setSecurityAuth(false, false, false);
    NimBLEDevice::setMTU(517);
    
    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(this);
    
    // Create static services based on Target Type
    if (targetType == TargetBmsType::JK || targetType == TargetBmsType::ANT) {
        NimBLEService* pSvc = pServer->createService(targetServiceUUID);
        static const uint16_t kFfeChars[3] = {0xFFE1, 0xFFE2, 0xFFE3};
        for (uint16_t cid : kFfeChars) {
            NimBLECharacteristic* pChar = pSvc->createCharacteristic(
                NimBLEUUID(cid),
                NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::NOTIFY
            );
            pChar->setCallbacks(this);
        }
        pSvc->start();
    } else {
        // JBD / DALY
        NimBLEService* pSvc = pServer->createService(targetServiceUUID);
        pSvc->createCharacteristic(targetNotifyUUID, NIMBLE_PROPERTY::NOTIFY);
        NimBLECharacteristic* pChar = pSvc->createCharacteristic(targetWriteUUID, NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE);
        pChar->setCallbacks(this);
        pSvc->start();
    }
    
    pServer->start(); // Start server BEFORE scanning
}

void MitmSniffer::onConnect(NimBLEClient* pClient) {
    // Client connected to physical BMS
}

void MitmSniffer::onDisconnect(NimBLEClient* pClient) {
    (void)pClient;
    Serial.println("Disconnected from physical BMS.");
    NimBLEAdvertising* pAdv = NimBLEDevice::getAdvertising();
    if (pAdv && pAdv->isAdvertising()) {
        pAdv->stop();
    }
    if (pServer != nullptr && pServer->getConnectedCount() > 0) {
        for (uint16_t connId : pServer->getPeerDevices()) {
            pServer->disconnect(connId);
        }
    }
    if (currentState == MitmState::PROXYING) {
        currentState = scannedDevices.empty() ? MitmState::MENU : MitmState::SELECT_DEVICE;
        printMenu();
    }
}

void MitmSniffer::onConnect(NimBLEServer* pServer, ble_gap_conn_desc* desc) {
    Serial.println("App connected to Proxy!");
}

void MitmSniffer::onDisconnect(NimBLEServer* pServer) {
    (void)pServer;
    Serial.println("App disconnected from Proxy.");
    if (currentState == MitmState::PROXYING && pClient != nullptr && pClient->isConnected()) {
        NimBLEDevice::startAdvertising();
    }
}

void MitmSniffer::onRead(NimBLECharacteristic* pCharacteristic) {
    auto it = mitmSniffer.charMap.find(pCharacteristic);
    if (it != mitmSniffer.charMap.end() && it->second != nullptr &&
        mitmSniffer.pClient != nullptr && mitmSniffer.pClient->isConnected()) {
        if (it->second->canRead()) {
            std::string val = it->second->readValue();
            pCharacteristic->setValue(val);
            printHex("APP <- BMS (Read)", (const uint8_t*)val.data(), val.length());
        }
    }
}

void MitmSniffer::onWrite(NimBLECharacteristic* pCharacteristic) {
    // App wrote to Proxy, forward to physical BMS
    std::string value = pCharacteristic->getValue();
    if (value.length() > 0) {
        printHex("APP -> BMS", (const uint8_t*)value.data(), value.length());
        
        // HACK: Bypass JK App MAC-based encryption (now toggleable)
        if (mitmSniffer.jk_auth_hack && mitmSniffer.targetType == TargetBmsType::JK && value.length() == 20) {
            if ((uint8_t)value[0] == 0xAA && (uint8_t)value[1] == 0x55 && (uint8_t)value[4] == 0x97) {
                Serial.println("Intercepted JK 0x97 command! Replacing encrypted payload with plaintext...");
                uint8_t plain_97[20] = {0xAA, 0x55, 0x90, 0xEB, 0x97, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11};
                value = std::string((char*)plain_97, 20);
            }
        }
        
        auto it = mitmSniffer.charMap.find(pCharacteristic);
        if (it != mitmSniffer.charMap.end() && it->second != nullptr &&
            mitmSniffer.pClient != nullptr && mitmSniffer.pClient->isConnected()) {
            NimBLERemoteCharacteristic* pRemoteChar = it->second;
            bool response = true;
            if (pRemoteChar->canWriteNoResponse()) {
                response = false;
            } else if (pRemoteChar->canWrite()) {
                response = true;
            }
            if (!pRemoteChar->writeValue((const uint8_t*)value.data(), value.length(), response)) {
                Serial.println("Write failed with preferred response type, trying fallback...");
                if (!pRemoteChar->writeValue((const uint8_t*)value.data(), value.length(), !response)) {
                    Serial.println("Write failed completely!");
                }
            }
        }
    }
}

void MitmSniffer::onSubscribe(NimBLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc, uint16_t subValue) {
    if (subValue != 0) {
        Serial.println("App subscribed to Proxy notifications.");
    }
}

void MitmSniffer::notifyCallback(NimBLERemoteCharacteristic* pBLERemoteCharacteristic, uint8_t* pData, size_t length, bool isNotify) {
    if (mitmSniffer.pServer != nullptr && mitmSniffer.pServer->getConnectedCount() > 0) {
        // Physical BMS notified Client, forward to App
        printHex("BMS -> APP", pData, length);
        auto it = mitmSniffer.remoteToLocalMap.find(pBLERemoteCharacteristic);
        if (it != mitmSniffer.remoteToLocalMap.end() && it->second != nullptr) {
            std::lock_guard<std::mutex> lock(mitmSniffer.tx_mutex);
            if (mitmSniffer.tx_queue.size() < MITM_MAX_TX_QUEUE) {
                ProxyTxPacket pkt;
                pkt.pChar = it->second;
                pkt.data.assign(pData, pData + length);
                mitmSniffer.tx_queue.push_back(std::move(pkt));
            }
        }
    }
}

static const char* getJkRegisterName(uint8_t cmd) {
    switch(cmd) {
        // Smart Sleep
        case 0x01: return "Smart Sleep Volt.";
        case 0x2D: return "SmartSleep";
        case 0x39: return "Smart Sleep Time";
        // Voltage Protection
        case 0x02: return "Cell UVP";
        case 0x03: return "Cell UVPR";
        case 0x04: return "Cell OVP";
        case 0x05: return "Cell OVPR";
        case 0x07: return "SOC-100% Volt.";
        case 0x08: return "SOC-0% Volt.";
        case 0x09: return "Cell RCV";
        case 0x0A: return "Cell RFV";
        case 0x0B: return "PwrOff Volt.";
        // Active Balancer
        case 0x06: return "Bal. Delta Volt.";
        case 0x13: return "Max. Bal. Current";
        case 0x1F: return "Balancer Switch";
        case 0x22: return "Bal. Start Volt.";
        case 0x23: return "Con. WireRes. Params";
        // Current Protection
        case 0x0C: return "Continued ChgCurr.";
        case 0x0D: return "Chg OCP Delay";
        case 0x0E: return "Chg OCPR Time";
        case 0x0F: return "Continued DsgCurr.";
        case 0x10: return "Dsg OCP Delay";
        case 0x11: return "Dsg OCPR Time";
        case 0x33: return "Discharge OCP 2";
        case 0x34: return "Discharge OCP 3";
        // ShortCircuit Protection
        case 0x12: return "SCPR Timer";
        case 0x21: return "SCP Delay";
        // Temperatur Protection
        case 0x14: return "Charge OTP";
        case 0x15: return "Charge OTPR";
        case 0x16: return "Discharge OTP";
        case 0x17: return "Discharge OTPR";
        case 0x18: return "Charge UTP";
        case 0x19: return "Charge UTPR";
        case 0x1A: return "CMOS OTP";
        case 0x1B: return "CMOS OTPR";
        case 0x28: return "Disable Temp-Sensor";
        // Core Params & Control
        case 0x1C: return "Cell Count";
        case 0x1D: return "ChgMOS Switch";
        case 0x1E: return "DsgMOS Switch";
        case 0x20: return "Capacity";
        case 0x2B: return "LCD Always On";
        case 0x2E: return "Dis-Limiter";
        case 0x6B: return "Emergency Switch";
        // Alarm & Emergency
        case 0x32: return "Intermittent alarm";
        case 0xA9: return "LCD Buzzer Trigger";
        case 0xAC: return "LCD Buzzer Trigger Val.";
        case 0xAD: return "LCD Buzzer Release Val.";
        case 0xAA: return "DRY1 Trigger";
        case 0xAE: return "DRY1 Trigger Val.";
        case 0xAF: return "DRY1 Release Val.";
        case 0xB5: return "Emerg. Time";
        // Data & Communications
        case 0x24: return "Device Address";
        case 0x2F: return "Timed Stored Data";
        case 0xB2: return "Data Store Period";
        case 0x9F: return "User Data 1";
        case 0xA2: return "User Data 2";
        case 0xA6: return "CAN Protocol No.";
        case 0xA5: return "UART1 Protocol No.";
        case 0xA8: return "UART2 Protocol No.";
        // Charge Controll
        case 0x30: return "Charge Float Mode";
        case 0xB3: return "RCV Time";
        case 0xB4: return "RFV Time";
        // Factory / Quick
        case 0x64: return "Volt. Calibration";
        case 0x67: return "Curr. Calibration";
        case 0x68: return "Preset NMC/NCA";
        case 0x69: return "Preset LFP";
        case 0x6A: return "Preset LTO";
        case 0x6C: return "Factory/System Reset";
        default: return "Unknown";
    }
}

void MitmSniffer::printHex(const char* prefix, const uint8_t* data, size_t length) {
    if (mitm_log_level == 0) return;
    
    // Suppress JK BMS 'AT\r\n' UART pings to BLE module to prevent console spam
    if (length == 4 && data[0] == 0x41 && data[1] == 0x54 && data[2] == 0x0D && data[3] == 0x0A) {
        return;
    }

    if (mitm_log_level >= 3) {
        Serial.printf("%s [%d]: ", prefix, length);
        size_t print_len = (length > 32) ? 32 : length;
        for (size_t i = 0; i < print_len; i++) {
            Serial.printf("%02X ", data[i]);
        }
        if (length > 32) {
            Serial.print("... ");
        }
        Serial.println();
    }
    
    // HACK: Decode BMS protocols for readability if log level is 1 or 2
    if (mitmSniffer.targetType == TargetBmsType::DALY && length >= 8) {
        uint8_t addr = data[0];
        uint8_t func = data[1];
        bool isApp = (prefix[0] == 'A'); // "APP -> BMS"
        
        if (addr == 0xD2 || addr == 0x81 || addr == 0x51 || addr == 0xA5) {
            if (isApp) {
                if (func == 0x03 && length == 8) {
                    if (mitm_log_level >= 2) {
                        uint16_t reg = (data[2] << 8) | data[3];
                        uint16_t count = (data[4] << 8) | data[5];
                        Serial.printf("      [DALY Modbus] READ %d registers starting at 0x%04X\n", count, reg);
                    }
                } else if (func == 0x06 && length == 8) {
                    uint16_t reg = (data[2] << 8) | data[3];
                    uint16_t val = (data[4] << 8) | data[5];
                    if (mitm_log_level >= 2 || reg != 0x0174) {
                        Serial.printf("      [DALY Modbus] WRITE 0x%04X to register 0x%04X\n", val, reg);
                    }
                } else if (func == 0x10 && length >= 13) {
                    uint16_t reg = (data[2] << 8) | data[3];
                    uint16_t count = (data[4] << 8) | data[5];
                    if (mitm_log_level >= 2 || reg != 0x0123) {
                        Serial.printf("      [DALY Modbus] WRITE MULTIPLE: %d registers starting at 0x%04X\n", count, reg);
                    }
                }
            } else {
                if (func == 0x03 && length > 5) {
                    if (mitm_log_level >= 2) {
                        uint8_t bytes = data[2];
                        Serial.printf("      [DALY Modbus] READ RESPONSE: %d bytes\n", bytes);
                    }
                } else if (func == 0x06 && length == 8) {
                    uint16_t reg = (data[2] << 8) | data[3];
                    uint16_t val = (data[4] << 8) | data[5];
                    if (mitm_log_level >= 2 || reg != 0x0174) {
                        Serial.printf("      [DALY Modbus] WRITE RESPONSE: 0x%04X saved at 0x%04X\n", val, reg);
                    }
                }
            }
        }
    } else if (mitmSniffer.targetType == TargetBmsType::JBD && length >= 4) {
        if (data[0] == 0xDD) {
            uint8_t action = data[1]; // 0xA5 Read, 0x5A Write, 0x03/0x04 Response
            uint8_t reg = data[2];
            bool isApp = (prefix[0] == 'A');
            
            if (isApp) {
                if (action == 0xA5) {
                    if (mitm_log_level >= 2) Serial.printf("      [JBD] READ register 0x%02X\n", reg);
                } else if (action == 0x5A && length >= 5) {
                    uint8_t len = data[3];
                    Serial.printf("      [JBD] WRITE register 0x%02X (Length: %d bytes)\n", reg, len);
                }
            } else {
                if (mitm_log_level >= 2) {
                    uint8_t status = data[2];
                    uint8_t len = data[3];
                    if (action == 0x03 || action == 0x04 || action == 0x05) {
                        Serial.printf("      [JBD] RESPONSE to register 0x%02X (Status: 0x%02X, Length: %d)\n", action, status, len);
                    } else {
                        Serial.printf("      [JBD] RESPONSE (Register/Action: 0x%02X, Status: 0x%02X, Length: %d)\n", action, status, len);
                    }
                }
            }
        }
    } else if (mitmSniffer.targetType == TargetBmsType::JK && length >= 5) {
        bool isApp = (prefix[0] == 'A');
        if (isApp && data[0] == 0xAA && data[1] == 0x55 && data[2] == 0x90 && data[3] == 0xEB) {
            uint8_t cmd = data[4];
            if (cmd != 0x97 || mitm_log_level >= 2) {
                if (length >= 10 && cmd != 0x97 && cmd != 0x96 && cmd != 0xA1) {
                    uint32_t val = data[6] | (data[7] << 8) | (data[8] << 16) | (data[9] << 24);
                    Serial.printf("      [JK] WRITE SETTING (0x%02X - %s) | Value: %u (0x%08X)\n", cmd, getJkRegisterName(cmd), val, val);
                } else {
                    Serial.printf("      [JK] COMMAND 0x%02X\n", cmd);
                }
            }
        } else if (!isApp && data[0] == 0xAA && data[1] == 0x55 && data[2] == 0x90 && data[3] == 0xEB) {
            uint8_t cmd = data[4];
            if (mitm_log_level >= 2) Serial.printf("      [JK] ACK/CMD 0x%02X\n", cmd);
        } else if (!isApp) {
            // Check for JK Header
            if (length >= 4 && data[0] == 0x55 && data[1] == 0xAA && data[2] == 0xEB && data[3] == 0x90) {
                mitmSniffer.jk_rx_buffer.clear();
            }
            
            // Append to buffer if we are currently receiving a frame
            if (!mitmSniffer.jk_rx_buffer.empty() || (length >= 4 && data[0] == 0x55 && data[1] == 0xAA && data[2] == 0xEB && data[3] == 0x90)) {
                mitmSniffer.jk_rx_buffer.insert(mitmSniffer.jk_rx_buffer.end(), data, data + length);
                
                // If we reached the full 300 bytes frame
                if (mitmSniffer.jk_rx_buffer.size() == 300) {
                    uint16_t sum = 0;
                    for(int i = 0; i < 299; i++) {
                        sum += mitmSniffer.jk_rx_buffer[i];
                    }
                    if ((sum & 0xFF) == mitmSniffer.jk_rx_buffer[299]) {
                        uint8_t record_type = mitmSniffer.jk_rx_buffer[4];
                        uint8_t frame_ctr = mitmSniffer.jk_rx_buffer[5];
                        if (mitm_log_level >= 2 || (record_type != 0x02)) {
                            Serial.printf("      [JK] RECORD 0x%02X (Frame: %d)\n", record_type, frame_ctr);
                        }
                        if (record_type == 0x02 && mitm_log_level >= 1) {
                            mitmSniffer.decodeJkTelemetry(mitmSniffer.jk_rx_buffer.data());
                        }
                    } else {
                        Serial.println("      [JK] CRC ERROR in 300-byte frame!");
                    }
                    mitmSniffer.jk_rx_buffer.clear();
                } else if (mitmSniffer.jk_rx_buffer.size() > 300) {
                    mitmSniffer.jk_rx_buffer.clear();
                }
            }
        }
    } else if (mitmSniffer.targetType == TargetBmsType::ANT && length > 0) {
        bool isApp = (prefix[0] == 'A');
        if (isApp) {
            if (data[0] == 0xDB) {
                if (mitm_log_level >= 2) Serial.println("      [ANT] READ ALL DATA (0xDB)");
            } else if (data[0] == 0x5A && length >= 4) {
                Serial.printf("      [ANT] COMMAND (5A 5A ... Cmd: 0x%02X)\n", data[3]);
            }
        }
    }
}

void MitmSniffer::decodeJkTelemetry(const uint8_t* buffer) {
    Serial.println("\n============= JK BMS LIVE STATUS =============");
    
    // Voltages
    uint32_t pack_volt_mv = buffer[118] | (buffer[119]<<8) | (buffer[120]<<16) | (buffer[121]<<24);
    int32_t pack_curr_ma = buffer[126] | (buffer[127]<<8) | (buffer[128]<<16) | (buffer[129]<<24);
    Serial.printf("Voltage:      %.2f V\n", pack_volt_mv / 1000.0);
    Serial.printf("Current:      %.2f A\n", pack_curr_ma / 1000.0);
    Serial.printf("Power:        %.0f W\n", (pack_volt_mv / 1000.0) * (pack_curr_ma / 1000.0));
    
    // Capacity
    uint32_t cap_rem_mah = buffer[142] | (buffer[143]<<8) | (buffer[144]<<16) | (buffer[145]<<24);
    uint32_t cap_nom_mah = buffer[146] | (buffer[147]<<8) | (buffer[148]<<16) | (buffer[149]<<24);
    uint8_t soc = buffer[141];
    Serial.printf("SOC:          %d %%\n", soc);
    Serial.printf("Remaining:    %.1f Ah / %.1f Ah\n", cap_rem_mah / 1000.0, cap_nom_mah / 1000.0);
    
    // Cells
    uint16_t avg_cell = buffer[58] | (buffer[59]<<8);
    uint16_t delta_cell = buffer[60] | (buffer[61]<<8);
    Serial.printf("Cell Avg:     %.3f V\n", avg_cell / 1000.0);
    Serial.printf("Cell Delta:   %.3f V (Max: C%d, Min: C%d)\n", delta_cell / 1000.0, buffer[62], buffer[63]);
    
    // Temps
    uint16_t t1 = buffer[130] | (buffer[131]<<8);
    uint16_t t2 = buffer[132] | (buffer[133]<<8);
    uint16_t mos_t = buffer[134] | (buffer[135]<<8);
    Serial.printf("Temps (C):    T1=%.1f, T2=%.1f, MOS=%.1f\n", t1/10.0, t2/10.0, mos_t/10.0);
    
    // Status
    uint8_t bal_status = buffer[140];
    const char* bal_str = (bal_status == 1) ? "Charging" : ((bal_status == 2) ? "Discharging" : "Off");
    uint8_t chg_mos = buffer[166];
    uint8_t dsg_mos = buffer[167];
    Serial.printf("MOS Status:   CHG=%s, DSG=%s, BAL=%s\n", chg_mos ? "ON" : "OFF", dsg_mos ? "ON" : "OFF", bal_str);
    
    uint16_t alarms = buffer[136] | (buffer[137]<<8);
    if (alarms > 0) {
        Serial.printf("ALARMS:       0x%04X\n", alarms);
    }
    
    // Optionally list all cell voltages
    if (mitm_log_level >= 2) {
        Serial.println("--- Cell Voltages ---");
        for (int i = 0; i < 24; i++) {
            uint16_t v = buffer[6 + i*2] | (buffer[7 + i*2] << 8);
            if (v > 0) {
                Serial.printf("  C%02d: %.3f V\n", i+1, v / 1000.0);
            }
        }
    }
    
    Serial.println("==============================================");
}
