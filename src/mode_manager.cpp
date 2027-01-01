#include "mode_manager.h"
#include <Preferences.h>
#include <esp_mac.h>
#include <esp_system.h>
#include <ctype.h>
#include <string.h>

#include "jbd_bms_simulator.h"
#include "jbd_ble_server.h"
#include "ant_bms_simulator.h"
#include "jk_bms_simulator.h"
#include "daly_bms_simulator.h"

uint8_t protocol_log_level = 1; // 0=Off, 1=Normal (No Spam), 2=All
bool g_api_mode = false;        // RAM-only machine NDJSON mode (never persisted in NVS)
static uint8_t s_pre_api_log_level = 1;
static bool s_has_saved_log_level = false;

void mode_set_api_mode(bool enable, bool emit_ack) {
    if (enable && !g_api_mode) {
        s_pre_api_log_level = protocol_log_level;
        s_has_saved_log_level = true;
        protocol_log_level = 0; // Mute human BLE log chatter in simulator modes while API owns port
        g_api_mode = true;
    } else if (!enable && g_api_mode) {
        g_api_mode = false;
        if (s_has_saved_log_level) {
            protocol_log_level = s_pre_api_log_level;
            s_has_saved_log_level = false;
        }
    }
    if (emit_ack) {
        Serial.printf("API:{\"ok\":true,\"api\":%d,\"mode\":\"%s\"}\n",
                      g_api_mode ? 1 : 0, mode_to_slug(mode_get_active()));
    }
}

static constexpr const char* SYS_NVS_NAMESPACE = "sys_cfg";
static constexpr const char* SYS_NVS_KEY_MODE  = "mode";
static AppMode s_active_mode = AppMode::JBD;

AppMode mode_load_from_nvs() {
    Preferences prefs;
    if (!prefs.begin(SYS_NVS_NAMESPACE, true)) {
        return AppMode::JBD;
    }
    uint8_t raw = prefs.getUChar(SYS_NVS_KEY_MODE, static_cast<uint8_t>(AppMode::JBD));
    prefs.end();
    if (raw > static_cast<uint8_t>(AppMode::MITM)) {
        return AppMode::JBD;
    }
    return static_cast<AppMode>(raw);
}

void mode_save_to_nvs(AppMode m) {
    Preferences prefs;
    if (prefs.begin(SYS_NVS_NAMESPACE, false)) {
        prefs.putUChar(SYS_NVS_KEY_MODE, static_cast<uint8_t>(m));
        prefs.end();
    }
}

AppMode mode_get_active() {
    return s_active_mode;
}

void mode_set_active(AppMode m) {
    s_active_mode = m;
}

const char* mode_to_name(AppMode m) {
    switch (m) {
        case AppMode::JBD:  return "JBD";
        case AppMode::ANT:  return "ANT";
        case AppMode::JK:   return "JK";
        case AppMode::DALY: return "DALY";
        case AppMode::MITM: return "MITM";
        default:            return "JBD";
    }
}

const char* mode_to_slug(AppMode m) {
    switch (m) {
        case AppMode::JBD:  return "jbd";
        case AppMode::ANT:  return "ant";
        case AppMode::JK:   return "jk";
        case AppMode::DALY: return "daly";
        case AppMode::MITM: return "mitm";
        default:            return "jbd";
    }
}

bool mode_parse(const char* token, AppMode& out_mode) {
    if (!token || !token[0]) return false;
    if (strcasecmp(token, "jbd") == 0 || strcmp(token, "1") == 0) {
        out_mode = AppMode::JBD;
        return true;
    }
    if (strcasecmp(token, "ant") == 0 || strcmp(token, "2") == 0) {
        out_mode = AppMode::ANT;
        return true;
    }
    if (strcasecmp(token, "jk") == 0 || strcmp(token, "3") == 0) {
        out_mode = AppMode::JK;
        return true;
    }
    if (strcasecmp(token, "daly") == 0 || strcmp(token, "4") == 0) {
        out_mode = AppMode::DALY;
        return true;
    }
    if (strcasecmp(token, "mitm") == 0 || strcasecmp(token, "sniffer") == 0 || strcmp(token, "5") == 0) {
        out_mode = AppMode::MITM;
        return true;
    }
    return false;
}

void mode_apply_ble_mac(AppMode m) {
    if (m == AppMode::JBD) {
        return; // JBD keeps unmodified factory hardware BT MAC (+0)
    }
    uint8_t base_mac[6] = {0};
    if (esp_efuse_mac_get_default(base_mac) == ESP_OK) {
        base_mac[5] = static_cast<uint8_t>(base_mac[5] + static_cast<uint8_t>(m));
        esp_base_mac_addr_set(base_mac);
    }
}

