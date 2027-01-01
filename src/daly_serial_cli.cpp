#include "daly_serial_cli.h"
#include "daly_bms_simulator.h"
#include "daly_ble_server.h"
#include "bms_common.h"
#include "led_indicator.h"
#include "mode_manager.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

DalySerialCLI* g_dalyCli = nullptr;

void DalySerialCLI::init() {
    Serial.println("\n========================================================");
    Serial.println("         DALY BMS SIMULATOR READY (BLE Modbus)          ");
    Serial.println("========================================================");
    printHelp();
    Serial.print("> ");
}

void DalySerialCLI::update() {
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\r' || c == '\n') {
            if (rx_index > 0) {
                rx_buffer[rx_index] = '\0';
                char* start = rx_buffer;
                while (*start == ' ' || *start == '\t') start++;
                size_t len = strlen(start);
                while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t')) {
                    start[--len] = '\0';
                }
                if (len > 0) {
                    if (!alarm_test_mode && strcasecmp(start, "json") == 0) {
                        printJson();
                    } else {
                        Serial.printf("> %s\n", start);
                        statusLed.triggerActivity(0xFF00FF, 100);
                        parseAndExecute(start);
                    }
                }
                rx_index = 0;
            }
        } else if (c == '\b' || c == 0x7F) {
            if (rx_index > 0) rx_index--;
        } else if (rx_index < sizeof(rx_buffer) - 1) {
            rx_buffer[rx_index++] = c;
        }
    }
}

void DalySerialCLI::printHelp() {
    Serial.println("\n----------------- DALY BMS SIMULATOR CLI COMMANDS -----------------");
    Serial.println("  status             : Show current telemetry & protection state (cockpit)");
    Serial.println("  chgmos <on/off>    : Turn Charge MOS on/off");
    Serial.println("  dsgmos <on/off>    : Turn Discharge MOS on/off");
    Serial.println("  balmos <on/off>    : Turn Balance MOS on/off");
    Serial.println("  autoprot <on/off>  : Enable/disable live threshold protection");
    Serial.println("  set cellstring <N> : Set number of cells (1-48)");
    Serial.println("  set celldiff <mV>  : Spread cells by <mV> delta");
    Serial.println("  set current <A>    : Set pack current in Amps");
    Serial.println("  set capacity <Ah>  : Set nominal capacity in Ah");
    Serial.println("  set cycles <N>     : Set cycle count (0-65535, saved to NVS)");
    Serial.println("  set tempnum <N>    : Set number of temperature sensors (0-4)");
    Serial.println("  set temp <mos|t1..>: Set temperature for specific sensor");
    Serial.println("  test alarmbit      : Enter Interactive Alarm Test Mode");
    Serial.println("  test balsim        : Toggle balance simulation");
    Serial.println("  log <off|on|all>   : 'off'=silent, 'on'=normal(no spam), 'all'=verbose");
    Serial.println("  sim preset <name>  : Apply a chemistry preset (e.g. lfp, lion, lto)");
    Serial.println("  sim save           : Save current UI/CLI state to NVS flash");
    Serial.println("  sim reset          : Reset to defaults");
    Serial.println("  sim reset all      : Reset all 4 BMS NVS profiles");
    Serial.println("  mode <name>        : Switch active 5-in-1 mode (jbd|ant|jk|daly|mitm)");
    Serial.println("  heap               : Show free / minimum free heap memory");
    Serial.println("  help               : Display this help menu");
    Serial.println("-----------------------------------------------------------------\n");
}

