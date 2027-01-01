#include "mitm_sniffer.h"
#include "mode_manager.h"
#include "led_indicator.h"
#include <esp_mac.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <utility>

uint8_t mitm_log_level = 1;

MitmSniffer* g_mitmSniffer = nullptr;

static const char* target_to_slug(TargetBmsType t) {
    switch (t) {
        case TargetBmsType::JBD:  return "jbd";
        case TargetBmsType::ANT:  return "ant";
        case TargetBmsType::JK:   return "jk";
        case TargetBmsType::DALY: return "daly";
        default:                  return "none";
    }
}

static const char* state_to_slug(MitmState s) {
    switch (s) {
        case MitmState::MENU:          return "menu";
        case MitmState::SCANNING:      return "scanning";
        case MitmState::SELECT_DEVICE: return "select";
        case MitmState::CONNECTING:    return "connecting";
        case MitmState::PROXYING:      return "proxying";
        default:                       return "menu";
    }
}

static void print_json_escaped(const char* s) {
    if (!s) return;
    while (*s) {
        unsigned char c = static_cast<unsigned char>(*s++);
        if (c == '"' || c == '\\') {
            Serial.write('\\');
            Serial.write(c);
        } else if (c >= 0x20 && c < 0x7F) {
            Serial.write(c);
        }
    }
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static size_t parse_hex_bytes(const char* s, uint8_t* out, size_t max_out, bool& ok_out) {
    ok_out = false;
    if (!s || !out || max_out == 0) return 0;
    size_t count = 0;
    int hi = -1;
    while (*s) {
        char c = *s++;
        if (isspace(static_cast<unsigned char>(c)) || c == ':' || c == '-' || c == ',') {
            continue;
        }
        if (c == '0' && (*s == 'x' || *s == 'X') && hi < 0) {
            s++;
            continue;
        }
        int nib = hex_nibble(c);
        if (nib < 0) {
            ok_out = false;
            return 0;
        }
        if (hi < 0) {
            hi = nib;
        } else {
            if (count >= max_out) {
                ok_out = false;
                return 0;
            }
            out[count++] = static_cast<uint8_t>((hi << 4) | nib);
            hi = -1;
        }
    }
    if (hi >= 0 || count == 0) {
        ok_out = false;
        return 0;
    }
    ok_out = true;
    return count;
}

MitmSniffer::MitmSniffer() {
    currentState = MitmState::MENU;
    targetType = TargetBmsType::NONE;
    pBLEScan = nullptr;
    pClient = nullptr;
    pServer = nullptr;
    serial_rx_buf[0] = '\0';
    serial_rx_idx = 0;
    pkt_seq = 0;
    charMap.clear();
    remoteToLocalMap.clear();
}

void MitmSniffer::init() {
    jk_rx_buffer.reserve(320);
    printMenu();
}

void MitmSniffer::update(uint32_t delta_ms) {
    (void)delta_ms;
    if (Serial.available() > 0) {
        processSerialInput();
    }

    const bool bms_connected = (pClient != nullptr && pClient->isConnected());
    const bool app_connected = (pServer != nullptr && pServer->getConnectedCount() > 0);
    statusLed.setState((bms_connected || app_connected) ? LED_STATE_CONNECTED : LED_STATE_ADV);

    // Process TX Queue to connected Smartphone App with 5ms pacing
    if (currentState == MitmState::PROXYING && app_connected) {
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
    } else if (currentState == MitmState::PROXYING && !app_connected) {
        std::lock_guard<std::mutex> lock(tx_mutex);
        tx_queue.clear();
    }
}

void MitmSniffer::emitStateJson(const char* event) const {
    const int bms_conn = (pClient != nullptr && pClient->isConnected()) ? 1 : 0;
    const int app_conn = (pServer != nullptr && pServer->getConnectedCount() > 0) ? 1 : 0;
    Serial.print("MITM_STATE:{\"state\":\"");
    Serial.print(state_to_slug(currentState));
    Serial.print("\",\"target\":\"");
    Serial.print(target_to_slug(targetType));
    Serial.printf("\",\"bms_conn\":%d,\"app_conn\":%d,\"jk_hack\":%d,\"log\":%u,\"api\":%d,\"seq\":%lu,\"heap\":%u",
                  bms_conn, app_conn, jk_auth_hack ? 1 : 0,
                  (unsigned)mitm_log_level, g_api_mode ? 1 : 0,
                  (unsigned long)pkt_seq, (unsigned)ESP.getFreeHeap());
    if (event && event[0]) {
        Serial.print(",\"event\":\"");
        print_json_escaped(event);
        Serial.print("\"");
    }
    Serial.println("}");
}

void MitmSniffer::emitScanJson() const {
    Serial.printf("MITM_SCAN:{\"target\":\"%s\",\"count\":%u,\"devices\":[",
                  target_to_slug(targetType), (unsigned)scannedDevices.size());
    for (size_t i = 0; i < scannedDevices.size(); i++) {
        if (i > 0) Serial.write(',');
        Serial.printf("{\"idx\":%u,\"name\":\"", (unsigned)i);
        print_json_escaped(scannedDevices[i].name.c_str());
        Serial.printf("\",\"mac\":\"%s\",\"rssi\":%d}",
                      scannedDevices[i].address.toString().c_str(),
                      scannedDevices[i].rssi);
    }
    Serial.println("]}");
}

void MitmSniffer::emitPacketEvent(const char* dir, const char* human_prefix,
                                  const char* uuid_str, const uint8_t* data, size_t length) {
    if (!data || length == 0) return;

    // Suppress JK BMS 'AT\r\n' UART module pings unless verbose log 3 is active
    if (mitm_log_level < 3 && length == 4 &&
        data[0] == 0x41 && data[1] == 0x54 && data[2] == 0x0D && data[3] == 0x0A) {
        return;
    }

    uint32_t seq = ++mitmSniffer.pkt_seq;
    statusLed.triggerActivity(0xFFFF00, 35); // Short yellow BLE activity flash

    if (g_api_mode) {
        Serial.printf("MITM_EVT:{\"seq\":%lu,\"ts\":%lu,\"dir\":\"%s\",\"target\":\"%s\",\"uuid\":\"%s\",\"len\":%u,\"hex\":\"",
                      (unsigned long)seq,
                      (unsigned long)millis(),
                      dir ? dir : "unk",
                      target_to_slug(mitmSniffer.targetType),
                      (uuid_str && uuid_str[0]) ? uuid_str : "",
                      (unsigned)length);
        char chunk[65];
        static const char kHex[] = "0123456789ABCDEF";
        size_t pos = 0;
        for (size_t i = 0; i < length; i++) {
            chunk[pos++] = kHex[(data[i] >> 4) & 0x0F];
            chunk[pos++] = kHex[data[i] & 0x0F];
            if (pos >= 64) {
                chunk[pos] = '\0';
                Serial.print(chunk);
                pos = 0;
            }
        }
        if (pos > 0) {
            chunk[pos] = '\0';
            Serial.print(chunk);
        }
        Serial.println("\"}");
    } else if (human_prefix) {
        printHex(human_prefix, data, length);
    }
}

void MitmSniffer::printMenu() {
    currentState = MitmState::MENU;
    if (g_api_mode) {
        emitStateJson("menu");
        return;
    }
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
    Serial.println("mitm <scan|connect|disconnect|inject|jkhack|status>: Direct API CLI");
    Serial.println("api <on|off>: Toggle NDJSON machine output");
    Serial.println("mode <jbd|ant|jk|daly>: Switch to BMS Simulator");
    Serial.println("reboot: Restart proxy");
    Serial.println("==================================");
    Serial.print("Choice: ");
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

bool MitmSniffer::parseTargetType(const char* tok, TargetBmsType& out_type) const {
    if (!tok || !tok[0]) return false;
    if (strcasecmp(tok, "jbd") == 0 || strcmp(tok, "1") == 0) {
        out_type = TargetBmsType::JBD;
        return true;
    }
    if (strcasecmp(tok, "ant") == 0 || strcmp(tok, "2") == 0) {
        out_type = TargetBmsType::ANT;
        return true;
    }
    if (strcasecmp(tok, "jk") == 0 || strcmp(tok, "3") == 0) {
        out_type = TargetBmsType::JK;
        return true;
    }
    if (strcasecmp(tok, "daly") == 0 || strcmp(tok, "4") == 0) {
        out_type = TargetBmsType::DALY;
        return true;
    }
    return false;
}

bool MitmSniffer::injectPacket(uint16_t target_char_uuid, bool force_with_response, bool to_bms, const uint8_t* data, size_t len) {
    if (!data || len == 0) return false;

    if (to_bms) {
        if (pClient == nullptr || !pClient->isConnected()) {
            if (g_api_mode) Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"bms_not_connected\"}");
            else Serial.println("[MITM] Cannot inject to BMS: physical BMS not connected.");
            return false;
        }
        NimBLERemoteCharacteristic* pRemote = nullptr;
        NimBLEUUID wantUuid = target_char_uuid ? NimBLEUUID(target_char_uuid) : targetWriteUUID;
        for (const auto& kv : charMap) {
            if (kv.second && kv.second->getUUID().equals(wantUuid) &&
                (kv.second->canWriteNoResponse() || kv.second->canWrite())) {
                pRemote = kv.second;
                break;
            }
        }
        if (!pRemote) {
            for (const auto& kv : charMap) {
                if (kv.second && (kv.second->canWriteNoResponse() || kv.second->canWrite())) {
                    pRemote = kv.second;
                    break;
                }
            }
        }
        if (!pRemote) {
            if (g_api_mode) Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"no_writable_char\"}");
            else Serial.println("[MITM] No writable remote characteristic mapped.");
            return false;
        }

        bool response = force_with_response ? true : (!pRemote->canWriteNoResponse() && pRemote->canWrite());
        bool ok = pRemote->writeValue(data, len, response);
        if (!ok) {
            ok = pRemote->writeValue(data, len, !response);
        }
        if (ok) {
            std::string ustr = pRemote->getUUID().toString();
            emitPacketEvent("inj2bms", "INJ -> BMS", ustr.c_str(), data, len);
            if (g_api_mode) {
                Serial.printf("MITM_ACK:{\"ok\":true,\"target\":\"bms\",\"len\":%u}\n", (unsigned)len);
            }
        } else {
            if (g_api_mode) Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"gatt_write_failed\"}");
            else Serial.println("[MITM] GATT write to physical BMS failed.");
        }
        return ok;
    } else {
        if (pServer == nullptr || pServer->getConnectedCount() == 0) {
            if (g_api_mode) Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"app_not_connected\"}");
            else Serial.println("[MITM] Cannot inject to App: no BLE client connected.");
            return false;
        }
        NimBLEService* pLocalSvc = pServer->getServiceByUUID(targetServiceUUID);
        NimBLECharacteristic* pNotifyChar = pLocalSvc ? pLocalSvc->getCharacteristic(targetNotifyUUID) : nullptr;
        if (!pNotifyChar) {
            if (g_api_mode) Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"no_notify_char\"}");
            else Serial.println("[MITM] Local notify characteristic not available.");
            return false;
        }
        {
            std::lock_guard<std::mutex> lock(tx_mutex);
            if (tx_queue.size() >= MITM_MAX_TX_QUEUE) {
                if (g_api_mode) Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"tx_queue_full\"}");
                return false;
            }
            ProxyTxPacket pkt;
            pkt.pChar = pNotifyChar;
            pkt.data.assign(data, data + len);
            tx_queue.push_back(std::move(pkt));
        }
        std::string ustr = pNotifyChar->getUUID().toString();
        emitPacketEvent("inj2app", "INJ -> APP", ustr.c_str(), data, len);
        if (g_api_mode) {
            Serial.printf("MITM_ACK:{\"ok\":true,\"target\":\"app\",\"len\":%u}\n", (unsigned)len);
        }
        return true;
    }
}

