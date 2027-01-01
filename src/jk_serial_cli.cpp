#include "jk_serial_cli.h"
#include "jk_bms_simulator.h"
#include "jk_ble_bms_server.h"
#include "bms_common.h"
#include "led_indicator.h"
#include "mode_manager.h"
#include <stdlib.h>
#include <string.h>

SerialCLI* g_serialCli = nullptr;

SerialCLI::SerialCLI() : rx_index(0) {
    memset(rx_buffer, 0, sizeof(rx_buffer));
}

void SerialCLI::init() {
    Serial.println("\n==================================================");
    Serial.println("   JK BLE BMS Simulator Ready!                    ");
    Serial.println("   Type 'help' to view interactive commands.     ");
    Serial.println("==================================================\n");
    Serial.print("> ");
}

void SerialCLI::update() {
    while (Serial.available() > 0) {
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
                    if (strcasecmp(start, "json") == 0) {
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

void SerialCLI::printHelp() {
    Serial.println("\n----------------- JK BMS SIMULATOR CLI COMMANDS -----------------");
    Serial.println("  status             : Show current telemetry & protection state (cockpit)");
    Serial.println("  chgmos <on/off>    : Turn Charge MOS on/off");
    Serial.println("  dsgmos <on/off>    : Turn Discharge MOS on/off");
    Serial.println("  balmos <on/off>    : Turn Balance MOS on/off");
    Serial.println("  autoprot <on/off>  : Enable/disable live threshold protection");
    Serial.println("  set cellstring <N> : Set number of cells (1-32)");
    Serial.println("  set celldiff <mV>  : Spread cells by <mV> delta");
    Serial.println("  set current <A>    : Set pack current in Amps");
    Serial.println("  set capacity <Ah>  : Set nominal capacity in Ah");
    Serial.println("  set cycles <N>     : Set cycle count (0-65535, saved to NVS)");
    Serial.println("  set tempnum <N>    : Set number of temperature sensors (0-4)");
    Serial.println("  set temp <mos|t1..>: Set temperature for specific sensor");
    Serial.println("  set jkproto <mode> : Switch JK protocol (modern | legacy)");
    Serial.println("  test alarmbit      : Show JK alarm test instructions");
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

void SerialCLI::printInfo() {
    Serial.println("\n--- HARDWARE & SYSTEM INFO ---");
    Serial.printf("  MCU              : %s @ %d MHz\n", ESP.getChipModel(), ESP.getCpuFreqMHz());
    Serial.printf("  Free Heap        : %u bytes (Min Free: %u bytes)\n", ESP.getFreeHeap(), ESP.getMinFreeHeap());
    Serial.printf("  WS2812B LED      : GPIO %d\n", LED_PIN);
    Serial.printf("  BLE Device Name  : jK-vBMS\n");
    Serial.printf("  BLE Status       : %s\n", bleBmsServer.isConnected() ? "CONNECTED" : "ADVERTISING");
    Serial.printf("  BLE Streaming    : %s\n", bmsSim.isStreamingActive() ? "ACTIVE (Record 0x02)" : "STOPPED");
    Serial.printf("  BLE Password     : %s\n", bmsSim.getPassword());
    Serial.println("-------------------------------\n");
}

void SerialCLI::printStatus() {
    statusLed.triggerActivity(0xFF00FF, 100);
    Serial.printf("\n================ LIVE BMS TELEMETRY STATUS (%dS) ================\n", bmsSim.cell_count);
    Serial.printf(" Pack Voltage : %6.3f V   |  Pack Current : %+7.2f A\n", bmsSim.getTotalVoltage(), bmsSim.getPackCurrent());
    Serial.printf(" SOC          : %3d %%       |  Cycles       : %lu\n", bmsSim.getSOC(), (unsigned long)bmsSim.cycle_count);
    Serial.printf(" MOS Temp     : %5.1f C    |  Pack Temp 1  : %5.1f C\n", bmsSim.getMosTemp(), bmsSim.getPackTemp(1));
    Serial.printf(" Charge MOS   : %-3s       |  Discharge MOS: %-3s\n", bmsSim.isChgMosActive() ? "ON" : "OFF", bmsSim.isDsgMosActive() ? "ON" : "OFF");
    Serial.printf(" Balancer     : %-3s       |  Protections  : 0x%08X\n", bmsSim.isBalancerEnabled() ? "ON" : "OFF", bmsSim.getProtections());

    uint32_t prot = bmsSim.getProtections();
    if (prot != 0) {
        Serial.print(" Active Alarms: ");
        if (prot & JK_PROT_WIRE_RES) Serial.print("[Wire Resistance] ");
        if (prot & JK_PROT_MOS_OTP) Serial.print("[MOS Overtemp] ");
        if (prot & JK_PROT_CELL_COUNT_ERR) Serial.print("[Cell Count Err] ");
        if (prot & JK_PROT_FULL_CHARGED) Serial.print("[Fully Charged] ");
        if (prot & JK_PROT_PACK_OVP) Serial.print("[Pack OVP] ");
        if (prot & JK_PROT_CHG_OCP) Serial.print("[Charge OCP] ");
        if (prot & JK_PROT_CHG_SHORT) Serial.print("[Charge Short] ");
        if (prot & JK_PROT_CHG_OTP) Serial.print("[Charge OTP] ");
        if (prot & JK_PROT_CHG_UTP) Serial.print("[Charge UTP] ");
        if (prot & JK_PROT_COPROC_ERR) Serial.print("[CPU AUX Err] ");
        if (prot & JK_PROT_CELL_UVP) Serial.print("[Cell UVP] ");
        if (prot & JK_PROT_PACK_UVP) Serial.print("[Pack UVP] ");
        if (prot & JK_PROT_DSG_OCP) Serial.print("[Discharge OCP] ");
        if (prot & JK_PROT_DSG_SHORT) Serial.print("[Discharge Short] ");
        if (prot & JK_PROT_DSG_OTP) Serial.print("[Discharge OTP] ");
        Serial.println();
    }

    Serial.println("\n --- CELL VOLTAGES (V) ---");
    uint8_t count = bmsSim.getCellCount();
    for (uint8_t i = 1; i <= count; i++) {
        Serial.printf(" [%02d] %5.3f   ", i, bmsSim.getCellVoltage(i));
        if (i % 4 == 0) Serial.println();
    }
    if (count % 4 != 0) Serial.println();
    Serial.println("============================================================\n");
}

void SerialCLI::printJson() {
    Serial.print("JSON:{\"bms\":\"jk\",\"cells\":[");
    uint8_t n = bmsSim.getCellCount();
    for (uint8_t i = 0; i < n; i++) {
        if (i) Serial.print(',');
        Serial.printf("%u", (unsigned)bmsSim.cell_voltages_mv[i]);
    }
    Serial.printf("],\"v\":%.2f,\"i\":%.2f,\"soc\":%u,\"cap\":%.1f,\"chem\":%u,\"tmos\":%.1f,\"temps\":[",
        bmsSim.getTotalVoltage(), bmsSim.getPackCurrent(), (unsigned)bmsSim.getSOC(),
        bmsSim.nominal_capacity_mah / 1000.0f, (unsigned)bmsSim.active_chem,
        bmsSim.getMosTemp());
    for (uint8_t i = 1; i <= bmsSim.ntc_count; i++) {
        if (i > 1) Serial.print(',');
        Serial.printf("%.1f", bmsSim.getPackTemp(i));
    }
    Serial.printf("],\"chg\":%d,\"dsg\":%d,\"bal\":%d,\"balsim\":%d,\"baltime\":%u,\"balrem\":%u,\"balmask\":\"0x%08lX\",\"log\":%u,\"autoprot\":%d,\"jkproto\":%u,\"name\":\"jK-vBMS\",\"alarm\":\"0x%08lX\",\"warn\":\"0x0\",\"cycles\":%lu,\"errcnt\":[]}\n",
        bmsSim.isChgMosActive() ? 1 : 0, bmsSim.isDsgMosActive() ? 1 : 0,
        (bmsSim.balancer_status != 0 || bmsSim.isBalancerEnabled()) ? 1 : 0, bmsSim.balsim_active ? 1 : 0,
        (unsigned)bmsSim.bal_duration_s,
        (unsigned)ceilf(bmsSim.balsim_remaining_s),
        (unsigned long)bmsSim.bal_status_mask,
        (unsigned)protocol_log_level,
        bmsSim.auto_protect_enabled ? 1 : 0,
        (bmsSim.protocol_version == PROTOCOL_LEGACY_4E57) ? 1U : 0U,
        (unsigned long)bmsSim.getProtections(),
        (unsigned long)bmsSim.cycle_count);
}

void SerialCLI::parseAndExecute(char* cmd_line) {
    if (mode_handle_global_cli(cmd_line)) return;

    char cmd[32] = {0}, arg1[32] = {0}, arg2[32] = {0}, arg3[32] = {0};
    int num_tok = sscanf(cmd_line, "%31s %31s %31s %31s", cmd, arg1, arg2, arg3);
    if (num_tok <= 0) return;

    if (strcasecmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        printHelp();
    } else if (strcasecmp(cmd, "info") == 0) {
        printInfo();
    } else if (strcasecmp(cmd, "status") == 0 || strcasecmp(cmd, "st") == 0 || strcasecmp(cmd, "cockpit") == 0) {
        printStatus();
    } else if (strcasecmp(cmd, "json") == 0) {
        printJson();
    } else if (strcasecmp(cmd, "bit") == 0 && num_tok >= 2) {
        if (strcasecmp(arg1, "clear") == 0) {
            bmsSim.clearAllProtections();
        } else if (strcasecmp(arg1, "alarm") == 0 && num_tok >= 3) {
            int idx = atoi(arg2);
            bool on = (num_tok >= 4) ? (atoi(arg3) != 0) : true;
            if (idx >= 0 && idx < 32) bmsSim.setProtectionFlag(1UL << idx, on);
        }
    } else if (strcasecmp(cmd, "autoprot") == 0 && num_tok >= 2) {
        bool on = bms_parse_bool(arg1);
        bmsSim.setAutoProtectEnabled(on);
        Serial.printf("[CLI] Real-time threshold protection set to %s\n", on ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "chgmos") == 0 && num_tok >= 2) {
        bmsSim.toggleChargeMOS(bms_parse_bool(arg1));
        Serial.printf("[CLI] Charge MOS set to %s\n", bmsSim.isChargeMOSEnabled() ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "dsgmos") == 0 && num_tok >= 2) {
        bmsSim.toggleDischargeMOS(bms_parse_bool(arg1));
        Serial.printf("[CLI] Discharge MOS set to %s\n", bmsSim.isDischargeMOSEnabled() ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "balmos") == 0 && num_tok >= 2) {
        bmsSim.setBalancerEnabled(bms_parse_bool(arg1));
        Serial.printf("[CLI] Balance MOS set to %s\n", bmsSim.isBalancerEnabled() ? "ON" : "OFF");
    } else if (strcasecmp(cmd, "balsim") == 0) {
        if (num_tok < 2 || bms_parse_bool(arg1) || strcasecmp(arg1, "start") == 0) {
            bmsSim.startBalancing(true);
            Serial.printf("[CLI] Cell-Drift + Balancing started (%us)\n", (unsigned)bmsSim.bal_duration_s);
        } else {
            bmsSim.stopBalancing();
            Serial.println("[CLI] Balancing stopped");
        }
    } else if (strcasecmp(cmd, "set") == 0 && num_tok >= 2) {
        if (strcasecmp(arg1, "cellstring") == 0 && num_tok >= 3) {
            int count = atoi(arg2);
            if (count >= 1 && count <= 32) {
                uint16_t fill_mv = (bmsSim.cell_count > 0) ? bmsSim.cell_voltages_mv[0] : 3950;
                for (int i = bmsSim.cell_count; i < count; i++) bmsSim.cell_voltages_mv[i] = fill_mv;
                bmsSim.cell_count = (uint8_t)count;
                bmsSim.setting_modified[0x1B] = true;
                bmsSim.setting_overrides[0x1B] = (uint32_t)count;
                bmsSim.updateCalculatedFields();
                Serial.printf("[CLI] Cell count set to %d\n", count);
            } else {
                Serial.println("[CLI] Invalid cell count (1-32)");
            }
        } else if (strcasecmp(arg1, "baltime") == 0 && num_tok >= 3) {
            bmsSim.setBalDuration((uint16_t)atoi(arg2));
            Serial.printf("[CLI] Balancing duration set to %u s\n", (unsigned)bmsSim.bal_duration_s);
        } else if (strcasecmp(arg1, "celldiff") == 0 && num_tok >= 3) {
            int mv = atoi(arg2);
            if (mv >= 0 && mv <= 2000) {
                bmsSim.setCellDiffMv((uint16_t)mv);
                Serial.printf("[CLI] Cell diff set to %d mV\n", mv);
            }
        } else if (strcasecmp(arg1, "current") == 0 && num_tok >= 3) {
            float amps = (float)atof(arg2);
            bmsSim.setPackCurrent(amps);
            Serial.printf("[CLI] Pack current set to %.2f A\n", amps);
        } else if (strcasecmp(arg1, "capacity") == 0 && num_tok >= 3) {
            bmsSim.nominal_capacity_mah = (uint32_t)roundf((float)atof(arg2) * 1000.0f);
            bmsSim.setting_modified[0x1F] = false;
            bmsSim.updateCalculatedFields();
            Serial.printf("[CLI] Capacity set to %.2f Ah\n", bmsSim.nominal_capacity_mah / 1000.0f);
        } else if (strcasecmp(arg1, "tempnum") == 0 && num_tok >= 3) {
            int cnt = atoi(arg2);
            if (cnt >= 0 && cnt <= 4) {
                bmsSim.ntc_count = (uint8_t)cnt;
                bmsSim.updateCalculatedFields();
                Serial.printf("[CLI] Pack NTC count set to %d\n", cnt);
            } else {
                Serial.println("[CLI] Invalid NTC count (0-4)");
            }
        } else if (strcasecmp(arg1, "temp") == 0 && num_tok >= 4) {
            float deg = (float)atof(arg3);
            if (strcasecmp(arg2, "mos") == 0) {
                bmsSim.setMosTemp(deg);
                Serial.printf("[CLI] MOS temp set to %.1f C\n", deg);
            } else if (arg2[0] == 't' || arg2[0] == 'T') {
                int idx = atoi(arg2 + 1);
                if (idx >= 1 && idx <= 5) {
                    bmsSim.setPackTemp((uint8_t)idx, deg);
                    Serial.printf("[CLI] Pack NTC %d temp set to %.1f C\n", idx, deg);
                } else {
                    Serial.println("[CLI] Invalid NTC index (t1-t5)");
                }
            } else {
                Serial.println("[CLI] Usage: set temp <mos|t1|t2...> <celsius>");
            }
        } else if (strcasecmp(arg1, "cell") == 0 && num_tok >= 4) {
            int cell_idx = atoi(arg2);
            float volts = (float)atof(arg3);
            if (cell_idx >= 1 && cell_idx <= 32 && volts > 0.0f) bmsSim.setCellVoltage((uint8_t)cell_idx, volts);
        } else if (strcasecmp(arg1, "vcell") == 0 && num_tok >= 3) {
            float volts = (float)atof(arg2);
            if (volts > 0.0f) bmsSim.setAllCellVoltages(volts);
        } else if (strcasecmp(arg1, "soc") == 0 && num_tok >= 3) {
            int s = atoi(arg2);
            if (s >= 0 && s <= 100) {
                bmsSim.setSOC((uint8_t)s);
                Serial.printf("[CLI] SoC set to %d%%\n", s);
            }
        } else if (strcasecmp(arg1, "cycles") == 0 && num_tok >= 3) {
            uint32_t cyc = (uint32_t)constrain(atoi(arg2), 0, 65535);
            bmsSim.cycle_count = cyc;
            bmsSim.updateCalculatedFields();
            Serial.printf("[CLI] Cycles set to %lu\n", (unsigned long)cyc);
        } else if (strcasecmp(arg1, "jkproto") == 0 && num_tok >= 3) {
            if (strcasecmp(arg2, "modern") == 0 || strcasecmp(arg2, "24s") == 0 || strcasecmp(arg2, "32s") == 0 || strcmp(arg2, "0") == 0) {
                bmsSim.protocol_version = (bmsSim.getCellCount() > 24) ? PROTOCOL_JK02_32S : PROTOCOL_JK02_24S;
            } else if (strcasecmp(arg2, "legacy") == 0 || strcasecmp(arg2, "4e57") == 0 || strcmp(arg2, "1") == 0 || strcmp(arg2, "2") == 0) {
                bmsSim.protocol_version = PROTOCOL_LEGACY_4E57;
            } else {
                Serial.println("[CLI] Usage: set jkproto <modern|legacy>");
                return;
            }
            bmsSim.setStreamingActive(false);
            bmsSim.markSettingsDirty();
            Serial.printf("[CLI] JK protocol set to: %s\n",
                          (bmsSim.protocol_version == PROTOCOL_LEGACY_4E57) ? "Legacy (4E 57)" : "Modern (AA 55)");
        } else if (strcasecmp(arg1, "errcnt") == 0) {
            Serial.println("[CLI] Note: JK protocol only supports cycle counter ('set cycles <N>').");
        } else {
            Serial.println("[CLI] Unknown set parameter! Options: cellstring, vcell, cell, celldiff, current, soc, capacity, cycles, tempnum, temp");
        }
    } else if (strcasecmp(cmd, "test") == 0 && num_tok >= 2) {
        if (strcasecmp(arg1, "alarmbit") == 0 || strcasecmp(arg1, "alarm") == 0) {
            Serial.println("[CLI] To test alarms on JK, use: alarm <on|off> <flag>");
            Serial.println("[CLI] Flags: wire, mos_otp, pack_ovp, chg_ocp, cell_uvp, pack_uvp, dsg_ocp...");
        } else if (strcasecmp(arg1, "balsim") == 0) {
            bool on = !bmsSim.balsim_active;
            if (on) bmsSim.startBalancing(true);
            else bmsSim.stopBalancing();
            Serial.printf("[CLI] Balance simulation toggled to: %s\n", on ? "ON" : "OFF");
        }
    } else if (strcasecmp(cmd, "log") == 0 && num_tok >= 2) {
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
    } else if (strcasecmp(cmd, "alarm") == 0 && num_tok >= 3) {
        bool active = bms_parse_bool(arg1);
        if (strcasecmp(arg2, "wire") == 0) bmsSim.setProtectionFlag(JK_PROT_WIRE_RES, active);
        else if (strcasecmp(arg2, "mos_otp") == 0) bmsSim.setProtectionFlag(JK_PROT_MOS_OTP, active);
        else if (strcasecmp(arg2, "pack_ovp") == 0) bmsSim.setProtectionFlag(JK_PROT_PACK_OVP, active);
        else if (strcasecmp(arg2, "chg_ocp") == 0) bmsSim.setProtectionFlag(JK_PROT_CHG_OCP, active);
        else if (strcasecmp(arg2, "cell_uvp") == 0) bmsSim.setProtectionFlag(JK_PROT_CELL_UVP, active);
        else if (strcasecmp(arg2, "pack_uvp") == 0) bmsSim.setProtectionFlag(JK_PROT_PACK_UVP, active);
        else if (strcasecmp(arg2, "dsg_ocp") == 0) bmsSim.setProtectionFlag(JK_PROT_DSG_OCP, active);
        else if (strcasecmp(arg2, "all") == 0) {
            if (!active) bmsSim.clearAllProtections();
            else bmsSim.setProtectionFlag(0xFFFF, true);
        }
    } else if (strcasecmp(cmd, "sim") == 0 && num_tok >= 2) {
        if (strcasecmp(arg1, "preset") == 0 && num_tok >= 3) {
            if (strcasecmp(arg2, "lfp") == 0 || strcasecmp(arg2, "lifepo4") == 0) bmsSim.applyChemistryPreset(CHEMISTRY_LFP);
            else if (strcasecmp(arg2, "nmc") == 0 || strcasecmp(arg2, "lion") == 0) bmsSim.applyChemistryPreset(CHEMISTRY_NMC);
            else if (strcasecmp(arg2, "lto") == 0) bmsSim.applyChemistryPreset(CHEMISTRY_LTO);
            Serial.printf("[CLI] Chemistry preset '%s' applied (kept %uS / %.1f Ah).\n",
                arg2, (unsigned)bmsSim.cell_count, bmsSim.nominal_capacity_mah / 1000.0f);
        } else if (strcasecmp(arg1, "save") == 0) {
            bmsSim.saveSettingsToNVS();
            Serial.println("[CLI] Current JK state saved to NVS.");
        } else if (strcasecmp(arg1, "reset") == 0) {
            bmsSim.resetToDefaults(CHEMISTRY_NMC);
            bmsSim.clearSettingsFromNVS();
            Serial.println("[CLI] Simulator reset to defaults! (JK NVS cleared)");
        }
    } else if (strcasecmp(cmd, "pass") == 0 && num_tok >= 2) {
        bmsSim.setPassword(arg1);
    } else {
        Serial.printf("[CLI] Unknown command '%s'. Type 'help' for menu.\n", cmd);
    }
}