static const char* getDalyAlarmName(uint8_t bit) {
    switch (bit) {
        case 2: return "Short circuit";
        case 16: return "Chg MOS over-temp warning";
        case 17: return "Dsg MOS over-temp warning";
        case 18: return "Chg MOS temp sensor failure";
        case 19: return "Dsg MOS temp sensor failure";
        case 20: return "Chg MOS adhesion failure";
        case 21: return "Dsg MOS adhesion failure";
        case 22: return "Chg MOS circuit fault";
        case 23: return "Dsg MOS circuit fault";
        case 24: return "AFE chip failure";
        case 25: return "Single unit collection offline";
        case 26: return "Single temp sensor failure";
        case 27: return "EEPROM storage failure";
        case 28: return "RTC clock failure";
        case 29: return "Precharge failed";
        case 30: return "Vehicle comms failed";
        case 31: return "Internal network module failure";
        case 32: return "Warn: Chg current too high";
        case 33: return "Crit: Chg current too high";
        case 34: return "Warn: Dsg current too high";
        case 35: return "Crit: Dsg current too high";
        case 36: return "Warn: SOC too high";
        case 37: return "Crit: SOC too high";
        case 38: return "Warn: SOC too low";
        case 39: return "Crit: SOC too low";
        case 40: return "Warn: Voltage diff too high";
        case 41: return "Crit: Voltage diff too high";
        case 42: return "Warn: Temp diff too high";
        case 43: return "Crit: Temp diff too high";
        case 48: return "Warn: Cell voltage too high";
        case 49: return "Crit: Cell voltage too high";
        case 50: return "Warn: Cell voltage too low";
        case 51: return "Crit: Cell voltage too low";
        case 52: return "Warn: Total voltage too high";
        case 53: return "Crit: Total voltage too high";
        case 54: return "Warn: Total voltage too low";
        case 55: return "Crit: Total voltage too low";
        case 56: return "Warn: Chg temp too high";
        case 57: return "Crit: Chg temp too high";
        case 58: return "Warn: Chg temp too low";
        case 59: return "Crit: Chg temp too low";
        case 60: return "Warn: Dsg temp too high";
        case 61: return "Crit: Dsg temp too high";
        case 62: return "Warn: Dsg temp too low";
        case 63: return "Crit: Dsg temp too low";
        default: return "Unknown/Reserved";
    }
}

void DalySerialCLI::printStatus() {
    statusLed.triggerActivity(0xFF00FF, 100);
    Serial.printf("\n================ LIVE DALY TELEMETRY STATUS (%dS) ================\n", dalyBmsSim.getCellCount());

    Serial.println(" --- Cell Voltages (V) ---");
    uint8_t count = dalyBmsSim.getCellCount();
    for (uint8_t i = 1; i <= count; i++) {
        float v = dalyBmsSim.holding_registers[i - 1] / 1000.0f;
        bool balancing = (dalyBmsSim.bal_status & (1ULL << (i - 1)));
        Serial.printf(" [%02d] %5.3f%s  ", i, v, balancing ? "*" : " ");
        if (i % 4 == 0) Serial.println();
    }
    if (count % 4 != 0) Serial.println();

    Serial.println(" --- Pack Stats ---");
    Serial.printf(" Voltage      : %6.3f V   |  Current      : %+7.2f A\n", dalyBmsSim.getTotalVoltage(), dalyBmsSim.getPackCurrent());
    Serial.printf(" SOC          : %3.0f %%       |  Capacity     : %.2f Ah (Cycles: %u)\n", dalyBmsSim.soc, dalyBmsSim.nominal_capacity_mah / 1000.0f, (unsigned)dalyBmsSim.readRegister(0x0033));

    Serial.println(" --- Temperatures ---");
    float t1 = dalyBmsSim.holding_registers[0x0020] - 40.0f;
    float t2 = dalyBmsSim.holding_registers[0x0021] - 40.0f;
    float mos_temp = dalyBmsSim.holding_registers[0x0042] - 40.0f;
    Serial.printf(" MOS Temp     : %5.1f C\n", mos_temp);
    Serial.printf(" Pack Temp 1  : %5.1f C   |  Pack Temp 2  : %5.1f C\n", t1, t2);

    Serial.println(" --- MOSFETs & Balancing ---");
    Serial.printf(" Charge MOS   : %-15s|  Discharge MOS: %-15s\n", dalyBmsSim.isChgMosActive() ? "ON" : "OFF", dalyBmsSim.isDsgMosActive() ? "ON" : "OFF");
    Serial.printf(" Bal. Sim     : %-3s\n", dalyBmsSim.isBalancerEnabled() ? "ON" : "OFF");

    uint64_t prot = dalyBmsSim.getProtections();
    if (prot != 0) {
        Serial.println(" --- ACTIVE ALARMS ---");
        for (uint8_t i = 0; i < 64; i++) {
            if ((prot >> i) & 1ULL) {
                Serial.printf("  [PROT Bit %02d] %s\n", i, getDalyAlarmName(i));
            }
        }
    }
    Serial.println("============================================================\n");
}