bool MitmSniffer::handleMitmApiCommand(const char* line) {
    if (strncasecmp(line, "mitm", 4) != 0 ||
        (line[4] != '\0' && !isspace(static_cast<unsigned char>(line[4])))) {
        return false;
    }

    const char* p = line + 4;
    while (*p && isspace(static_cast<unsigned char>(*p))) p++;
    if (*p == '\0' || strcasecmp(p, "status") == 0) {
        emitStateJson();
        return true;
    }

    // Copy subcommand token
    char sub[24];
    size_t si = 0;
    while (*p && !isspace(static_cast<unsigned char>(*p)) && si < sizeof(sub) - 1) {
        sub[si++] = *p++;
    }
    sub[si] = '\0';
    while (*p && isspace(static_cast<unsigned char>(*p))) p++;

    if (strcasecmp(sub, "scan") == 0) {
        char tbuf[16] = {0};
        size_t ti = 0;
        while (*p && !isspace(static_cast<unsigned char>(*p)) && ti < sizeof(tbuf) - 1) {
            tbuf[ti++] = *p++;
        }
        tbuf[ti] = '\0';
        while (*p && isspace(static_cast<unsigned char>(*p))) p++;

        TargetBmsType newType = targetType;
        if (tbuf[0] != '\0') {
            if (!parseTargetType(tbuf, newType)) {
                Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"invalid_target\",\"hint\":\"jbd|ant|jk|daly\"}");
                return true;
            }
        } else if (newType == TargetBmsType::NONE) {
            Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"target_required\",\"hint\":\"mitm scan <jbd|ant|jk|daly> [sec]\"}");
            return true;
        }

        uint32_t dur = 5;
        if (*p) {
            long d = strtol(p, nullptr, 10);
            if (d >= 1 && d <= 15) dur = static_cast<uint32_t>(d);
        }

        disconnectTarget(false);
        targetType = newType;
        setTargetUUIDs();
        startScanning(dur);
        return true;
    }

    if (strcasecmp(sub, "connect") == 0) {
        if (!*p) {
            Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"missing_target\",\"hint\":\"mitm connect <idx|MAC>\"}");
            return true;
        }
        if (targetType == TargetBmsType::NONE) {
            Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"select_type_first\",\"hint\":\"mitm scan <jbd|ant|jk|daly>\"}");
            return true;
        }
        if (pServer == nullptr) {
            setupProxyServer();
            pClient = NimBLEDevice::createClient();
            pClient->setClientCallbacks(this);
        } else if (pClient && pClient->isConnected()) {
            disconnectTarget(false);
        }

        char arg[32] = {0};
        size_t ai = 0;
        while (*p && !isspace(static_cast<unsigned char>(*p)) && ai < sizeof(arg) - 1) {
            arg[ai++] = *p++;
        }
        arg[ai] = '\0';

        // Check if integer index into scannedDevices
        char* endptr = nullptr;
        long idx = strtol(arg, &endptr, 10);
        if (endptr != arg && *endptr == '\0') {
            if (idx < 0 || static_cast<size_t>(idx) >= scannedDevices.size()) {
                Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"index_out_of_range\"}");
                return true;
            }
            connectToTarget(scannedDevices[static_cast<size_t>(idx)].address);
            return true;
        }

        // Otherwise treat as MAC address; prefer matching entry in scannedDevices to preserve BLE random/public address type
        std::string mac_lc(arg);
        for (char& ch : mac_lc) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
        for (const auto& d : scannedDevices) {
            if (d.address.toString() == mac_lc) {
                connectToTarget(d.address);
                return true;
            }
        }
        if (strlen(arg) == 17 && arg[2] == ':' && arg[5] == ':') {
            connectToTarget(NimBLEAddress(mac_lc, BLE_ADDR_PUBLIC));
        } else {
            Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"invalid_mac_or_index\"}");
        }
        return true;
    }

    if (strcasecmp(sub, "disconnect") == 0 || strcasecmp(sub, "stop") == 0) {
        disconnectTarget(false);
        if (g_api_mode) {
            emitStateJson("disconnected");
        } else {
            Serial.println("[MITM] Disconnected from target.");
        }
        return true;
    }

    if (strcasecmp(sub, "jkhack") == 0) {
        if (!*p || strcasecmp(p, "toggle") == 0) {
            jk_auth_hack = !jk_auth_hack;
        } else if (strcasecmp(p, "on") == 0 || strcmp(p, "1") == 0) {
            jk_auth_hack = true;
        } else if (strcasecmp(p, "off") == 0 || strcmp(p, "0") == 0) {
            jk_auth_hack = false;
        } else {
            Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"usage: mitm jkhack <on|off|toggle>\"}");
            return true;
        }
        if (g_api_mode) {
            Serial.printf("MITM_ACK:{\"ok\":true,\"cmd\":\"jkhack\",\"jk_hack\":%d}\n", jk_auth_hack ? 1 : 0);
        } else {
            Serial.printf("JK Auth Hack is now %s\n", jk_auth_hack ? "ON" : "OFF");
        }
        return true;
    }

    if (strcasecmp(sub, "inject") == 0) {
        char dir_tok[12] = {0};
        size_t di = 0;
        while (*p && !isspace(static_cast<unsigned char>(*p)) && di < sizeof(dir_tok) - 1) {
            dir_tok[di++] = *p++;
        }
        dir_tok[di] = '\0';
        while (*p && isspace(static_cast<unsigned char>(*p))) p++;

        bool to_bms = false;
        uint16_t override_uuid = 0;
        bool force_rsp = false;
        if (strcasecmp(dir_tok, "bms") == 0) {
            to_bms = true;
        } else if (strcasecmp(dir_tok, "bmsw") == 0) {
            to_bms = true;
            force_rsp = true;
        } else if (strcasecmp(dir_tok, "bms2") == 0) {
            to_bms = true;
            override_uuid = 0xFFE2;
            force_rsp = true;
        } else if (strcasecmp(dir_tok, "bms3") == 0) {
            to_bms = true;
            override_uuid = 0xFFE3;
            force_rsp = true;
        } else if (strcasecmp(dir_tok, "app") == 0) {
            to_bms = false;
        } else {
            Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"usage: mitm inject <bms|bmsw|bms2|bms3|app> <hex>\"}");
            return true;
        }

        uint8_t payload[310];
        bool hex_ok = false;
        size_t plen = parse_hex_bytes(p, payload, sizeof(payload), hex_ok);
        if (!hex_ok || plen == 0) {
            Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"invalid_hex_payload\"}");
            return true;
        }
        injectPacket(override_uuid, force_rsp, to_bms, payload, plen);
        return true;
    }

    Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"unknown_mitm_subcommand\"}");
    return true;
}

