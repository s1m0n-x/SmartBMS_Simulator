#include "ant_serial_cli.h"
#include "ant_bms_simulator.h"
#include "bms_common.h"
#include "mode_manager.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

AntSerialCLI* g_antCli = nullptr;

void AntSerialCLI::init() {
    rx_index = 0;
    alarm_test_mode = false;
    Serial.println("[CLI] ANT Serial CLI Ready. Type 'help' for commands.");
    Serial.print("> ");
}

void AntSerialCLI::update() {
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
                    bool in_test = alarm_test_mode || warning_test_mode || bat_test_mode ||
                                   chg_test_mode || dsg_test_mode || bal_test_mode;
                    if (!in_test && strcasecmp(start, "json") == 0) {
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
            if (rx_index > 0) {
                rx_index--;
            }
        } else if (rx_index < sizeof(rx_buffer) - 1) {
            rx_buffer[rx_index++] = c;
        }
    }
}

void AntSerialCLI::printHelp() {
    Serial.println("\n----------------- ANT BMS SIMULATOR CLI COMMANDS -----------------");
    Serial.println("  status             : Show current telemetry & protection state (cockpit)");
    Serial.println("  chgmos <on/off>    : Turn Charge MOS on/off");
    Serial.println("  dsgmos <on/off>    : Turn Discharge MOS on/off");
    Serial.println("  balmos <on/off>    : Turn Balance MOS on/off");
    Serial.println("  set cellstring <N> : Set number of cells (1-32)");
    Serial.println("  set current <A>    : Set pack current in Amps");
    Serial.println("  set capacity <Ah>  : Set nominal capacity in Ah");
    Serial.println("  set cycles <N>     : Set cycle count (0-65535, saved to NVS)");
    Serial.println("  set errcnt <i|clear> [v]: Set ANT history counter [0..13] or 'clear'");
    Serial.println("  set tempnum <N>    : Set number of temperature sensors");
    Serial.println("  set temp <mos|bal|t1..>: Set temperature for specific sensor");
    Serial.println("  test alarmbit      : Enter Interactive Alarm Test Mode (Protection)");
    Serial.println("  test warnbit       : Enter Interactive Warning Test Mode (Warning)");
    Serial.println("  test batstat       : Enter Interactive Battery Status Test Mode");
    Serial.println("  test chgmos        : Enter Interactive ChgMOS Status Test Mode");
    Serial.println("  test dsgmos        : Enter Interactive DsgMOS Status Test Mode");
    Serial.println("  test balstat       : Enter Interactive Balancing Status Test Mode");
    Serial.println("  test balsim        : Toggle balance simulation");
    Serial.println("  log <off|on|all>   : 'off'=silent, 'on'=normal(no spam), 'all'=verbose");
    Serial.println("  mode <name>        : Switch active 5-in-1 mode (jbd|ant|jk|daly|mitm)");
    Serial.println("  sim preset <name>  : Apply a chemistry preset (e.g. lfp, lion)");
    Serial.println("  sim save           : Save current UI/CLI state to NVS flash");
    Serial.println("  sim reset          : Reset to defaults");
    Serial.println("  sim reset all      : Reset all 4 BMS NVS profiles");
    Serial.println("  help               : Display this help menu");
    Serial.println("-----------------------------------------------------------------\n");
}

static const char* getBatteryStatusName(uint8_t stat) {
    switch(stat) {
        case 0: return "unknown";
        case 1: return "Silent";
        case 2: return "Charge";
        case 3: return "Discharge";
        case 4: return "Standby";
        case 5: return "Error";
        default: return "-";
    }
}

static const char* getChgMosStatusName(uint8_t stat) {
    switch(stat) {
        case 0x00: return "Off";
        case 0x01: return "On";
        case 0x02: return "CellHigh";
        case 0x03: return "ChargeOverCurrent";
        case 0x04: return "BatteryFull";
        case 0x05: return "PackVoltHigh";
        case 0x06: return "BatHighTemp";
        case 0x07: return "BatHighTemp";
        case 0x08: return "CurrentError";
        case 0x09: return "OpenLine";
        case 0x0A: return "BMSHighTemp";
        case 0x0C: return "PrechargeFailure";
        case 0x0D: return "DisMosError";
        case 0x0E: return "Waiting";
        case 0x0F: return "ManualOFF";
        case 0x10: return "Level2CellHigh";
        case 0x11: return "LowTempProtect";
        case 0x12: return "CellDiffHigh";
        case 0x14: return "HardwareError";
        default: return "-";
    }
}