void DalySerialCLI::printJson() {
    Serial.print("JSON:{\"bms\":\"daly\",\"cells\":[");
    uint8_t n = dalyBmsSim.getCellCount();
    for (uint8_t i = 0; i < n; i++) {
        if (i) Serial.print(',');
        Serial.printf("%u", (unsigned)dalyBmsSim.readRegister(i));
    }
    Serial.printf("],\"v\":%.2f,\"i\":%.2f,\"soc\":%u,\"cap\":%.1f,\"chem\":%u,\"tmos\":%.1f,\"temps\":[",
        dalyBmsSim.getTotalVoltage(), dalyBmsSim.getPackCurrent(), (unsigned)roundf(dalyBmsSim.soc),
        dalyBmsSim.nominal_capacity_mah / 1000.0f, (unsigned)dalyBmsSim.active_chem,
        dalyBmsSim.getMosTemp());
    for (uint8_t i = 1; i <= dalyBmsSim.ntc_count; i++) {
        if (i > 1) Serial.print(',');
        Serial.printf("%.1f", dalyBmsSim.getPackTemp(i));
    }
    uint64_t prot = dalyBmsSim.getProtections();
    Serial.printf("],\"chg\":%d,\"dsg\":%d,\"bal\":%d,\"balsim\":%d,\"baltime\":%u,\"balrem\":%u,\"balmask\":\"0x%08lX\",\"log\":%u,\"autoprot\":%d,\"dalyproto\":%u,\"name\":\"DL-vBMS\",\"alarm\":\"0x%08lX%08lX\",\"warn\":\"0x0\",\"cycles\":%u,\"errcnt\":[]}\n",
        dalyBmsSim.isChgMosActive() ? 1 : 0, dalyBmsSim.isDsgMosActive() ? 1 : 0,
        (dalyBmsSim.bal_status > 0 || dalyBmsSim.readRegister(0x0034)) ? 1 : 0, dalyBmsSim.balsim_active ? 1 : 0,
        (unsigned)dalyBmsSim.bal_duration_s,
        (unsigned)ceilf(dalyBmsSim.balsim_remaining_s),
        (unsigned long)(dalyBmsSim.bal_status & 0xFFFFFFFFULL),
        (unsigned)protocol_log_level,
        dalyBmsSim.auto_protect_enabled ? 1 : 0,
        (unsigned)dalyBmsSim.protocol_mode,
        (unsigned long)(prot >> 32), (unsigned long)(prot & 0xFFFFFFFFULL),
        (unsigned)dalyBmsSim.readRegister(0x0033));
}

void DalySerialCLI::parseAndExecute(char* cmd_line) {
    if (!alarm_test_mode && mode_handle_global_cli(cmd_line)) {
        return;
    }
    parseAndExecuteInner(cmd_line);
}