void mode_reset_all_bms_nvs() {
    static const char* const namespaces[4] = {"jbd_sim", "ant_sim", "jk_sim", "daly_sim"};
    for (int i = 0; i < 4; i++) {
        Preferences prefs;
        if (prefs.begin(namespaces[i], false)) {
            prefs.clear();
            prefs.end();
        }
    }
    switch (s_active_mode) {
        case AppMode::JBD:
            if (g_jbdBmsSim) {
                jbdBmsSim.applyPreset("default");
                jbdBmsSim.clearSettingsFromNVS();
            }
            if (g_jbdBleServer) {
                jbdBleServer.setDeviceName("JBD-vBMS");
            }
            break;
        case AppMode::ANT:
            if (g_antBmsSim) {
                antBmsSim.applyPreset("default");
                antBmsSim.clearSettingsFromNVS();
            }
            break;
        case AppMode::JK:
            if (g_bmsSim) {
                bmsSim.resetToDefaults(CHEMISTRY_NMC);
                bmsSim.clearSettingsFromNVS();
            }
            break;
        case AppMode::DALY:
            if (g_dalyBmsSim) {
                dalyBmsSim.resetToFactoryDefaults();
                dalyBmsSim.clearSettingsFromNVS();
            }
            break;
        default:
            break;
    }
}

bool mode_handle_global_cli(const char* cmd_line) {
    if (!cmd_line) return false;
    while (*cmd_line && isspace(static_cast<unsigned char>(*cmd_line))) cmd_line++;
    if (!*cmd_line) return false;

    char buf[96];
    strncpy(buf, cmd_line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    char* tok1 = strtok(buf, " \t\r\n");
    if (!tok1) return false;
    char* tok2 = strtok(nullptr, " \t\r\n");
    char* tok3 = strtok(nullptr, " \t\r\n");

    if (strcasecmp(tok1, "api") == 0) {
        if (!tok2) {
            Serial.printf("API:{\"ok\":true,\"api\":%d,\"mode\":\"%s\"}\n",
                          g_api_mode ? 1 : 0, mode_to_slug(s_active_mode));
            return true;
        }
        if (strcasecmp(tok2, "on") == 0 || strcmp(tok2, "1") == 0 || strcasecmp(tok2, "true") == 0) {
            mode_set_api_mode(true, true);
            return true;
        }
        if (strcasecmp(tok2, "off") == 0 || strcmp(tok2, "0") == 0 || strcasecmp(tok2, "false") == 0) {
            mode_set_api_mode(false, true);
            return true;
        }
        Serial.println("API:{\"ok\":false,\"err\":\"usage: api <on|off>\"}");
        return true;
    }

    if (strcasecmp(tok1, "mode") == 0) {
        if (!tok2) {
            if (g_api_mode) {
                Serial.printf("API:{\"ok\":true,\"mode\":\"%s\"}\n", mode_to_slug(s_active_mode));
            } else {
                Serial.printf("[MODE] Active: %s | Switch via: mode <jbd|ant|jk|daly|mitm>\n",
                              mode_to_name(s_active_mode));
            }
            return true;
        }
        AppMode target;
        if (!mode_parse(tok2, target)) {
            if (g_api_mode) {
                Serial.printf("API:{\"ok\":false,\"err\":\"unknown_mode\",\"arg\":\"%s\"}\n", tok2);
            } else {
                Serial.printf("[MODE] Unknown mode '%s'. Options: jbd, ant, jk, daly, mitm\n", tok2);
            }
            return true;
        }
        mode_save_to_nvs(target);
        if (g_api_mode) {
            Serial.printf("API:{\"ok\":true,\"switching\":\"%s\"}\n", mode_to_slug(target));
        } else {
            Serial.printf("[MODE] Switching to %s... rebooting\n", mode_to_name(target));
        }
        Serial.flush();
        delay(80);
        ESP.restart();
        return true;
    }

    if (strcasecmp(tok1, "heap") == 0 || strcasecmp(tok1, "mem") == 0) {
        Serial.printf("[MEM] Free Heap: %u B | Min Free: %u B | Max Block: %u B\n",
                      (unsigned)ESP.getFreeHeap(),
                      (unsigned)ESP.getMinFreeHeap(),
                      (unsigned)ESP.getMaxAllocHeap());
        return true;
    }

    if (strcasecmp(tok1, "sim") == 0 && tok2 && strcasecmp(tok2, "reset") == 0 &&
        tok3 && strcasecmp(tok3, "all") == 0) {
        mode_reset_all_bms_nvs();
        Serial.println("[CLI] All BMS NVS profiles (JBD, ANT, JK, Daly) reset to factory defaults.");
        return true;
    }

    return false;
}
