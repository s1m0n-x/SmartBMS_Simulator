#include "jbd_serial_cli.h"
#include "jbd_bms_simulator.h"
#include "jbd_ble_server.h"
#include "bms_common.h"
#include "led_indicator.h"
#include "mode_manager.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static char input_buffer[128];
static size_t input_pos = 0;
bool jbd_alarm_test_mode = false;

static void jbd_print_help();
static void jbd_print_status();
static void jbd_print_json();

static const char* jbd_get_alarm_name(uint8_t bit_idx) {
    switch (bit_idx) {
        case 0: return "CellOverVoltageProtect";
        case 1: return "CellUnderVoltageProtect";
        case 2: return "PackOverVoltageProtect";
        case 3: return "PackUnderVoltageProtect";
        case 4: return "ChargeHighTempProtect";
        case 5: return "ChargeLowTempProtect";
        case 6: return "DisChargeHighTempProtect";
        case 7: return "DisChargeLowTempProtect";
        case 8: return "ChargeOverCurrentProtect";
        case 9: return "DisChargeOverCurrentProtect";
        case 10: return "ShortCircuitProtect";
        case 11: return "AFE Error";
        case 12: return "MOS_SoftwareLock";
        case 13: return "Charge timeout Close";
        default: return "Unknown/Reserved";
    }
}

static uint8_t jbd_find_first_active_alarm_bit(uint16_t mask) {
    for (int i = 0; i < 16; i++) {
        if (mask & (1 << i)) return i;
    }
    return 0;
}

void jbd_cli_setup() {
    Serial.println("\n========================================================");
    Serial.println("         JBD BMS SIMULATOR READY (BLE/Serial)          ");
    Serial.println("========================================================");
    jbd_print_help();
}

static void jbd_print_help() {
    Serial.println("\n----------------- JBD BMS SIMULATOR CLI COMMANDS -----------------");
    Serial.println("  status             : Show current telemetry & protection state (cockpit)");
    Serial.println("  mode <name>        : Switch active 5-in-1 mode (jbd|ant|jk|daly|mitm)");
    Serial.println("  chgmos <on/off>    : Turn Charge MOS on/off");
    Serial.println("  dsgmos <on/off>    : Turn Discharge MOS on/off");
    Serial.println("  balmos <on/off>    : Turn Balance MOS on/off");
    Serial.println("  autoprot <on/off>  : Enable/disable live threshold protection");
    Serial.println("  set cellstring <N> : Set number of cells (1-32)");
    Serial.println("  set celldiff <mV>  : Spread cells by <mV> delta");
    Serial.println("  set current <A>    : Set pack current in Amps");
    Serial.println("  set capacity <Ah>  : Set nominal capacity in Ah");
    Serial.println("  set cycles <N>     : Set cycle count (0-65535, saved to NVS)");
    Serial.println("  set errcnt <i|clear> [v]: Set JBD error counter [0..10] or 'clear'");
    Serial.println("  set tempnum <N>    : Set number of temperature sensors");
    Serial.println("  set temp <mos|t1..>: Set temperature for specific sensor");
    Serial.println("  test alarmbit      : Enter Interactive Alarm Test Mode");
    Serial.println("  test balsim        : Toggle balance simulation");
    Serial.println("  log <off|on|all>   : 'off'=silent, 'on'=normal(no spam), 'all'=verbose");
    Serial.println("  sim preset <name>  : Apply a chemistry preset (e.g. lfp, lion, lto)");
    Serial.println("  sim save           : Save current UI/CLI state to NVS flash");
    Serial.println("  sim reset          : Reset to defaults");
    Serial.println("  sim reset all      : Reset all 4 BMS NVS profiles");
    Serial.println("  heap               : Show free / minimum free heap memory");
    Serial.println("  help               : Display this help menu");
    Serial.println("-----------------------------------------------------------------\n");
}