static const char* getDsgMosStatusName(uint8_t stat) {
    switch(stat) {
        case 0x00: return "Off";
        case 0x01: return "On";
        case 0x02: return "CellLow";
        case 0x03: return "DischargeOverCurrent";
        case 0x04: return "Level2OverCurrent";
        case 0x05: return "PackVoltHigh";
        case 0x06: return "BatHighTemp";
        case 0x07: return "BatHighTemp";
        case 0x08: return "Current";
        case 0x09: return "OpenLine";
        case 0x0A: return "BMSHighTemp";
        case 0x0B: return "ChargeMosON";
        case 0x0C: return "ShortCircuit";
        case 0x0D: return "DisMOSError";
        case 0x0E: return "PrechargeFailure";
        case 0x0F: return "ManualOFF";
        case 0x10: return "Level2CellLow";
        case 0x11: return "LowTempProtect";
        case 0x12: return "CellDiffHigh";
        case 0x13: return "HardwareError";
        default: return "-";
    }
}

static const char* getBalStatusName(uint8_t stat) {
    switch(stat) {
        case 0x00: return "Off";
        case 0x01: return "BalanceLimit";
        case 0x02: return "ChargeCellDiff";
        case 0x03: return "BalanceHighTemp";
        case 0x04: return "AutoBalance";
        case 0x05: return "ManualBalance";
        default: return "-";
    }
}

static const char* getAntAlarmName(uint8_t bit) {
    switch(bit) {
        case 0: return "SetCellType";
        case 1: return "CellHighProtect";
        case 2: return "Level2CellHighProtect";
        case 3: return "PackVoltHighProtect";
        case 4: return "CellLowProtect";
        case 5: return "Level2CellLowProtect";
        case 6: return "PackVoltLowProtect";
        case 7: return "CellDiffProtect";
        case 8: return "ChargeHighTempProtect";
        case 9: return "DisChargeHighTempProtect";
        case 10: return "MOSHighTempProtect";
        case 11: return "ChargeLowTempProtect";
        case 12: return "DisChargeLowTempProtect";
        case 13: return "ChargeOverCurrentProtect";
        case 14: return "DisChargeOverCurrentProtect";
        case 15: return "DisChargeOverCurrent2Protect";
        case 16: return "ShortCircuitProtect";
        case 17: return "ManualOFF_DischargeMOS1";
        case 18: return "ManualOFF_DischargeMOS2";
        case 19: return "ManualOFF_DischargeMOS3";
        case 20: return "ManualOFF_DischargeMOS4";
        case 21: return "ManualOFF_ChargeMOS1";
        case 22: return "ManualOFF_ChargeMOS2";
        case 23: return "ManualOFF_ChargeMOS3";
        case 24: return "ManualOFF_ChargeMOS4";
        case 25: return "OpenLine";
        case 26: return "CurrentError";
        case 27: return "DisMOSError";
        case 28: return "ChgMOSError";
        case 29: return "InternalCommError";
        case 30: return "PrechargeFaliure";
        case 31: return "Starting";
        case 32: return "(Self)Check1";
        case 33: return "(Self)Check2";
        case 34: return "ChargerConnected(CommunicationCheck)";
        case 35: return "DTU/GPS_LostProtect";
        case 36: return "App Anti-SparkOperation";
        case 37: return "SelfTest3";
        case 38: return "PleaseUpgradeFirmware";
        case 39: return "RelayPrechargeFailure";
        case 40: return "RelaySticking";
        case 41: return "DischargeFuseAbnormal";
        case 42: return "ChargingFuseAbnormal";
        case 43: return "ModuleLostConnection";
        case 44: return "AvailableTimeReached";
        case 45: return "Pre-DischargeMOSAbnormal";
        case 46: return "PrechargeMOSAbnormal";
        case 47: return "LoadShort-CircuitLockActivated";
        case 48: return "CollectionInReceiveMode";
        case 49: return "BIT49";
        case 50: return "CollectionChipInBootMode";
        default: return "Unknown/Reserved";
    }
}

static const char* __attribute__((unused)) getAntWarningName(uint8_t bit) {
    switch(bit) {
        case 0: return "CellHighWarning";
        case 1: return "PackVoltHighWarning";
        case 2: return "CellLowWarning";
        case 3: return "PackVoltLowWarning";
        case 4: return "CellDiffWarning";
        case 5: return "ChargeHighTempWarning";
        case 6: return "DisChargeHighTempWarning";
        case 7: return "ChargeLowTempWarning";
        case 8: return "DisChargeLowTempWarning";
        case 9: return "MOS_HighTempWarning";
        case 10: return "ChargeOverCurrentWarning";
        case 11: return "DisChargeOverCurrentWarning";
        case 12: return "SOC_LowLevel1Warning";
        case 13: return "SOC_LowLevel2Warning";
        case 14: return "CellVoltCheckWrong";
        case 15: return "CellNumberWrong";
        case 16: return "PrechargeFaliure";
        case 17: return "BatteryFull";
        case 18: return "Charging";
        case 19: return "Discharging";
        case 20: return "CANChargerIn";
        case 21: return "Rs485ChargeIn";
        case 22: return "ChargerIn";
        case 23: return "ChargeMOSon";
        case 24: return "DischargeMOSon";
        case 25: return "BalanceOn";
        case 26: return "Sleep";
        case 27: return "BalanceLimit";
        case 28: return "BalanceDiff";
        case 29: return "AutoBalance";
        case 30: return "BalanceHighTemp";
        case 31: return "CellPackVoltRelatedProtect";
        case 32: return "TEMP_Protect";
        case 33: return "SystemError";
        case 34: return "DTU_Lost";
        case 35: return "BalancingTest";
        case 36: return "HeatingOn";
        case 37: return "ForcedOutput";
        case 38: return "BluetoothOff";
        case 39: return "RelaysPrecharge";
        case 40: return "MOSPrechargeOn";
        case 41: return "ChgRelayOn";
        case 42: return "DsgRelayOn";
        case 43: return "OszillatorError";
        case 44: return "ForceChargeOn";
        case 45: return "DebugModeLED";
        case 46: return "AvailableTimeReached";
        case 47: return "AvailableTimeExpiringSoon";
        case 48: return "Anti-SparkOperation";
        case 49: return "LowVoltageShutdown";
        case 50: return "InternalCommunicationUnstable";
        case 51: return "AFEBalanc Error";
        case 52: return "BMSTestMode";
        case 53: return "AntaresChargerConnection";
        default: return "Unknown/Reserved";
    }
}

