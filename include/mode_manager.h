#pragma once
#include <Arduino.h>

enum class AppMode : uint8_t {
    JBD  = 0,
    ANT  = 1,
    JK   = 2,
    DALY = 3,
    MITM = 4
};

extern uint8_t protocol_log_level;
extern bool g_api_mode;

void mode_set_api_mode(bool enable, bool emit_ack = true);

AppMode mode_load_from_nvs();
void mode_save_to_nvs(AppMode m);
AppMode mode_get_active();
void mode_set_active(AppMode m);
const char* mode_to_name(AppMode m);
const char* mode_to_slug(AppMode m);
bool mode_parse(const char* token, AppMode& out_mode);
void mode_apply_ble_mac(AppMode m);
void mode_reset_all_bms_nvs();

// Intercepts 'mode', 'mode <jbd|ant|jk|daly|mitm|1..5>', and 'sim reset all'.
// Returns true if the command was handled globally.
bool mode_handle_global_cli(const char* cmd_line);