static void jbd_print_status() {
    statusLed.triggerActivity(0xFF00FF, 100);
    Serial.printf("\n================ LIVE BMS TELEMETRY STATUS (%dS) ================\n", jbdBmsSim.cell_count);
    Serial.printf(" Pack Voltage : %6.3f V   |  Pack Current : %+7.2f A\n", jbdBmsSim.total_voltage_v, jbdBmsSim.current_a);
    Serial.printf(" SOC          : %3d %%       |  Cycles       : %u\n", jbdBmsSim.soc, (unsigned)jbdBmsSim.cycles);

    for (uint8_t i = 0; i < jbdBmsSim.ntc_count && i < JBD_MAX_NTC; i++) {
        if (i == 0) {
            Serial.printf(" MOS Temp     : %5.1f C", jbdBmsSim.ntc_temps[0]);
        } else {
            Serial.printf("   |  NTC %d Temp  : %5.1f C", i, jbdBmsSim.ntc_temps[i]);
        }
        if (i % 2 == 1) Serial.println();
    }
    if (jbdBmsSim.ntc_count % 2 == 1) Serial.println();

    Serial.printf(" Charge MOS   : %-3s       |  Discharge MOS: %-3s\n", jbdBmsSim.isChgMosActive() ? "ON" : "OFF", jbdBmsSim.isDsgMosActive() ? "ON" : "OFF");
    Serial.printf(" Balancer     : %-3s       |  Protections  : 0x%08X\n", (jbdBmsSim.bal_status > 0) ? "ON" : "OFF", jbdBmsSim.protection_mask);

    if (jbdBmsSim.protection_mask != 0) {
        Serial.println(" --- ACTIVE ALARMS ---");
        for (uint8_t i = 0; i < 16; i++) {
            if ((jbdBmsSim.protection_mask >> i) & 1) {
                Serial.printf("  [Bit %02d] %s\n", i, jbd_get_alarm_name(i));
            }
        }
    }

    Serial.println("\n --- CELL VOLTAGES ---");
    uint8_t count = jbdBmsSim.cell_count;
    for (uint8_t i = 0; i < count; i++) {
        Serial.printf(" Cell %02d : %5.3f V", i + 1, jbdBmsSim.cell_voltages[i]);
        if ((i + 1) % 4 == 0) Serial.println();
        else Serial.print("  | ");
    }
    if (count % 4 != 0) Serial.println();
    Serial.println("============================================================\n");
}

static void jbd_print_json() {
    Serial.print("JSON:{\"bms\":\"jbd\",\"cells\":[");
    for (uint8_t i = 0; i < jbdBmsSim.cell_count; i++) {
        if (i) Serial.print(',');
        Serial.printf("%u", (unsigned)roundf(jbdBmsSim.cell_voltages[i] * 1000.0f));
    }
    Serial.printf("],\"v\":%.2f,\"i\":%.2f,\"soc\":%u,\"cap\":%.1f,\"chem\":%u,\"tmos\":%.1f,\"temps\":[",
        jbdBmsSim.total_voltage_v, jbdBmsSim.current_a, jbdBmsSim.soc,
        jbdBmsSim.nominal_capacity_ah, (unsigned)jbdBmsSim.active_chem,
        jbdBmsSim.ntc_count > 0 ? jbdBmsSim.ntc_temps[0] : 25.0f);
    for (uint8_t i = 1; i < jbdBmsSim.ntc_count; i++) {
        if (i > 1) Serial.print(',');
        Serial.printf("%.1f", jbdBmsSim.ntc_temps[i]);
    }
    Serial.printf("],\"chg\":%d,\"dsg\":%d,\"bal\":%d,\"balsim\":%d,\"baltime\":%u,\"balrem\":%u,\"balmask\":\"0x%08X\",\"log\":%u,\"autoprot\":%d,\"name\":\"%s\",\"alarm\":\"0x%04X\",\"warn\":\"0x0\",\"cycles\":%u,\"errcnt\":[",
        jbdBmsSim.isChgMosActive() ? 1 : 0, jbdBmsSim.isDsgMosActive() ? 1 : 0,
        (jbdBmsSim.bal_status > 0) ? 1 : 0,
        jbdBmsSim.balsim_active ? 1 : 0,
        (unsigned)jbdBmsSim.bal_duration_s,
        (unsigned)ceilf(jbdBmsSim.balsim_remaining_s),
        (unsigned)jbdBmsSim.bal_status,
        (unsigned)protocol_log_level,
        jbdBmsSim.auto_protect_enabled ? 1 : 0,
        jbdBleServer.getDeviceName(),
        (unsigned)jbdBmsSim.protection_mask,
        (unsigned)jbdBmsSim.cycles);
    for (int i = 0; i < 11; i++) {
        if (i) Serial.print(',');
        Serial.printf("%u", (unsigned)jbdBmsSim.error_counts[i]);
    }
    Serial.println("]}");
}