void AntSerialCLI::printStatus() {
    statusLed.triggerActivity(0xFF00FF, 100);
    Serial.printf("\n================ LIVE ANT TELEMETRY STATUS (%dS) ================\n", antBmsSim.getCellCount());
    
    // Cell Voltages
    Serial.println(" --- Cell Voltages (V) ---");
    for (uint8_t i = 0; i < antBmsSim.getCellCount(); i++) {
        // Mark balancing cells with '*'
        bool balancing = (antBmsSim.bal_status_mask & (1UL << i));
        Serial.printf(" [%02d] %5.3f%s  ", i + 1, antBmsSim.cell_voltages[i], balancing ? "*" : " ");
        if ((i + 1) % 4 == 0) Serial.println();
    }
    if (antBmsSim.getCellCount() % 4 != 0) Serial.println();
    
    // Overall Stats
    Serial.println(" --- Pack Stats ---");
    Serial.printf(" Voltage      : %6.3f V   |  Current      : %+7.2f A\n", antBmsSim.getTotalVoltage(), antBmsSim.getPackCurrent());
    Serial.printf(" SOC          : %3.0f %%       |  Cycles       : %u (Status: %s)\n", antBmsSim.soc, (unsigned)antBmsSim.getCycles(), getBatteryStatusName(antBmsSim.getEffectiveBatteryStatus()));
    
    // Temperatures
    Serial.println(" --- Temperatures ---");
    Serial.printf(" MOS Temp     : %5.1f C   |  BAL Temp     : %5.1f C\n", antBmsSim.mos_temp, antBmsSim.bal_temp);
    for (uint8_t i = 0; i < antBmsSim.ntc_count; i++) {
        Serial.printf(" Pack Temp %d  : %5.1f C   ", i + 1, antBmsSim.ntc_temps[i]);
        if ((i + 1) % 2 == 0) Serial.println();
    }
    if (antBmsSim.ntc_count % 2 != 0) Serial.println();
    
    // MOSFETs & Balancer
    Serial.println(" --- MOSFETs & Balancing ---");
    Serial.printf(" Charge MOS   : %-15s|  Discharge MOS: %-15s\n", getChgMosStatusName(antBmsSim.getChgMosStatus()), getDsgMosStatusName(antBmsSim.getDsgMosStatus()));
    Serial.printf(" Bal. Status  : %-15s|  Bal. Sim     : %-3s\n", getBalStatusName(antBmsSim.getBalancingStatus()), antBmsSim.isBalancerEnabled() ? "ON" : "OFF");
    
    // Alarms / Protections
    uint64_t prot = antBmsSim.getProtections();
    uint64_t warn = antBmsSim.getWarnings();
    
    if (prot != 0 || warn != 0) {
        Serial.println(" --- ACTIVE ALARMS & WARNINGS ---");
        if (prot != 0) {
            for (uint8_t i = 0; i < 64; i++) {
                if ((prot >> i) & 1ULL) {
                    Serial.printf("  [PROT Bit %02d] %s\n", i, getAntAlarmName(i));
                }
            }
        }
        if (warn != 0) {
            for (uint8_t i = 0; i < 64; i++) {
                if ((warn >> i) & 1ULL) {
                    Serial.printf("  [WARN Bit %02d] %s\n", i, getAntAlarmName(i)); // ANT uses same bit map loosely for warnings
                }
            }
        }
    }
    
    Serial.println("============================================================\n");
}