void DalySerialCLI::parseAndExecuteInner(char* cmd_line) {
    char cmd[32] = {0}, arg1[32] = {0}, arg2[32] = {0}, arg3[32] = {0};
    int parsed = sscanf(cmd_line, "%31s %31s %31s %31s", cmd, arg1, arg2, arg3);
    if (parsed <= 0) return;

    if (alarm_test_mode) {
        if (strcasecmp(cmd, "x") == 0 || strcasecmp(cmd, "exit") == 0) {
            alarm_test_mode = false;
            dalyBmsSim.clearAllProtections();
            Serial.println("[CLI] Exited alarm test mode. All alarms cleared.");
            return;
        }
        if (strcasecmp(cmd, "c") == 0 || strcasecmp(cmd, "clear") == 0 || strcmp(cmd, "0") == 0) {
            dalyBmsSim.clearAllProtections();
            Serial.println("[CLI] All alarms cleared.");
            return;
        }
        if (isdigit((unsigned char)cmd[0])) {
            uint8_t bit_idx = (uint8_t)atoi(cmd);
            if (bit_idx < 64) {
                dalyBmsSim.clearAllProtections();
                dalyBmsSim.setProtectionFlag(bit_idx, true);
                Serial.printf("[CLI] Alarm bit %d set! (%s)\n", bit_idx, getDalyAlarmName(bit_idx));
            }
            return;
        }
        if (strcmp(cmd, "+") == 0 || strcmp(cmd, "-") == 0) {
            uint64_t prot = dalyBmsSim.getProtections();
            uint8_t current = 255;
            for (uint8_t i = 0; i < 64; i++) {
                if ((prot >> i) & 1ULL) { current = i; break; }
            }
            if (current == 255) current = 0;
            else if (cmd[0] == '+' && current < 63) current++;
            else if (cmd[0] == '-' && current > 0) current--;
            dalyBmsSim.clearAllProtections();
            dalyBmsSim.setProtectionFlag(current, true);
            Serial.printf("[CLI] Alarm bit %d set! (%s)\n", current, getDalyAlarmName(current));
            return;
        }
        Serial.println("[CLI] In Alarm Test Mode. Type a number (0-63), '+', '-', 'c' (clear), or 'x' (exit).");
        return;
    }

    if (strcasecmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        printHelp();
    } else if (strcasecmp(cmd, "status") == 0 || strcasecmp(cmd, "st") == 0 || strcasecmp(cmd, "cockpit") == 0) {
        printStatus();
    } else if (strcasecmp(cmd, "json") == 0) {
        printJson();
    } else if (strcasecmp(cmd, "bit") == 0 && parsed >= 2) {
        if (strcasecmp(arg1, "clear") == 0) {
            dalyBmsSim.clearAllProtections();
        } else if (strcasecmp(arg1, "alarm") == 0 && parsed >= 3) {
            int idx = atoi(arg2);
            bool on = parsed >= 4 ? (atoi(arg3) != 0) : true;
            if (idx >= 0 && idx < 64) dalyBmsSim.setProtectionFlag((uint8_t)idx, on);
        }
    } else if (strcasecmp(cmd, "autoprot") == 0 && parsed >= 2) {
        bool on = bms_parse_bool(arg1);
        dalyBmsSim.setAutoProtectEnabled(on);
        Serial.printf("[CLI] Real-time threshold protection set to: %s\n", on ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "chgmos") == 0 && parsed >= 2) {
        bool on = bms_parse_bool(arg1);
        dalyBmsSim.toggleChargeMOS(on);
        Serial.printf("[CLI] Charge MOS set to: %s\n", on ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "dsgmos") == 0 && parsed >= 2) {
        bool on = bms_parse_bool(arg1);
        dalyBmsSim.toggleDischargeMOS(on);
        Serial.printf("[CLI] Discharge MOS set to: %s\n", on ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "balmos") == 0 && parsed >= 2) {
        bool on = bms_parse_bool(arg1);
        dalyBmsSim.setBalancerEnabled(on);
        Serial.printf("[CLI] Balance MOS set to: %s\n", on ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "balsim") == 0) {
        if (parsed < 2 || bms_parse_bool(arg1) || strcasecmp(arg1, "start") == 0) {
            dalyBmsSim.startBalancing(true);
            Serial.printf("[CLI] Cell-Drift + Balancing started (%us)\n", (unsigned)dalyBmsSim.bal_duration_s);
        } else {
            dalyBmsSim.stopBalancing();
            Serial.println("[CLI] Balancing stopped");
        }
    } else if (strcasecmp(cmd, "set") == 0 && parsed >= 2) {
        if (strcasecmp(arg1, "cellstring") == 0 && parsed >= 3) {
            int count = atoi(arg2);
            if (count > 0 && count <= 48) {
                dalyBmsSim.writeRegister(0x0103, (uint16_t)count);
                dalyBmsSim.writeRegister(0x00C0, (uint16_t)count);
                dalyBmsSim.writeRegister(0x00CE, (uint16_t)count);
                dalyBmsSim.updateCalculatedFields();
                Serial.printf("[CLI] Cell count set to %d\n", count);
            } else {
                Serial.println("[CLI] Invalid cell count (1-48)");
            }
        } else if (strcasecmp(arg1, "baltime") == 0 && parsed >= 3) {
            dalyBmsSim.setBalDuration((uint16_t)atoi(arg2));
            Serial.printf("[CLI] Balancing duration set to %u s\n", (unsigned)dalyBmsSim.bal_duration_s);
        } else if (strcasecmp(arg1, "celldiff") == 0 && parsed >= 3) {
            int mv = atoi(arg2);
            if (mv >= 0 && mv <= 2000) {
                dalyBmsSim.setCellDiffMv((uint16_t)mv);
                Serial.printf("[CLI] Cell diff set to %d mV\n", mv);
            }
        } else if (strcasecmp(arg1, "current") == 0 && parsed >= 3) {
            float a = (float)atof(arg2);
            dalyBmsSim.setPackCurrent(a);
            Serial.printf("[CLI] Pack current set to %.2f A\n", a);
        } else if (strcasecmp(arg1, "capacity") == 0 && parsed >= 3) {
            float ah = (float)atof(arg2);
            dalyBmsSim.nominal_capacity_mah = (uint32_t)roundf(ah * 1000.0f);
            dalyBmsSim.writeRegister(0x0080, (uint16_t)roundf(ah * 10.0f));
            dalyBmsSim.writeRegister(0x0109, (uint16_t)((dalyBmsSim.nominal_capacity_mah >> 16) & 0xFFFF));
            dalyBmsSim.writeRegister(0x010A, (uint16_t)(dalyBmsSim.nominal_capacity_mah & 0xFFFF));
            uint64_t tot_mah64 = (uint64_t)dalyBmsSim.readRegister(0x0033) * (uint64_t)dalyBmsSim.nominal_capacity_mah;
            uint32_t tot_mah = (tot_mah64 > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)tot_mah64;
            dalyBmsSim.writeRegister(0x010D, (uint16_t)((tot_mah >> 16) & 0xFFFF));
            dalyBmsSim.writeRegister(0x010E, (uint16_t)(tot_mah & 0xFFFF));
            dalyBmsSim.writeRegister(0x010F, (uint16_t)((tot_mah >> 16) & 0xFFFF));
            dalyBmsSim.writeRegister(0x0110, (uint16_t)(tot_mah & 0xFFFF));
            dalyBmsSim.updateCalculatedFields();
            Serial.printf("[CLI] Capacity set to %.2f Ah\n", ah);
        } else if (strcasecmp(arg1, "tempnum") == 0 && parsed >= 3) {
            int cnt = atoi(arg2);
            if (cnt >= 0 && cnt <= 4) {
                dalyBmsSim.ntc_count = (uint8_t)cnt;
                dalyBmsSim.writeRegister(0x0086, (uint16_t)cnt);
                dalyBmsSim.writeRegister(0x0106, (uint16_t)cnt);
                dalyBmsSim.updateCalculatedFields();
                Serial.printf("[CLI] Pack NTC count set to %d\n", cnt);
            } else {
                Serial.println("[CLI] Invalid NTC count (0-4)");
            }
        } else if (strcasecmp(arg1, "temp") == 0 && parsed >= 4) {
            float deg = (float)atof(arg3);
            if (strcasecmp(arg2, "mos") == 0) {
                dalyBmsSim.setMosTemp(deg);
                Serial.printf("[CLI] MOS Temp set to %.1f C\n", deg);
            } else if (arg2[0] == 't' || arg2[0] == 'T') {
                int idx = atoi(arg2 + 1);
                dalyBmsSim.setPackTemp((uint8_t)idx, deg);
                Serial.printf("[CLI] T%d Temp set to %.1f C\n", idx, deg);
            } else {
                Serial.println("[CLI] Usage: set temp <mos|t1|t2...> <C>");
            }
        } else if (strcasecmp(arg1, "cell") == 0 && parsed >= 4) {
            int idx = atoi(arg2);
            float v = (float)atof(arg3);
            if (idx > 0 && idx <= 48 && v > 0) dalyBmsSim.setCellVoltage((uint8_t)idx, v);
        } else if (strcasecmp(arg1, "vcell") == 0 && parsed >= 3) {
            dalyBmsSim.setAllCellVoltages((float)atof(arg2));
        } else if (strcasecmp(arg1, "soc") == 0 && parsed >= 3) {
            int s = atoi(arg2);
            if (s >= 0 && s <= 100) {
                dalyBmsSim.setSOC((uint8_t)s);
                Serial.printf("[CLI] SoC set to %d%%\n", s);
            }
        } else if (strcasecmp(arg1, "cycles") == 0 && parsed >= 3) {
            uint16_t cyc = (uint16_t)constrain(atoi(arg2), 0, 65535);
            dalyBmsSim.writeRegister(0x0033, cyc);
            uint64_t tot_mah64 = (uint64_t)cyc * (uint64_t)dalyBmsSim.nominal_capacity_mah;
            uint32_t tot_mah = (tot_mah64 > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)tot_mah64;
            dalyBmsSim.writeRegister(0x010D, (uint16_t)((tot_mah >> 16) & 0xFFFF));
            dalyBmsSim.writeRegister(0x010E, (uint16_t)(tot_mah & 0xFFFF));
            dalyBmsSim.writeRegister(0x010F, (uint16_t)((tot_mah >> 16) & 0xFFFF));
            dalyBmsSim.writeRegister(0x0110, (uint16_t)(tot_mah & 0xFFFF));
            dalyBmsSim.updateCalculatedFields();
            Serial.printf("[CLI] Cycles set to %u\n", (unsigned)cyc);
        } else if (strcasecmp(arg1, "dalyproto") == 0 && parsed >= 3) {
            if (strcasecmp(arg2, "auto") == 0 || strcasecmp(arg2, "dual") == 0 || strcmp(arg2, "0") == 0) {
                dalyBmsSim.protocol_mode = DALY_PROTO_AUTO;
            } else if (strcasecmp(arg2, "modbus") == 0 || strcasecmp(arg2, "v2") == 0 || strcmp(arg2, "1") == 0) {
                dalyBmsSim.protocol_mode = DALY_PROTO_MODBUS;
            } else if (strcasecmp(arg2, "classic") == 0 || strcasecmp(arg2, "v1") == 0 || strcasecmp(arg2, "a5") == 0 || strcmp(arg2, "2") == 0) {
                dalyBmsSim.protocol_mode = DALY_PROTO_CLASSIC;
            } else {
                Serial.println("[CLI] Usage: set dalyproto <auto|modbus|classic>");
                return;
            }
            dalyBmsSim.markSettingsDirty();
            const char* pName = (dalyBmsSim.protocol_mode == DALY_PROTO_MODBUS) ? "Modbus V2"
                              : (dalyBmsSim.protocol_mode == DALY_PROTO_CLASSIC) ? "Classic V1 (A5)"
                              : "Auto (Dual)";
            Serial.printf("[CLI] Daly protocol set to: %s\n", pName);
        } else if (strcasecmp(arg1, "errcnt") == 0) {
            Serial.println("[CLI] Note: Daly protocol only supports cycle counter ('set cycles <N>').");
        } else {
            Serial.println("[CLI] Unknown set parameter. Options: cellstring, vcell, cell, celldiff, current, soc, capacity, cycles, tempnum, temp");
        }
    } else if (strcasecmp(cmd, "test") == 0 && parsed >= 2) {
        if (strcasecmp(arg1, "alarmbit") == 0) {
            alarm_test_mode = true;
            Serial.println("[CLI] Entered Interactive Alarm Test Mode (0-63, +, -, c, x).");
        } else if (strcasecmp(arg1, "balsim") == 0) {
            bool on = !dalyBmsSim.isBalancerEnabled();
            if (on) dalyBmsSim.startBalancing(true);
            else dalyBmsSim.stopBalancing();
            Serial.printf("[CLI] Balance simulation toggled to: %s\n", on ? "ON" : "OFF");
        }
    } else if (strcasecmp(cmd, "log") == 0 && parsed >= 2) {
        if (strcasecmp(arg1, "all") == 0 || strcmp(arg1, "2") == 0) {
            protocol_log_level = 2;
            Serial.println("[CLI] Protocol logging set to ALL (Verbose).");
        } else if (bms_parse_bool(arg1) || strcasecmp(arg1, "normal") == 0) {
            protocol_log_level = 1;
            Serial.println("[CLI] Protocol logging set to NORMAL (Heartbeats hidden).");
        } else if (strcasecmp(arg1, "off") == 0 || strcmp(arg1, "0") == 0 || strcasecmp(arg1, "false") == 0) {
            protocol_log_level = 0;
            Serial.println("[CLI] Protocol logging DISABLED.");
        } else {
            Serial.println("[CLI] Usage: log <off|on|all>");
        }
    } else if (strcasecmp(cmd, "sim") == 0 && parsed >= 2) {
        if (strcasecmp(arg1, "preset") == 0 && parsed >= 3) {
            if (strcasecmp(arg2, "lfp") == 0 || strcasecmp(arg2, "lifepo4") == 0) dalyBmsSim.applyChemistryPreset(DALY_CHEMISTRY_LFP);
            else if (strcasecmp(arg2, "nmc") == 0 || strcasecmp(arg2, "lion") == 0) dalyBmsSim.applyChemistryPreset(DALY_CHEMISTRY_LION);
            else if (strcasecmp(arg2, "lto") == 0) dalyBmsSim.applyChemistryPreset(DALY_CHEMISTRY_LTO);
            Serial.printf("[CLI] Chemistry preset '%s' applied (kept %uS / %.1f Ah).\n",
                arg2, (unsigned)dalyBmsSim.getCellCount(), dalyBmsSim.nominal_capacity_mah / 1000.0f);
        } else if (strcasecmp(arg1, "save") == 0) {
            dalyBmsSim.saveSettingsToNVS();
            Serial.println("[CLI] Current Daly state saved to NVS.");
        } else if (strcasecmp(arg1, "reset") == 0) {
            dalyBmsSim.resetToFactoryDefaults();
            dalyBmsSim.clearSettingsFromNVS();
            Serial.println("[CLI] Simulator reset to defaults! (Daly NVS cleared)");
        }
    } else {
        Serial.printf("[CLI] Unknown command '%s'. Type 'help' for menu.\n", cmd);
    }
}