void MitmSniffer::handleInput(const char* raw_line) {
    if (!raw_line) return;
    while (*raw_line && isspace(static_cast<unsigned char>(*raw_line))) {
        raw_line++;
    }
    char line[680];
    strncpy(line, raw_line, sizeof(line) - 1);
    line[sizeof(line) - 1] = '\0';
    size_t len = strlen(line);
    while (len > 0 && isspace(static_cast<unsigned char>(line[len - 1]))) {
        line[--len] = '\0';
    }
    if (len == 0) return;

    // Global silent fast-path: 'json' works in ALL states with zero echo
    if (strcasecmp(line, "json") == 0) {
        const int bms_conn = (pClient != nullptr && pClient->isConnected()) ? 1 : 0;
        const int app_conn = (pServer != nullptr && pServer->getConnectedCount() > 0) ? 1 : 0;
        Serial.printf("JSON:{\"bms\":\"mitm\",\"state\":%d,\"state_name\":\"%s\",\"target\":\"%s\",\"bms_conn\":%d,\"app_conn\":%d,\"log\":%u,\"jk_hack\":%d,\"api\":%d,\"seq\":%lu,\"heap\":%u}\n",
                      (int)currentState,
                      state_to_slug(currentState),
                      target_to_slug(targetType),
                      bms_conn,
                      app_conn,
                      (unsigned)mitm_log_level,
                      jk_auth_hack ? 1 : 0,
                      g_api_mode ? 1 : 0,
                      (unsigned long)pkt_seq,
                      (unsigned)ESP.getFreeHeap());
        return;
    }

    if (strncasecmp(line, "log ", 4) == 0) {
        int lvl = atoi(line + 4);
        if (lvl < 0) lvl = 0;
        else if (lvl > 3) lvl = 3;
        mitm_log_level = static_cast<uint8_t>(lvl);
        if (g_api_mode) {
            Serial.printf("MITM_ACK:{\"ok\":true,\"cmd\":\"log\",\"log\":%u}\n", (unsigned)mitm_log_level);
        } else {
            Serial.printf("Log level set to %u\n", (unsigned)mitm_log_level);
        }
        return;
    }

    if (strcasecmp(line, "reboot") == 0) {
        ESP.restart();
        return;
    }

    // Global commands: 'api <on|off>', 'mode <...>', 'heap', 'sim reset all'
    if (mode_handle_global_cli(line)) {
        return;
    }

    // Stateless 'mitm ...' commands work in EVERY state (MENU, SELECT_DEVICE, PROXYING)
    if (handleMitmApiCommand(line)) {
        return;
    }

    // Toggle JK auth hack ('j') works in EVERY state too
    if (strcasecmp(line, "j") == 0) {
        jk_auth_hack = !jk_auth_hack;
        if (g_api_mode) {
            Serial.printf("MITM_ACK:{\"ok\":true,\"cmd\":\"jkhack\",\"jk_hack\":%d}\n", jk_auth_hack ? 1 : 0);
        } else {
            Serial.printf("JK Auth Hack is now %s\n", jk_auth_hack ? "ON" : "OFF");
        }
        return;
    }

    if (strcasecmp(line, "help") == 0 || strcasecmp(line, "h") == 0 || strcmp(line, "?") == 0) {
        if (g_api_mode) {
            mode_set_api_mode(false, false); // Typing 'help' in a human terminal exits API mode automatically
        }
        printMenu();
        return;
    }

    if (currentState == MitmState::MENU) {
        if (!g_api_mode) Serial.println(line);
        TargetBmsType chosen = TargetBmsType::NONE;
        if (!parseTargetType(line, chosen)) {
            if (!g_api_mode) Serial.println("Invalid choice. Type 'help' for menu.");
            else Serial.println("MITM_ACK:{\"ok\":false,\"err\":\"invalid_choice\"}");
            return;
        }
        targetType = chosen;
        if (!g_api_mode) {
            Serial.printf("Selected %s\n",
                          targetType == TargetBmsType::JBD  ? "JBD" :
                          targetType == TargetBmsType::ANT  ? "ANT" :
                          targetType == TargetBmsType::JK   ? "JK"  : "Daly");
        }
        setTargetUUIDs();
        startScanning(5);
    } else if (currentState == MitmState::SELECT_DEVICE || currentState == MitmState::PROXYING) {
        if (!g_api_mode) Serial.println(line);
        if (strcasecmp(line, "r") == 0) {
            disconnectTarget(false);
            startScanning(5);
            return;
        }
        if (currentState == MitmState::SELECT_DEVICE) {
            char* endptr = nullptr;
            long choice = strtol(line, &endptr, 10);
            if (endptr != line && *endptr == '\0' && choice >= 0 && static_cast<size_t>(choice) < scannedDevices.size()) {
                connectToTarget(scannedDevices[static_cast<size_t>(choice)].address);
            } else if (!g_api_mode) {
                Serial.println("Invalid choice. Select from list or 'r' to rescan.");
            }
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

void MitmSniffer::disconnectTarget(bool back_to_menu) {
    if (NimBLEDevice::getInitialized()) {
        NimBLEAdvertising* pAdv = NimBLEDevice::getAdvertising();
        if (pAdv && pAdv->isAdvertising()) {
            pAdv->stop();
        }
    }
    if (pClient != nullptr && pClient->isConnected()) {
        pClient->disconnect();
    }
    charMap.clear();
    remoteToLocalMap.clear();
    jk_rx_buffer.clear();
    {
        std::lock_guard<std::mutex> lock(tx_mutex);
        tx_queue.clear();
    }
    currentState = back_to_menu ? MitmState::MENU :
                   (scannedDevices.empty() ? MitmState::MENU : MitmState::SELECT_DEVICE);
}

void MitmSniffer::startScanning(uint32_t duration_sec) {
    if (pServer == nullptr) {
        setupProxyServer();
        pClient = NimBLEDevice::createClient();
        pClient->setClientCallbacks(this);
    }

    currentState = MitmState::SCANNING;
    scannedDevices.clear();

    if (!g_api_mode) {
        Serial.printf("Scanning for %lu seconds...\n", (unsigned long)duration_sec);
    } else {
        emitStateJson("scan_start");
    }

    pBLEScan = NimBLEDevice::getScan();
    pBLEScan->setAdvertisedDeviceCallbacks(this);
    pBLEScan->setActiveScan(true);
    pBLEScan->setInterval(100);
    pBLEScan->setWindow(99);

    pBLEScan->start(duration_sec, false);
    pBLEScan->clearResults();

    currentState = MitmState::SELECT_DEVICE;

    if (g_api_mode) {
        emitScanJson();
    } else {
        Serial.println("\nScan complete. Found devices:");
        if (scannedDevices.empty()) {
            Serial.println("No devices found. Press 'r' to rescan.");
        } else {
            for (size_t i = 0; i < scannedDevices.size(); i++) {
                Serial.printf("[%u] %s (%s) - RSSI: %d\n",
                              (unsigned)i,
                              scannedDevices[i].name.c_str(),
                              scannedDevices[i].address.toString().c_str(),
                              scannedDevices[i].rssi);
            }
            Serial.println("Enter number to connect, or 'r' to rescan:");
        }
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

bool MitmSniffer::connectToTarget(NimBLEAddress address) {
    currentState = MitmState::CONNECTING;
    if (!g_api_mode) {
        Serial.printf("Connecting to %s...\n", address.toString().c_str());
    }

    // Only JK requires MTU 517; some Daly/legacy BLE modules disconnect on >255 MTU requests
    NimBLEDevice::setMTU(targetType == TargetBmsType::JK ? 517 : 255);
    if (pClient->connect(address)) {
        if (!g_api_mode) {
            Serial.printf("Connected to physical BMS! (MTU: %u)\n", pClient->getMTU());
            Serial.println("--- Mapping Physical BMS GATT Table ---");
        }
        charMap.clear();
        remoteToLocalMap.clear();

        int lastSvcCount = -1;
        for (int attempt = 0; attempt < 4 && charMap.empty(); attempt++) {
            if (attempt > 0) {
                delay(350);
            }
            std::vector<NimBLERemoteService*>* pServices = pClient->getServices(true);
            lastSvcCount = (pServices != nullptr) ? (int)pServices->size() : -1;
            if (pServices != nullptr) {
                for (auto pSvc : *pServices) {
                    NimBLEUUID svcUUID = pSvc->getUUID();
                    // Strictly map the active targetType's primary service UUID
                    if (!svcUUID.equals(targetServiceUUID)) {
                        continue;
                    }
                    NimBLEService* pLocalSvc = pServer->getServiceByUUID(svcUUID);
                    if (pLocalSvc != nullptr) {
                        if (!g_api_mode) {
                            Serial.printf("Found Matching Service: %s\n", svcUUID.toString().c_str());
                        }
                        std::vector<NimBLERemoteCharacteristic*>* pChars = pSvc->getCharacteristics(true);
                        if (pChars != nullptr) {
                            for (auto pRemoteChar : *pChars) {
                                NimBLECharacteristic* pLocalChar = pLocalSvc->getCharacteristic(pRemoteChar->getUUID());
                                if (pLocalChar != nullptr) {
                                    charMap[pLocalChar] = pRemoteChar;
                                    remoteToLocalMap[pRemoteChar] = pLocalChar;

                                    if (!g_api_mode) {
                                        Serial.printf("  Mapped Characteristic: %s (R:%d W:%d WNR:%d N:%d I:%d)\n",
                                                      pRemoteChar->getUUID().toString().c_str(),
                                                      pRemoteChar->canRead() ? 1 : 0,
                                                      pRemoteChar->canWrite() ? 1 : 0,
                                                      pRemoteChar->canWriteNoResponse() ? 1 : 0,
                                                      pRemoteChar->canNotify() ? 1 : 0,
                                                      pRemoteChar->canIndicate() ? 1 : 0);
                                    }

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
                                            if (!g_api_mode) {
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
        }
        if (charMap.empty()) {
            if (!g_api_mode) {
                Serial.printf("[MITM] No matching BMS characteristics mapped (services=%d); disconnecting.\n", lastSvcCount);
            } else {
                Serial.printf("MITM_EVT:{\"evt\":\"gatt_map_empty\",\"services\":%d}\n", lastSvcCount);
            }
            pClient->disconnect();
            currentState = scannedDevices.empty() ? MitmState::MENU : MitmState::SELECT_DEVICE;
            if (g_api_mode) emitStateJson("connect_failed");
            return false;
        }
        if (!g_api_mode) {
            Serial.println("--- Mapping Complete ---");
        }

        NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
        pAdvertising->stop();
        pAdvertising->reset();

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
            uint8_t mac[6];
            esp_read_mac(mac, ESP_MAC_BT);

            std::string mfgData;
            mfgData.reserve(11);
            mfgData += static_cast<char>(0x06);
            mfgData += static_cast<char>(0x01);
            mfgData += static_cast<char>(0x00);
            for (int i = 0; i < 6; i++) {
                mfgData += static_cast<char>(mac[i]);
            }
            mfgData += static_cast<char>(0x44); // 'D'
            mfgData += static_cast<char>(0x4C); // 'L'

            NimBLEDevice::setDeviceName(proxyAdvName);
            pAdvertising->setName(proxyAdvName);
            pAdvertising->setManufacturerData(mfgData);
            pAdvertising->addServiceUUID(targetServiceUUID);
        } else if (targetType == TargetBmsType::JBD) {
            NimBLEDevice::setDeviceName(proxyAdvName);
            pAdvertising->setName(proxyAdvName);
            // Use 16-bit 0xFF00 UUID (matching real JBD hardware) and skip extra mfg/service data so 31B ADV never overflows
            pAdvertising->addServiceUUID(NimBLEUUID((uint16_t)0xFF00));
        } else {
            NimBLEDevice::setDeviceName(proxyAdvName);
            pAdvertising->setName(proxyAdvName);
            if (!originalMfgData.empty()) {
                pAdvertising->setManufacturerData(originalMfgData);
            } else if (targetType == TargetBmsType::JK) {
                std::string jkMfg("\x4A\x4B\x00\x01", 4);
                pAdvertising->setManufacturerData(jkMfg);
            }
            for (const auto& sd : originalServiceData) {
                pAdvertising->setServiceData(sd.first, sd.second);
            }
            pAdvertising->addServiceUUID(targetServiceUUID);
        }

        pAdvertising->setScanResponse(true);
        pAdvertising->start();
        currentState = MitmState::PROXYING;

        if (g_api_mode) {
            emitStateJson("connected");
        } else {
            Serial.printf("Proxy Server is now advertising as '%s' (target '%s'). Waiting for App to connect...\n",
                          proxyAdvName, originalName.c_str());
        }
        return true;
    } else {
        currentState = scannedDevices.empty() ? MitmState::MENU : MitmState::SELECT_DEVICE;
        if (g_api_mode) {
            emitStateJson("connect_failed");
        } else {
            Serial.println("Failed to connect.");
        }
        return false;
    }
}

void MitmSniffer::setupProxyServer() {
    if (!g_api_mode) {
        Serial.println("Initializing BLE Stack...");
    }

    NimBLEDevice::init("MITM-c3");
    NimBLEDevice::setPower(ESP_PWR_LVL_P9);
    NimBLEDevice::setSecurityAuth(false, false, false);
    NimBLEDevice::setMTU(517);

    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(this);

    // Pre-register all 3 BMS GATT service families so target types can be switched live without rebooting:
    // 1. ANT & JK (0xFFE0: 0xFFE1 + 0xFFE2 + 0xFFE3 for newer 3-characteristic JK BMS models)
    {
        NimBLEService* pSvc = pServer->createService(NimBLEUUID((uint16_t)0xFFE0));
        static const uint16_t kFfeChars[3] = {0xFFE1, 0xFFE2, 0xFFE3};
        for (uint16_t cid : kFfeChars) {
            NimBLECharacteristic* pChar = pSvc->createCharacteristic(
                NimBLEUUID(cid),
                NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::NOTIFY);
            pChar->setCallbacks(this);
        }
        pSvc->start();
    }
    // 2. JBD (0xFF00 / 0xFF01 Notify / 0xFF02 Write)
    {
        NimBLEService* pSvc = pServer->createService(NimBLEUUID("0000FF00-0000-1000-8000-00805F9B34FB"));
        pSvc->createCharacteristic(NimBLEUUID("0000FF01-0000-1000-8000-00805F9B34FB"), NIMBLE_PROPERTY::NOTIFY);
        NimBLECharacteristic* pChar = pSvc->createCharacteristic(
            NimBLEUUID("0000FF02-0000-1000-8000-00805F9B34FB"),
            NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE);
        pChar->setCallbacks(this);
        pSvc->start();
    }
    // 3. Daly (0xFFF0 / 0xFFF1 Notify / 0xFFF2 Write)
    {
        NimBLEService* pSvc = pServer->createService(NimBLEUUID("0000FFF0-0000-1000-8000-00805F9B34FB"));
        pSvc->createCharacteristic(NimBLEUUID("0000FFF1-0000-1000-8000-00805F9B34FB"), NIMBLE_PROPERTY::NOTIFY);
        NimBLECharacteristic* pChar = pSvc->createCharacteristic(
            NimBLEUUID("0000FFF2-0000-1000-8000-00805F9B34FB"),
            NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE);
        pChar->setCallbacks(this);
        pSvc->start();
    }

    pServer->start();
}

void MitmSniffer::onConnect(NimBLEClient* pClient) {
    (void)pClient;
}

void MitmSniffer::onDisconnect(NimBLEClient* pClient) {
    (void)pClient;
    if (!g_api_mode) {
        Serial.println("Disconnected from physical BMS.");
    }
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
        if (g_api_mode) {
            emitStateJson("bms_disconnected");
        } else {
            printMenu();
        }
    }
}

void MitmSniffer::onConnect(NimBLEServer* pServer, ble_gap_conn_desc* desc) {
    (void)pServer;
    (void)desc;
    if (g_api_mode) {
        emitStateJson("app_connected");
    } else {
        Serial.println("App connected to Proxy!");
    }
}

void MitmSniffer::onDisconnect(NimBLEServer* pServer) {
    (void)pServer;
    if (g_api_mode) {
        emitStateJson("app_disconnected");
    } else {
        Serial.println("App disconnected from Proxy.");
    }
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
            std::string ustr = pCharacteristic->getUUID().toString();
            emitPacketEvent("bms2app_read", "APP <- BMS (Read)", ustr.c_str(),
                            reinterpret_cast<const uint8_t*>(val.data()), val.length());
        }
    }
}

void MitmSniffer::onWrite(NimBLECharacteristic* pCharacteristic) {
    std::string value = pCharacteristic->getValue();
    if (value.length() > 0) {
        std::string ustr = pCharacteristic->getUUID().toString();
        emitPacketEvent("app2bms", "APP -> BMS", ustr.c_str(),
                        reinterpret_cast<const uint8_t*>(value.data()), value.length());

        // Optional JK App MAC-based 0x97 authentication bypass
        if (mitmSniffer.jk_auth_hack && mitmSniffer.targetType == TargetBmsType::JK && value.length() == 20) {
            if ((uint8_t)value[0] == 0xAA && (uint8_t)value[1] == 0x55 && (uint8_t)value[4] == 0x97) {
                if (!g_api_mode) {
                    Serial.println("Intercepted JK 0x97 command! Replacing encrypted payload with plaintext...");
                }
                static const uint8_t plain_97[20] = {
                    0xAA, 0x55, 0x90, 0xEB, 0x97, 0x00, 0x00, 0x00, 0x00, 0x00,
                    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11
                };
                value.assign(reinterpret_cast<const char*>(plain_97), 20);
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
            if (!pRemoteChar->writeValue(reinterpret_cast<const uint8_t*>(value.data()), value.length(), response)) {
                if (!g_api_mode) Serial.println("Write failed with preferred response type, trying fallback...");
                if (!pRemoteChar->writeValue(reinterpret_cast<const uint8_t*>(value.data()), value.length(), !response)) {
                    if (!g_api_mode) Serial.println("Write failed completely!");
                }
            }
        }
    }
}

void MitmSniffer::onSubscribe(NimBLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc, uint16_t subValue) {
    (void)pCharacteristic;
    (void)desc;
    if (subValue != 0) {
        if (g_api_mode) {
            emitStateJson("app_subscribed");
        } else {
            Serial.println("App subscribed to Proxy notifications.");
        }
    }
}

void MitmSniffer::notifyCallback(NimBLERemoteCharacteristic* pBLERemoteCharacteristic,
                                 uint8_t* pData, size_t length, bool isNotify) {
    (void)isNotify;
    if (!pData || length == 0) return;

    // Always capture & emit BMS -> App notifications (enables Direct AI-to-Physical-BMS Probing without a phone!)
    std::string ustr = pBLERemoteCharacteristic ? pBLERemoteCharacteristic->getUUID().toString() : "";
    emitPacketEvent("bms2app", "BMS -> APP", ustr.c_str(), pData, length);

    // Forward to smartphone app if one is connected
    if (mitmSniffer.pServer != nullptr && mitmSniffer.pServer->getConnectedCount() > 0) {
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
        case 0x01: return "Smart Sleep Volt.";
        case 0x2D: return "SmartSleep";
        case 0x39: return "Smart Sleep Time";
        case 0x02: return "Cell UVP";
        case 0x03: return "Cell UVPR";
        case 0x04: return "Cell OVP";
        case 0x05: return "Cell OVPR";
        case 0x07: return "SOC-100% Volt.";
        case 0x08: return "SOC-0% Volt.";
        case 0x09: return "Cell RCV";
        case 0x0A: return "Cell RFV";
        case 0x0B: return "PwrOff Volt.";
        case 0x06: return "Bal. Delta Volt.";
        case 0x13: return "Max. Bal. Current";
        case 0x1F: return "Balancer Switch";
        case 0x22: return "Bal. Start Volt.";
        case 0x23: return "Con. WireRes. Params";
        case 0x0C: return "Continued ChgCurr.";
        case 0x0D: return "Chg OCP Delay";
        case 0x0E: return "Chg OCPR Time";
        case 0x0F: return "Continued DsgCurr.";
        case 0x10: return "Dsg OCP Delay";
        case 0x11: return "Dsg OCPR Time";
        case 0x33: return "Discharge OCP 2";
        case 0x34: return "Discharge OCP 3";
        case 0x12: return "SCPR Timer";
        case 0x21: return "SCP Delay";
        case 0x14: return "Charge OTP";
        case 0x15: return "Charge OTPR";
        case 0x16: return "Discharge OTP";
        case 0x17: return "Discharge OTPR";
        case 0x18: return "Charge UTP";
        case 0x19: return "Charge UTPR";
        case 0x1A: return "CMOS OTP";
        case 0x1B: return "CMOS OTPR";
        case 0x28: return "Disable Temp-Sensor";
        case 0x1C: return "Cell Count";
        case 0x1D: return "ChgMOS Switch";
        case 0x1E: return "DsgMOS Switch";
        case 0x20: return "Capacity";
        case 0x2B: return "LCD Always On";
        case 0x2E: return "Dis-Limiter";
        case 0x6B: return "Emergency Switch";
        case 0x32: return "Intermittent alarm";
        case 0xA9: return "LCD Buzzer Trigger";
        case 0xAC: return "LCD Buzzer Trigger Val.";
        case 0xAD: return "LCD Buzzer Release Val.";
        case 0xAA: return "DRY1 Trigger";
        case 0xAE: return "DRY1 Trigger Val.";
        case 0xAF: return "DRY1 Release Val.";
        case 0xB5: return "Emerg. Time";
        case 0x24: return "Device Address";
        case 0x2F: return "Timed Stored Data";
        case 0xB2: return "Data Store Period";
        case 0x9F: return "User Data 1";
        case 0xA2: return "User Data 2";
        case 0xA6: return "CAN Protocol No.";
        case 0xA5: return "UART1 Protocol No.";
        case 0xA8: return "UART2 Protocol No.";
        case 0x30: return "Charge Float Mode";
        case 0xB3: return "RCV Time";
        case 0xB4: return "RFV Time";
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

    if (length == 4 && data[0] == 0x41 && data[1] == 0x54 && data[2] == 0x0D && data[3] == 0x0A) {
        return;
    }

    if (mitm_log_level >= 3) {
        Serial.printf("%s [%u]: ", prefix, (unsigned)length);
        size_t print_len = (length > 32) ? 32 : length;
        for (size_t i = 0; i < print_len; i++) {
            Serial.printf("%02X ", data[i]);
        }
        if (length > 32) {
            Serial.print("... ");
        }
        Serial.println();
    }

    if (mitmSniffer.targetType == TargetBmsType::DALY && length >= 8) {
        uint8_t addr = data[0];
        uint8_t func = data[1];
        bool isApp = (prefix[0] == 'A' || prefix[0] == 'I'); // "APP -> BMS" or "INJ -> BMS"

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
            uint8_t action = data[1];
            uint8_t reg = data[2];
            bool isApp = (prefix[0] == 'A' || prefix[0] == 'I');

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
        bool isApp = (prefix[0] == 'A' || prefix[0] == 'I');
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
            if (length >= 4 && data[0] == 0x55 && data[1] == 0xAA && data[2] == 0xEB && data[3] == 0x90) {
                mitmSniffer.jk_rx_buffer.clear();
            }

            if (!mitmSniffer.jk_rx_buffer.empty() || (length >= 4 && data[0] == 0x55 && data[1] == 0xAA && data[2] == 0xEB && data[3] == 0x90)) {
                mitmSniffer.jk_rx_buffer.insert(mitmSniffer.jk_rx_buffer.end(), data, data + length);

                if (mitmSniffer.jk_rx_buffer.size() == 300) {
                    uint16_t sum = 0;
                    for (int i = 0; i < 299; i++) {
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
        bool isApp = (prefix[0] == 'A' || prefix[0] == 'I');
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

    uint32_t pack_volt_mv = buffer[118] | (buffer[119] << 8) | (buffer[120] << 16) | (buffer[121] << 24);
    int32_t pack_curr_ma  = buffer[126] | (buffer[127] << 8) | (buffer[128] << 16) | (buffer[129] << 24);
    Serial.printf("Voltage:      %.2f V\n", pack_volt_mv / 1000.0);
    Serial.printf("Current:      %.2f A\n", pack_curr_ma / 1000.0);
    Serial.printf("Power:        %.0f W\n", (pack_volt_mv / 1000.0) * (pack_curr_ma / 1000.0));

    uint32_t cap_rem_mah = buffer[142] | (buffer[143] << 8) | (buffer[144] << 16) | (buffer[145] << 24);
    uint32_t cap_nom_mah = buffer[146] | (buffer[147] << 8) | (buffer[148] << 16) | (buffer[149] << 24);
    uint8_t soc = buffer[141];
    Serial.printf("SOC:          %d %%\n", soc);
    Serial.printf("Remaining:    %.1f Ah / %.1f Ah\n", cap_rem_mah / 1000.0, cap_nom_mah / 1000.0);

    uint16_t avg_cell = buffer[58] | (buffer[59] << 8);
    uint16_t delta_cell = buffer[60] | (buffer[61] << 8);
    Serial.printf("Cell Avg:     %.3f V\n", avg_cell / 1000.0);
    Serial.printf("Cell Delta:   %.3f V (Max: C%d, Min: C%d)\n", delta_cell / 1000.0, buffer[62], buffer[63]);

    uint16_t t1 = buffer[130] | (buffer[131] << 8);
    uint16_t t2 = buffer[132] | (buffer[133] << 8);
    uint16_t mos_t = buffer[134] | (buffer[135] << 8);
    Serial.printf("Temps (C):    T1=%.1f, T2=%.1f, MOS=%.1f\n", t1 / 10.0, t2 / 10.0, mos_t / 10.0);

    uint8_t bal_status = buffer[140];
    const char* bal_str = (bal_status == 1) ? "Charging" : ((bal_status == 2) ? "Discharging" : "Off");
    uint8_t chg_mos = buffer[166];
    uint8_t dsg_mos = buffer[167];
    Serial.printf("MOS Status:   CHG=%s, DSG=%s, BAL=%s\n", chg_mos ? "ON" : "OFF", dsg_mos ? "ON" : "OFF", bal_str);

    uint16_t alarms = buffer[136] | (buffer[137] << 8);
    if (alarms > 0) {
        Serial.printf("ALARMS:       0x%04X\n", alarms);
    }

    if (mitm_log_level >= 2) {
        Serial.println("--- Cell Voltages ---");
        for (int i = 0; i < 24; i++) {
            uint16_t v = buffer[6 + i * 2] | (buffer[7 + i * 2] << 8);
            if (v > 0) {
                Serial.printf("  C%02d: %.3f V\n", i + 1, v / 1000.0);
            }
        }
    }

    Serial.println("==============================================");
}