static void jbd_process_command_cstr(char* cmd_line) {
    // --- ALARM TEST MODE LOGIC ---
    if (jbd_alarm_test_mode) {
        if (strcasecmp(cmd_line, "x") == 0 || strcasecmp(cmd_line, "exit") == 0) {
            jbd_alarm_test_mode = false;
            jbdBmsSim.protection_mask = 0;
            Serial.println("[CLI] Exited alarm test mode. All alarms cleared.");
            return;
        }
        if (strcasecmp(cmd_line, "c") == 0 || strcasecmp(cmd_line, "clear") == 0) {
            jbdBmsSim.protection_mask = 0;
            Serial.println("[CLI] All alarms cleared.");
            return;
        }
        if (isdigit((unsigned char)cmd_line[0])) {
            int bit_idx = atoi(cmd_line);
            if (bit_idx == 0 && strcmp(cmd_line, "0") == 0) {
                jbdBmsSim.protection_mask = 0;
                Serial.println("[CLI] All alarms cleared.");
            } else if (bit_idx >= 0 && bit_idx <= 15) {
                jbdBmsSim.protection_mask = (uint16_t)(1U << bit_idx);
                Serial.printf("[CLI] Alarm bit %d set! (%s) [Mask: 0x%04X]\n", bit_idx, jbd_get_alarm_name((uint8_t)bit_idx), jbdBmsSim.protection_mask);
            } else {
                Serial.println("[CLI] Invalid bit index (0-15)");
            }
            return;
        }
        if (strcmp(cmd_line, "+") == 0 || strcmp(cmd_line, "-") == 0) {
            uint8_t current = jbd_find_first_active_alarm_bit(jbdBmsSim.protection_mask);
            bool plus = (cmd_line[0] == '+');
            if (plus && current < 15) current++;
            else if (!plus && current > 0) current--;
            jbdBmsSim.protection_mask = (current == 0 && !plus) ? 0 : (uint16_t)(1U << current);
            if (jbdBmsSim.protection_mask == 0) {
                Serial.println("[CLI] All alarms cleared.");
            } else {
                Serial.printf("[CLI] Alarm bit %d set! (%s) [Mask: 0x%04X]\n", current, jbd_get_alarm_name(current), jbdBmsSim.protection_mask);
            }
            return;
        }
        Serial.println("[CLI] In Alarm Test Mode. Type a number (0-15), '+', '-', or 'x' to exit.");
        return;
    }

    if (mode_handle_global_cli(cmd_line)) {
        return;
    }

    char* saveptr = nullptr;
    char* tok1 = strtok_r(cmd_line, " \t", &saveptr);
    if (!tok1) return;
    char* tok2 = strtok_r(nullptr, " \t", &saveptr);
    char* tok3 = strtok_r(nullptr, " \t", &saveptr);
    char* tok4 = strtok_r(nullptr, " \t", &saveptr);

    if (strcasecmp(tok1, "help") == 0 || strcmp(tok1, "?") == 0) {
        jbd_print_help();
    } else if (strcasecmp(tok1, "status") == 0 || strcasecmp(tok1, "st") == 0 || strcasecmp(tok1, "cockpit") == 0) {
        jbd_print_status();
    } else if (strcasecmp(tok1, "json") == 0) {
        jbd_print_json();
    } else if (strcasecmp(tok1, "bit") == 0 && tok2) {
        if (strcasecmp(tok2, "clear") == 0) {
            jbdBmsSim.clearManualProtections();
        } else if (strcasecmp(tok2, "alarm") == 0 && tok3) {
            int idx = atoi(tok3);
            bool on = tok4 ? (atoi(tok4) != 0) : true;
            if (idx >= 0 && idx < 16) {
                jbdBmsSim.setManualProtectionBit((uint8_t)idx, on);
            }
        }
    } else if (strcasecmp(tok1, "autoprot") == 0 && tok2) {
        bool on = bms_parse_bool(tok2);
        jbdBmsSim.setAutoProtectEnabled(on);
        Serial.printf("[CLI] Real-time threshold protection set to %s\n", on ? "ON" : "OFF");
    } else if (strcasecmp(tok1, "chgmos") == 0 && tok2) {
        jbdBmsSim.chg_mos_enabled = bms_parse_bool(tok2);
        jbdBmsSim.updateCalculatedFields();
        Serial.printf("[CLI] Charge MOS set to %s\n", jbdBmsSim.chg_mos_enabled ? "ON" : "OFF");
    } else if (strcasecmp(tok1, "dsgmos") == 0 && tok2) {
        jbdBmsSim.dsg_mos_enabled = bms_parse_bool(tok2);
        jbdBmsSim.updateCalculatedFields();
        Serial.printf("[CLI] Discharge MOS set to %s\n", jbdBmsSim.dsg_mos_enabled ? "ON" : "OFF");
    } else if (strcasecmp(tok1, "balmos") == 0 && tok2) {
        jbdBmsSim.setBalancerEnabled(bms_parse_bool(tok2));
        Serial.printf("[CLI] Balance MOS set to %s\n", (jbdBmsSim.bal_status > 0) ? "ON" : "OFF");
    } else if (strcasecmp(tok1, "balsim") == 0) {
        if (!tok2 || bms_parse_bool(tok2) || strcasecmp(tok2, "start") == 0) {
            jbdBmsSim.startBalancing(true);
            Serial.printf("[CLI] Cell-Drift + Balancing started (%us)\n", (unsigned)jbdBmsSim.bal_duration_s);
        } else {
            jbdBmsSim.stopBalancing();
            Serial.println("[CLI] Balancing stopped");
        }
    } else if (strcasecmp(tok1, "set") == 0 && tok2) {
        if (strcasecmp(tok2, "cellstring") == 0 && tok3) {
            int count = atoi(tok3);
            if (count >= 1 && count <= JBD_MAX_CELLS) {
                float fill_v = (jbdBmsSim.cell_count > 0) ? jbdBmsSim.cell_voltages[0] : 3.950f;
                for (int i = jbdBmsSim.cell_count; i < count; i++) {
                    jbdBmsSim.cell_voltages[i] = fill_v;
                }
                jbdBmsSim.cell_count = (uint8_t)count;
                jbdBmsSim.eeprom_registers[0x2F] = (uint16_t)count;
                jbdBmsSim.eeprom_registers[0x20] = (uint16_t)((count * (uint32_t)jbdBmsSim.eeprom_registers[0x24]) / 10);
                jbdBmsSim.eeprom_registers[0x21] = (uint16_t)((count * (uint32_t)jbdBmsSim.eeprom_registers[0x25]) / 10);
                jbdBmsSim.eeprom_registers[0x22] = (uint16_t)((count * (uint32_t)jbdBmsSim.eeprom_registers[0x26]) / 10);
                jbdBmsSim.eeprom_registers[0x23] = (uint16_t)((count * (uint32_t)jbdBmsSim.eeprom_registers[0x27]) / 10);
                jbdBmsSim.updateCalculatedFields();
                Serial.printf("[CLI] Cell count set to %d\n", count);
            } else {
                Serial.println("[CLI] Invalid cell count (1-32)");
            }
        } else if (strcasecmp(tok2, "baltime") == 0 && tok3) {
            jbdBmsSim.setBalDuration((uint16_t)atoi(tok3));
            Serial.printf("[CLI] Balancing duration set to %u s\n", (unsigned)jbdBmsSim.bal_duration_s);
        } else if (strcasecmp(tok2, "current") == 0 && tok3) {
            jbdBmsSim.current_a = (float)atof(tok3);
            jbdBmsSim.updateCalculatedFields();
            Serial.printf("[CLI] Current set to %.2f A\n", jbdBmsSim.current_a);
        } else if (strcasecmp(tok2, "capacity") == 0 && tok3) {
            jbdBmsSim.nominal_capacity_ah = (float)atof(tok3);
            jbdBmsSim.eeprom_registers[0x10] = (uint16_t)roundf(jbdBmsSim.nominal_capacity_ah * 100.0f);
            jbdBmsSim.updateCalculatedFields();
            Serial.printf("[CLI] Capacity set to %.2f Ah\n", jbdBmsSim.nominal_capacity_ah);
        } else if (strcasecmp(tok2, "tempnum") == 0 && tok3) {
            int ext_count = atoi(tok3);
            if (ext_count >= 0 && ext_count <= (JBD_MAX_NTC - 1)) {
                uint8_t total = (uint8_t)(1 + ext_count);
                jbdBmsSim.eeprom_registers[0x2E] = (uint16_t)((1U << total) - 1U);
                jbdBmsSim.ntc_count = total;
                jbdBmsSim.updateCalculatedFields();
                Serial.printf("[CLI] Pack NTC count set to %d (+1 MOS = %d total)\n", ext_count, total);
            } else {
                Serial.printf("[CLI] Invalid NTC count (0-%d)\n", JBD_MAX_NTC - 1);
            }
        } else if (strcasecmp(tok2, "temp") == 0 && tok3) {
            if (tok4) {
                float deg = (float)atof(tok4);
                if (strcasecmp(tok3, "mos") == 0) {
                    if (jbdBmsSim.ntc_count > 0) jbdBmsSim.ntc_temps[0] = deg;
                    jbdBmsSim.updateCalculatedFields();
                    Serial.printf("[CLI] MOS Temp set to %.1f C\n", deg);
                } else if (tok3[0] == 't' || tok3[0] == 'T') {
                    int idx = atoi(tok3 + 1);
                    if (idx >= 1 && idx < jbdBmsSim.ntc_count) {
                        jbdBmsSim.ntc_temps[idx] = deg;
                        jbdBmsSim.updateCalculatedFields();
                        Serial.printf("[CLI] T%d Temp set to %.1f C\n", idx, deg);
                    } else {
                        Serial.println("[CLI] Invalid T index");
                    }
                }
            } else {
                Serial.println("[CLI] Usage: set temp <mos|t1|t2...> <C>");
            }
        } else if (strcasecmp(tok2, "celldiff") == 0 && tok3) {
            int mv = atoi(tok3);
            if (mv >= 0 && mv <= 2000) {
                jbdBmsSim.setCellDiffMv((uint16_t)mv);
                Serial.printf("[CLI] Cell diff set to %d mV\n", mv);
            }
        } else if (strcasecmp(tok2, "cell") == 0 && tok3 && tok4) {
            int idx = atoi(tok3);
            float v = (float)atof(tok4);
            if (idx >= 1 && idx <= JBD_MAX_CELLS && v > 0.0f) {
                jbdBmsSim.stopBalancing();
                jbdBmsSim.cell_voltages[idx - 1] = v;
                jbdBmsSim.updateCalculatedFields();
            }
        } else if (strcasecmp(tok2, "vcell") == 0 && tok3) {
            float v = (float)atof(tok3);
            if (v > 0.0f) {
                jbdBmsSim.setAllCellVoltages(v);
                Serial.printf("[CLI] All cells set to %.3f V avg\n", v);
            }
        } else if (strcasecmp(tok2, "soc") == 0 && tok3) {
            int s = atoi(tok3);
            if (s >= 0 && s <= 100) {
                jbdBmsSim.soc = (uint8_t)s;
                jbdBmsSim.soc_override_active = true;
                jbdBmsSim.updateCalculatedFields();
                Serial.printf("[CLI] SoC set to %d%%\n", s);
            }
        } else if (strcasecmp(tok2, "cycles") == 0 && tok3) {
            uint16_t cyc = (uint16_t)constrain(atoi(tok3), 0, 65535);
            jbdBmsSim.cycles = cyc;
            jbdBmsSim.eeprom_registers[0x17] = cyc;
            Serial.printf("[CLI] Cycles set to %u\n", (unsigned)cyc);
        } else if (strcasecmp(tok2, "errcnt") == 0 && tok3) {
            if (strcasecmp(tok3, "clear") == 0 || strcasecmp(tok3, "reset") == 0) {
                memset(jbdBmsSim.error_counts, 0, sizeof(jbdBmsSim.error_counts));
                Serial.println("[CLI] All JBD error counters cleared (0).");
            } else if (tok4) {
                int idx = atoi(tok3);
                int val = constrain(atoi(tok4), 0, 65535);
                if (idx >= 0 && idx < 11) {
                    jbdBmsSim.error_counts[idx] = (uint16_t)val;
                    Serial.printf("[CLI] JBD error counter [%d] set to %d\n", idx, val);
                } else {
                    Serial.println("[CLI] Invalid JBD error counter index (0-10)");
                }
            } else {
                Serial.println("[CLI] Usage: set errcnt <0-10|clear> [value]");
            }
        } else {
            Serial.println("[CLI] Unknown set parameter. Options: cellstring, vcell, cell, celldiff, current, soc, capacity, cycles, errcnt, tempnum, temp, baltime");
        }
    } else if (strcasecmp(tok1, "test") == 0 && tok2) {
        if (strcasecmp(tok2, "alarmbit") == 0) {
            jbd_alarm_test_mode = true;
            Serial.println("\n=================================");
            Serial.println(">>> ENTERED ALARM TEST MODE <<<");
            Serial.println("Shortcuts:");
            Serial.println("  <0-15> : Trigger specific alarm bit");
            Serial.println("  0      : Clear all alarms");
            Serial.println("  + / -  : Cycle to next/previous alarm bit");
            Serial.println("  x      : Exit mode and clear alarms");
            Serial.println("=================================\n");
        } else if (strcasecmp(tok2, "balsim") == 0) {
            if (jbdBmsSim.balsim_active) {
                jbdBmsSim.stopBalancing();
            } else {
                jbdBmsSim.startBalancing(true);
            }
            Serial.printf("[CLI] Balance simulation toggled to: %s\n", jbdBmsSim.balsim_active ? "ON" : "OFF");
        }
    } else if (strcasecmp(tok1, "log") == 0 && tok2) {
        if (strcasecmp(tok2, "all") == 0 || strcmp(tok2, "2") == 0) {
            protocol_log_level = 2;
            Serial.println("[CLI] Protocol logging set to ALL (Verbose).");
        } else if (bms_parse_bool(tok2) || strcasecmp(tok2, "normal") == 0) {
            protocol_log_level = 1;
            Serial.println("[CLI] Protocol logging set to NORMAL (Heartbeats hidden).");
        } else if (strcasecmp(tok2, "off") == 0 || strcmp(tok2, "0") == 0 || strcasecmp(tok2, "false") == 0) {
            protocol_log_level = 0;
            Serial.println("[CLI] Protocol logging DISABLED.");
        } else {
            Serial.println("[CLI] Usage: log <off|on|all>");
        }
    } else if (strcasecmp(tok1, "sim") == 0 && tok2) {
        if (strcasecmp(tok2, "preset") == 0 && tok3) {
            jbdBmsSim.applyPreset(tok3);
            Serial.printf("[CLI] Chemistry preset '%s' applied (kept %uS / %.1f Ah).\n",
                tok3, jbdBmsSim.cell_count, jbdBmsSim.nominal_capacity_ah);
        } else if (strcasecmp(tok2, "save") == 0) {
            jbdBmsSim.saveSettingsToNVS();
            Serial.println("[CLI] Current JBD state saved to NVS.");
        } else if (strcasecmp(tok2, "reset") == 0 && !tok3) {
            jbdBmsSim.applyPreset("default");
            jbdBmsSim.clearSettingsFromNVS();
            jbdBleServer.setDeviceName("JBD-vBMS");
            Serial.println("[CLI] Simulator reset to defaults (NVS cleared).");
        } else {
            Serial.println("[CLI] Usage: sim <save|preset <name>|reset|reset all>");
        }
    } else {
        Serial.println("[CLI] Unknown command. Type 'help'.");
    }
}

void jbd_cli_loop() {
    while (Serial.available() > 0) {
        char c = (char)Serial.read();
        if (c == '\n' || c == '\r') {
            input_buffer[input_pos] = '\0';
            char* start = input_buffer;
            while (*start == ' ' || *start == '\t') start++;
            size_t len = strlen(start);
            while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t')) {
                start[--len] = '\0';
            }
            if (len > 0) {
                // Zero-heap 1 Hz WebUI polling fast-path
                if (!jbd_alarm_test_mode && strcasecmp(start, "json") == 0) {
                    jbd_print_json();
                } else {
                    Serial.printf("> %s\n", start);
                    statusLed.triggerActivity(0xFF00FF, 100);
                    jbd_process_command_cstr(start);
                }
            }
            input_pos = 0;
        } else if (c == '\b' || c == 0x7F) {
            if (input_pos > 0) input_pos--;
        } else if (input_pos < sizeof(input_buffer) - 1) {
            input_buffer[input_pos++] = c;
        }
    }
}