void AntSerialCLI::printJson() {
    Serial.print("JSON:{\"bms\":\"ant\",\"cells\":[");
    for (uint8_t i = 0; i < antBmsSim.cell_count; i++) {
        if (i) Serial.print(',');
        Serial.printf("%u", (unsigned)roundf(antBmsSim.cell_voltages[i] * 1000.0f));
    }
    Serial.printf("],\"v\":%.2f,\"i\":%.2f,\"soc\":%u,\"cap\":%.1f,\"chem\":%u,\"tmos\":%.1f,\"temps\":[",
        antBmsSim.getTotalVoltage(), antBmsSim.current_a, (unsigned)roundf(antBmsSim.soc),
        antBmsSim.getCapacityAh(), (unsigned)antBmsSim.active_chem,
        antBmsSim.mos_temp);
    for (uint8_t i = 0; i < antBmsSim.ntc_count; i++) {
        if (i) Serial.print(',');
        Serial.printf("%.1f", antBmsSim.ntc_temps[i]);
    }
    uint64_t prot = antBmsSim.getProtections();
    uint64_t warn = antBmsSim.getWarnings();
    Serial.printf("],\"chg\":%d,\"dsg\":%d,\"bal\":%d,\"balsim\":%d,\"baltime\":%u,\"balrem\":%u,\"balmask\":\"0x%08lX\",\"log\":%u,\"autoprot\":%d,\"name\":\"ANT-vBMS\",\"alarm\":\"0x%08lX%08lX\",\"warn\":\"0x%08lX%08lX\",\"cycles\":%u,\"errcnt\":[",
        antBmsSim.chg_mos_status == 0x01 ? 1 : 0, antBmsSim.dsg_mos_status == 0x01 ? 1 : 0,
        antBmsSim.bal_status > 0 ? 1 : 0, antBmsSim.balsim_active ? 1 : 0,
        (unsigned)antBmsSim.bal_duration_s,
        (unsigned)ceilf(antBmsSim.balsim_remaining_s),
        (unsigned long)antBmsSim.bal_status_mask,
        (unsigned)protocol_log_level,
        antBmsSim.auto_protect_enabled ? 1 : 0,
        (unsigned long)(prot >> 32), (unsigned long)(prot & 0xFFFFFFFFULL),
        (unsigned long)(warn >> 32), (unsigned long)(warn & 0xFFFFFFFFULL),
        (unsigned)antBmsSim.history_counts[14]);
    for (int i = 0; i < 14; i++) {
        if (i) Serial.print(',');
        Serial.printf("%u", (unsigned)antBmsSim.history_counts[i]);
    }
    Serial.println("]}");
}

void AntSerialCLI::parseAndExecute(char* cmd_line) {
    parseAndExecuteInner(cmd_line);
}

void AntSerialCLI::parseAndExecuteInner(char* cmd_line) {
    char cmd[32] = {0}, arg1[32] = {0}, arg2[32] = {0}, arg3[32] = {0};
    int parsed = sscanf(cmd_line, "%31s %31s %31s %31s", cmd, arg1, arg2, arg3);
    if (parsed <= 0) return;

    auto isExit  = [](const char* s) { return strcasecmp(s, "x") == 0 || strcasecmp(s, "exit") == 0; };
    auto isClear = [](const char* s) { return strcasecmp(s, "c") == 0 || strcasecmp(s, "clear") == 0; };

    // --- WARNING TEST MODE LOGIC ---
    if (warning_test_mode) {
        if (isExit(cmd)) {
            warning_test_mode = false;
            antBmsSim.clearAllWarnings();
            Serial.println("[CLI] Exited warning test mode. All warnings cleared.");
            return;
        }
        if (isClear(cmd)) {
            antBmsSim.clearAllWarnings();
            Serial.println("[CLI] All warnings cleared.");
            return;
        }
        if (isdigit((unsigned char)cmd[0])) {
            uint8_t bit_idx = (uint8_t)atoi(cmd);
            if (bit_idx < 64) {
                antBmsSim.clearAllWarnings();
                antBmsSim.setWarningFlag(bit_idx, true);
                Serial.printf("[CLI] Warning bit %d set! (%s)\n", bit_idx, getAntAlarmName(bit_idx));
            }
            return;
        }
        if (strcmp(cmd, "+") == 0 || strcmp(cmd, "-") == 0) {
            uint64_t warn = antBmsSim.getWarnings();
            uint8_t current = 255;
            for (uint8_t i = 0; i < 64; i++) {
                if ((warn >> i) & 1ULL) { current = i; break; }
            }
            if (current == 255) current = 0;
            else if (cmd[0] == '+' && current < 63) current++;
            else if (cmd[0] == '-' && current > 0) current--;
            antBmsSim.clearAllWarnings();
            antBmsSim.setWarningFlag(current, true);
            Serial.printf("[CLI] Warning bit %d set! (%s)\n", current, getAntAlarmName(current));
            return;
        }
        Serial.println("[CLI] In Warning Test Mode. Type a number (0-63), '+', '-', 'c' (clear), or 'x' (exit).");
        return;
    }

    // --- BATTERY STATUS TEST MODE ---
    if (bat_test_mode) {
        if (isExit(cmd)) { bat_test_mode = false; Serial.println("[CLI] Exited Battery test mode."); return; }
        if (isClear(cmd)) { antBmsSim.setBatteryStatusOverride(0xFF); Serial.println("[CLI] Battery Status cleared (dynamic mode)."); return; }
        if (strcmp(cmd, "+") == 0 || strcmp(cmd, "-") == 0) {
            uint8_t curr = antBmsSim.getBatteryStatusOverride() == 0xFF ? 0 : antBmsSim.getBatteryStatusOverride();
            if (cmd[0] == '+' && curr < 20) curr++; else if (cmd[0] == '-' && curr > 0) curr--;
            antBmsSim.setBatteryStatusOverride(curr);
            Serial.printf("[CLI] Battery Status set to: %d (%s)\n", curr, getBatteryStatusName(curr));
            return;
        }
        if (isdigit((unsigned char)cmd[0])) {
            uint8_t curr = (uint8_t)atoi(cmd);
            antBmsSim.setBatteryStatusOverride(curr);
            Serial.printf("[CLI] Battery Status set to: %d (%s)\n", curr, getBatteryStatusName(curr));
            return;
        }
        Serial.println("[CLI] Battery Test Mode. Type a number (0-20), '+', '-', or 'x' (exit).");
        return;
    }

    // --- CHGMOS STATUS TEST MODE ---
    if (chg_test_mode) {
        if (isExit(cmd)) { chg_test_mode = false; Serial.println("[CLI] Exited ChgMOS test mode."); return; }
        if (isClear(cmd)) { antBmsSim.setChgMosStatus(1); Serial.println("[CLI] ChgMOS Status cleared (reset to ON)."); return; }
        if (strcmp(cmd, "+") == 0 || strcmp(cmd, "-") == 0) {
            uint8_t curr = antBmsSim.getChgMosStatus();
            if (cmd[0] == '+' && curr < 20) curr++; else if (cmd[0] == '-' && curr > 0) curr--;
            antBmsSim.setChgMosStatus(curr);
            Serial.printf("[CLI] ChgMOS Status set to: %d (%s)\n", curr, getChgMosStatusName(curr));
            return;
        }
        if (isdigit((unsigned char)cmd[0])) {
            uint8_t curr = (uint8_t)atoi(cmd);
            antBmsSim.setChgMosStatus(curr);
            Serial.printf("[CLI] ChgMOS Status set to: %d (%s)\n", curr, getChgMosStatusName(curr));
            return;
        }
        Serial.println("[CLI] ChgMOS Test Mode. Type a number (0-20), '+', '-', or 'x' (exit).");
        return;
    }

    // --- DSGMOS STATUS TEST MODE ---
    if (dsg_test_mode) {
        if (isExit(cmd)) { dsg_test_mode = false; Serial.println("[CLI] Exited DsgMOS test mode."); return; }
        if (isClear(cmd)) { antBmsSim.setDsgMosStatus(1); Serial.println("[CLI] DsgMOS Status cleared (reset to ON)."); return; }
        if (strcmp(cmd, "+") == 0 || strcmp(cmd, "-") == 0) {
            uint8_t curr = antBmsSim.getDsgMosStatus();
            if (cmd[0] == '+' && curr < 20) curr++; else if (cmd[0] == '-' && curr > 0) curr--;
            antBmsSim.setDsgMosStatus(curr);
            Serial.printf("[CLI] DsgMOS Status set to: %d (%s)\n", curr, getDsgMosStatusName(curr));
            return;
        }
        if (isdigit((unsigned char)cmd[0])) {
            uint8_t curr = (uint8_t)atoi(cmd);
            antBmsSim.setDsgMosStatus(curr);
            Serial.printf("[CLI] DsgMOS Status set to: %d (%s)\n", curr, getDsgMosStatusName(curr));
            return;
        }
        Serial.println("[CLI] DsgMOS Test Mode. Type a number (0-20), '+', '-', or 'x' (exit).");
        return;
    }

    // --- BAL STATUS TEST MODE ---
    if (bal_test_mode) {
        if (isExit(cmd)) { bal_test_mode = false; Serial.println("[CLI] Exited Bal test mode."); return; }
        if (isClear(cmd)) { antBmsSim.setBalancingStatus(0); Serial.println("[CLI] Bal Status cleared (reset to OFF)."); return; }
        if (strcmp(cmd, "+") == 0 || strcmp(cmd, "-") == 0) {
            uint8_t curr = antBmsSim.getBalancingStatus();
            if (cmd[0] == '+' && curr < 20) curr++; else if (cmd[0] == '-' && curr > 0) curr--;
            antBmsSim.setBalancingStatus(curr);
            Serial.printf("[CLI] Bal Status set to: %d (%s)\n", curr, getBalStatusName(curr));
            return;
        }
        if (isdigit((unsigned char)cmd[0])) {
            uint8_t curr = (uint8_t)atoi(cmd);
            antBmsSim.setBalancingStatus(curr);
            Serial.printf("[CLI] Bal Status set to: %d (%s)\n", curr, getBalStatusName(curr));
            return;
        }
        Serial.println("[CLI] Bal Test Mode. Type a number (0-20), '+', '-', or 'x' (exit).");
        return;
    }

    // --- ALARM TEST MODE LOGIC ---
    if (alarm_test_mode) {
        if (isExit(cmd)) {
            alarm_test_mode = false;
            antBmsSim.clearAllProtections();
            Serial.println("[CLI] Exited alarm test mode. All alarms cleared.");
            return;
        }
        if (isClear(cmd) || strcmp(cmd, "0") == 0) {
            antBmsSim.clearAllProtections();
            Serial.println("[CLI] All alarms cleared.");
            return;
        }
        if (isdigit((unsigned char)cmd[0])) {
            uint8_t bit_idx = (uint8_t)atoi(cmd);
            if (bit_idx < 64) {
                antBmsSim.clearAllProtections();
                antBmsSim.setProtectionFlag(bit_idx, true);
                Serial.printf("[CLI] Alarm bit %d set! (%s)\n", bit_idx, getAntAlarmName(bit_idx));
            }
            return;
        }
        if (strcmp(cmd, "+") == 0 || strcmp(cmd, "-") == 0) {
            uint64_t prot = antBmsSim.getProtections();
            uint8_t current = 255;
            for (uint8_t i = 0; i < 64; i++) {
                if ((prot >> i) & 1ULL) { current = i; break; }
            }
            if (current == 255) current = 0;
            else if (cmd[0] == '+' && current < 63) current++;
            else if (cmd[0] == '-' && current > 0) current--;
            antBmsSim.clearAllProtections();
            antBmsSim.setProtectionFlag(current, true);
            Serial.printf("[CLI] Alarm bit %d set! (%s)\n", current, getAntAlarmName(current));
            return;
        }
        Serial.println("[CLI] In Alarm Test Mode. Type a number (0-63), '+', '-', 'c' (clear), or 'x' (exit).");
        return;
    }

    if (mode_handle_global_cli(cmd_line)) return;

    if (strcasecmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        printHelp();
    } else if (strcasecmp(cmd, "status") == 0 || strcasecmp(cmd, "st") == 0 || strcasecmp(cmd, "cockpit") == 0) {
        printStatus();
    } else if (strcasecmp(cmd, "json") == 0) {
        printJson();
    } else if (strcasecmp(cmd, "bit") == 0 && parsed >= 2) {
        if (strcasecmp(arg1, "clear") == 0) {
            antBmsSim.clearAllProtections();
            antBmsSim.clearAllWarnings();
        } else if (parsed >= 3) {
            int idx = atoi(arg2);
            bool on = parsed >= 4 ? (atoi(arg3) != 0) : true;
            if (idx >= 0 && idx < 64) {
                if (strcasecmp(arg1, "alarm") == 0) antBmsSim.setProtectionFlag((uint8_t)idx, on);
                else if (strcasecmp(arg1, "warn") == 0) antBmsSim.setWarningFlag((uint8_t)idx, on);
            }
        }
    } else if (strcasecmp(cmd, "autoprot") == 0 && parsed >= 2) {
        bool on = bms_parse_bool(arg1);
        antBmsSim.setAutoProtectEnabled(on);
        Serial.printf("[CLI] Real-time threshold protection set to: %s\n", on ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "chgmos") == 0 && parsed >= 2) {
        bool on = bms_parse_bool(arg1);
        antBmsSim.setChgMosStatus(on ? 0x01 : 0x0F);
        Serial.printf("[CLI] Charge MOS set to: %s\n", on ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "dsgmos") == 0 && parsed >= 2) {
        bool on = bms_parse_bool(arg1);
        antBmsSim.setDsgMosStatus(on ? 0x01 : 0x0F);
        Serial.printf("[CLI] Discharge MOS set to: %s\n", on ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "balmos") == 0 && parsed >= 2) {
        bool on = bms_parse_bool(arg1);
        antBmsSim.setBalancerEnabled(on);
        Serial.printf("[CLI] Balance MOS set to: %s\n", on ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "balsim") == 0) {
        if (parsed < 2 || bms_parse_bool(arg1) || strcasecmp(arg1, "start") == 0) {
            antBmsSim.startBalancing(true);
            Serial.printf("[CLI] Cell-Drift + Balancing started (%us)\n", (unsigned)antBmsSim.bal_duration_s);
        } else {
            antBmsSim.stopBalancing();
            Serial.println("[CLI] Balancing stopped");
        }
    } else if (strcasecmp(cmd, "set") == 0 && parsed >= 2) {
        if (strcasecmp(arg1, "cellstring") == 0 && parsed >= 3) {
            int count = atoi(arg2);
            if (count > 0 && count <= 32) {
                float fill_v = (antBmsSim.cell_count > 0) ? antBmsSim.cell_voltages[0] : 3.950f;
                for (uint8_t i = antBmsSim.cell_count; i < count; i++) antBmsSim.cell_voltages[i] = fill_v;
                antBmsSim.cell_count = (uint8_t)count;
                antBmsSim.settings_map[0x009A] = count & 0xFF;
                antBmsSim.settings_map[0x009B] = (count >> 8) & 0xFF;
                antBmsSim.settings_map[0x0260] = count & 0xFF;
                antBmsSim.settings_map[0x0261] = (count >> 8) & 0xFF;
                antBmsSim.syncPackVoltageLimits();
                antBmsSim.updateCalculatedFields();
                Serial.printf("[CLI] Cell count set to %d\n", count);
            } else {
                Serial.println("[CLI] Invalid cell count (1-32)");
            }
        } else if (strcasecmp(arg1, "baltime") == 0 && parsed >= 3) {
            antBmsSim.setBalDuration((uint16_t)atoi(arg2));
            Serial.printf("[CLI] Balancing duration set to %u s\n", (unsigned)antBmsSim.bal_duration_s);
        } else if (strcasecmp(arg1, "celldiff") == 0 && parsed >= 3) {
            int mv = atoi(arg2);
            if (mv >= 0 && mv <= 2000) {
                antBmsSim.setCellDiffMv((uint16_t)mv);
                Serial.printf("[CLI] Cell diff set to %d mV\n", mv);
            }
        } else if (strcasecmp(arg1, "current") == 0 && parsed >= 3) {
            float a = (float)atof(arg2);
            antBmsSim.setPackCurrent(a);
            Serial.printf("[CLI] Pack current set to %.2f A\n", a);
        } else if (strcasecmp(arg1, "capacity") == 0 && parsed >= 3) {
            float ah = (float)atof(arg2);
            antBmsSim.setCapacityAh(ah);
            Serial.printf("[CLI] Capacity set to %.2f Ah\n", antBmsSim.getCapacityAh());
        } else if (strcasecmp(arg1, "tempnum") == 0 && parsed >= 3) {
            int count = atoi(arg2);
            if (count >= 0 && count <= ANT_MAX_NTC) {
                antBmsSim.ntc_count = (uint8_t)count;
                antBmsSim.settings_map[0x0262] = (uint8_t)count;
                antBmsSim.settings_map[0x0263] = 0;
                antBmsSim.updateCalculatedFields();
                Serial.printf("[CLI] NTC count set to %d\n", count);
            } else {
                Serial.printf("[CLI] Invalid NTC count (0-%d)\n", ANT_MAX_NTC);
            }
        } else if (strcasecmp(arg1, "temp") == 0 && parsed >= 4) {
            float deg = (float)atof(arg3);
            if (strcasecmp(arg2, "mos") == 0) {
                antBmsSim.mos_temp = deg;
                antBmsSim.updateCalculatedFields();
                Serial.printf("[CLI] MOS Temp set to %.1f C\n", deg);
            } else if (strcasecmp(arg2, "bal") == 0) {
                antBmsSim.bal_temp = deg;
                antBmsSim.updateCalculatedFields();
                Serial.printf("[CLI] BAL Temp set to %.1f C\n", deg);
            } else if (arg2[0] == 't' || arg2[0] == 'T') {
                int idx = atoi(arg2 + 1);
                if (idx >= 1 && idx <= antBmsSim.ntc_count) {
                    antBmsSim.ntc_temps[idx - 1] = deg;
                    antBmsSim.updateCalculatedFields();
                    Serial.printf("[CLI] T%d Temp set to %.1f C\n", idx, deg);
                } else {
                    Serial.println("[CLI] Invalid T index");
                }
            } else {
                Serial.println("[CLI] Usage: set temp <mos|bal|t1|t2...> <C>");
            }
        } else if (strcasecmp(arg1, "cell") == 0 && parsed >= 4) {
            int idx = atoi(arg2);
            float v = (float)atof(arg3);
            if (idx > 0 && idx <= antBmsSim.getCellCount() && v > 0) antBmsSim.setCellVoltage((uint8_t)idx, v);
        } else if (strcasecmp(arg1, "vcell") == 0 && parsed >= 3) {
            antBmsSim.setAllCellVoltages((float)atof(arg2));
        } else if (strcasecmp(arg1, "soc") == 0 && parsed >= 3) {
            int s = atoi(arg2);
            if (s >= 0 && s <= 100) {
                antBmsSim.setSOC((uint8_t)s);
                Serial.printf("[CLI] SoC set to %d%%\n", s);
            }
        } else if (strcasecmp(arg1, "cycles") == 0 && parsed >= 3) {
            uint16_t cyc = (uint16_t)constrain(atoi(arg2), 0, 65535);
            antBmsSim.setCycles(cyc);
            Serial.printf("[CLI] Cycles set to %u\n", (unsigned)cyc);
        } else if (strcasecmp(arg1, "errcnt") == 0 && parsed >= 3) {
            if (strcasecmp(arg2, "clear") == 0 || strcasecmp(arg2, "reset") == 0) {
                memset(antBmsSim.history_counts, 0, 13 * sizeof(uint16_t));
                Serial.println("[CLI] All ANT protection counters cleared (0).");
            } else if (parsed >= 4) {
                int idx = atoi(arg2);
                int val = constrain(atoi(arg3), 0, 65535);
                if (idx >= 0 && idx < 14) {
                    antBmsSim.history_counts[idx] = (uint16_t)val;
                    Serial.printf("[CLI] ANT history counter [%d] set to %d\n", idx, val);
                } else {
                    Serial.println("[CLI] Invalid ANT history counter index (0-13)");
                }
            } else {
                Serial.println("[CLI] Usage: set errcnt <0-13|clear> [value]");
            }
        } else {
            Serial.println("[CLI] Unknown set parameter. Options: cellstring, vcell, cell, celldiff, current, soc, capacity, cycles, errcnt, tempnum, temp");
        }
    } else if (strcasecmp(cmd, "test") == 0 && parsed >= 2) {
        if (strcasecmp(arg1, "alarmbit") == 0) {
            alarm_test_mode = true;
            Serial.println("[CLI] Entered Interactive Alarm Test Mode (0-63, +, -, c, x).");
        } else if (strcasecmp(arg1, "warnbit") == 0) {
            warning_test_mode = true;
            Serial.println("[CLI] Entered Interactive Warning Test Mode (0-63, +, -, c, x).");
        } else if (strcasecmp(arg1, "batstat") == 0) {
            bat_test_mode = true;
            Serial.println("[CLI] Entered Interactive Battery Status Test Mode (0-20, +, -, c, x).");
        } else if (strcasecmp(arg1, "chgmos") == 0) {
            chg_test_mode = true;
            Serial.println("[CLI] Entered Interactive ChgMOS Status Test Mode (0-20, +, -, c, x).");
        } else if (strcasecmp(arg1, "dsgmos") == 0) {
            dsg_test_mode = true;
            Serial.println("[CLI] Entered Interactive DsgMOS Status Test Mode (0-20, +, -, c, x).");
        } else if (strcasecmp(arg1, "balstat") == 0) {
            bal_test_mode = true;
            Serial.println("[CLI] Entered Interactive Balancing Status Test Mode (0-20, +, -, c, x).");
        } else if (strcasecmp(arg1, "balsim") == 0) {
            bool on = !antBmsSim.isBalancerEnabled();
            if (on) antBmsSim.startBalancing(true);
            else antBmsSim.stopBalancing();
            Serial.printf("[CLI] Balance simulation toggled to: %s\n", on ? "ON" : "OFF");
        } else {
            Serial.println("[CLI] Unknown test parameter.");
        }
    } else if (strcasecmp(cmd, "log") == 0) {
        if (parsed >= 2) {
            if (strcasecmp(arg1, "all") == 0 || strcmp(arg1, "2") == 0) {
                protocol_log_level = 2;
                Serial.println("[CLI] Protocol logging set to ALL (Verbose).");
            } else if (bms_parse_bool(arg1) || strcasecmp(arg1, "normal") == 0) {
                protocol_log_level = 1;
                Serial.println("[CLI] Protocol logging set to NORMAL (Spam hidden).");
            } else if (strcasecmp(arg1, "off") == 0 || strcmp(arg1, "0") == 0 || strcasecmp(arg1, "false") == 0) {
                protocol_log_level = 0;
                Serial.println("[CLI] Protocol logging DISABLED.");
            } else {
                Serial.println("[CLI] Usage: log <off|on|all>");
            }
        } else {
            Serial.println("[CLI] Usage: log <off|on|all>");
        }
    } else if (strcasecmp(cmd, "sim") == 0 && parsed >= 2) {
        if (strcasecmp(arg1, "preset") == 0 && parsed >= 3) {
            antBmsSim.applyPreset(arg2);
            Serial.printf("[CLI] Chemistry preset '%s' applied (kept %uS / %.1f Ah).\n",
                arg2, (unsigned)antBmsSim.cell_count, antBmsSim.getCapacityAh());
        } else if (strcasecmp(arg1, "save") == 0) {
            antBmsSim.saveSettingsToNVS();
            Serial.println("[CLI] Current ANT state saved to NVS.");
        } else if (strcasecmp(arg1, "reset") == 0) {
            antBmsSim.applyPreset("default");
            antBmsSim.clearSettingsFromNVS();
            Serial.println("[CLI] Simulator reset to defaults! (ANT NVS cleared)");
        }
    } else {
        Serial.printf("[CLI] Unknown command '%s'. Type 'help' for menu.\n", cmd);
    }
}
