#include "daly_bms_simulator.h"
#include "daly_ble_server.h"
#include "bms_common.h"
#include "mode_manager.h"
#include <Preferences.h>
#include <nvs_flash.h>
#include <memory>
#include <new>
#include <string.h>

static constexpr uint32_t DALY_NVS_MAGIC = 0x444C5932UL; // "DLY2"
static constexpr uint16_t DALY_NVS_VERSION = 1;
static constexpr const char* DALY_NVS_NAMESPACE = "daly_sim";
static constexpr const char* DALY_NVS_KEY = "state";

DalyBMSSimulator* g_dalyBmsSim = nullptr;

DalyBMSSimulator::DalyBMSSimulator() : 
    cell_count(16), 
    current_ma(0), 
    soc(85.0f),
    balsim_active(false)
{
    memset(holding_registers, 0, sizeof(holding_registers));
    protection_mask = 0;
    nominal_capacity_mah = 25000;
}

DalyBMSSimulator::~DalyBMSSimulator() {}

void DalyBMSSimulator::init() {
    resetToFactoryDefaults();
    loadSettingsFromNVS();
    updateCalculatedFields();
}

void DalyBMSSimulator::setCellDiffMv(uint16_t diff_mv) {
    stopBalancing();
    if (cell_count == 0) return;
    float sum = 0.0f;
    for (int i = 0; i < cell_count; i++) sum += holding_registers[i];
    float avg = sum / cell_count;

    if (diff_mv == 0 || cell_count < 2) {
        uint16_t avg_mv = (uint16_t)roundf(avg);
        for (int i = 0; i < 48; i++) holding_registers[i] = (i < cell_count) ? avg_mv : 0;
        updateCalculatedFields();
        return;
    }

    float v_low = avg - (diff_mv * 0.5f);
    float v_high = v_low + diff_mv;
    if (v_low < 500.0f) {
        v_low = 500.0f;
        v_high = v_low + diff_mv;
    }

    for (int i = 0; i < 48; i++) {
        if (i >= cell_count) {
            holding_registers[i] = 0;
        } else if (i == 0) {
            holding_registers[i] = (uint16_t)roundf(v_low);
        } else if (i == 1) {
            holding_registers[i] = (uint16_t)roundf(v_high);
        } else {
            float frac = (float)((i * 37) % 100) / 100.0f;
            holding_registers[i] = (uint16_t)roundf(v_low + frac * diff_mv);
        }
    }
    updateCalculatedFields();
}

void DalyBMSSimulator::triggerUnbalance() {
    if (cell_count < 2) return;
    float sum = 0.0f;
    for (int i = 0; i < cell_count; i++) sum += holding_registers[i];
    float avg = sum / cell_count;

    uint16_t uvp_mv = holding_registers[0x008E];
    uint16_t ovp_mv = holding_registers[0x008C];
    float v_min_bound = (uvp_mv > 1000) ? (uvp_mv + 50.0f) : 2000.0f;
    float v_max_bound = (ovp_mv > 1500) ? (ovp_mv - 20.0f) : 4200.0f;

    static uint8_t last_min_idx = 255;
    uint8_t min_idx = (uint8_t)(esp_random() % cell_count);
    if (min_idx == last_min_idx) min_idx = (min_idx + 3) % cell_count;
    last_min_idx = min_idx;

    for (int i = 0; i < 48; i++) {
        if (i >= cell_count) {
            holding_registers[i] = 0;
        } else if (i == min_idx) {
            holding_registers[i] = (uint16_t)roundf(constrain(avg - 45.0f, v_min_bound, v_max_bound));
        } else {
            float jitter_mv = 8.0f + (float)(esp_random() % 31);
            holding_registers[i] = (uint16_t)roundf(constrain(avg + jitter_mv, v_min_bound, v_max_bound));
        }
    }
}

void DalyBMSSimulator::setBalDuration(uint16_t sec) {
    if (sec < 5) sec = 5;
    if (sec > 3600) sec = 3600;
    bal_duration_s = sec;
    if (balsim_active) balsim_remaining_s = (float)bal_duration_s;
}

void DalyBMSSimulator::setBalancerEnabled(bool en) {
    bal_force_on = en;
    if (!en && balsim_active) {
        stopBalancing();
    }
    holding_registers[0x00CF] = en ? 1 : 0;
    holding_registers[0x0119] = en ? 1 : 0;
    if (en && !balsim_active) {
        holding_registers[0x0034] = 1;
        bal_status = (cell_count >= 48) ? 0xFFFFFFFFFFFFULL : ((1ULL << cell_count) - 1ULL);
    } else if (!en) {
        holding_registers[0x0034] = 0;
        bal_status = 0;
    }
    updateCalculatedFields();
}

void DalyBMSSimulator::startBalancing(bool createDrift) {
    if (!balsim_has_backup) {
        for (int i = 0; i < 48; i++) cell_voltages_backup[i] = holding_registers[i];
        balsim_has_backup = true;
    }
    if (createDrift) {
        triggerUnbalance();
    }
    uint16_t min_v = 0xFFFF, max_v = 0;
    for (int i = 0; i < 48; i++) {
        bal_cell_float[i] = (float)holding_registers[i];
        if (i < cell_count) {
            if (holding_registers[i] < min_v) min_v = holding_registers[i];
            if (holding_registers[i] > max_v) max_v = holding_registers[i];
        }
    }
    uint16_t acc_mv = (holding_registers[0x00A4] >= 5 && holding_registers[0x00A4] <= 200) ? holding_registers[0x00A4] : 10;
    if (max_v > min_v + acc_mv) {
        balsim_active = true;
        balsim_remaining_s = (float)bal_duration_s;
        holding_registers[0x0034] = 1;
    } else {
        stopBalancing();
    }
    updateCalculatedFields();
}

void DalyBMSSimulator::stopBalancing() {
    bool wasActive = balsim_active || balsim_has_backup;
    balsim_active = false;
    balsim_remaining_s = 0.0f;
    if (balsim_has_backup) {
        for (int i = 0; i < 48; i++) holding_registers[i] = cell_voltages_backup[i];
        balsim_has_backup = false;
    }
    if (bal_force_on) {
        holding_registers[0x0034] = 1;
        bal_status = (cell_count >= 48) ? 0xFFFFFFFFFFFFULL : ((1ULL << cell_count) - 1ULL);
    } else {
        holding_registers[0x0034] = 0;
        bal_status = 0;
    }
    if (wasActive) updateCalculatedFields();
}

void DalyBMSSimulator::update(uint32_t delta_ms) {
    if (delta_ms > 200) delta_ms = 200;
    if (balsim_active) {
        float acc_mv = (holding_registers[0x00A4] >= 5 && holding_registers[0x00A4] <= 200) ? (float)holding_registers[0x00A4] : 10.0f;
        float min_v = 65535.0f;
        float max_v = 0.0f;
        for (int i = 0; i < cell_count; i++) {
            if (bal_cell_float[i] < min_v) min_v = bal_cell_float[i];
            if (bal_cell_float[i] > max_v) max_v = bal_cell_float[i];
        }

        bool all_balanced = ((max_v - min_v) <= acc_mv);
        float dt = delta_ms / 1000.0f;

        if (all_balanced || balsim_remaining_s <= dt) {
            balsim_active = false;
            balsim_remaining_s = 0.0f;
            if (balsim_has_backup) {
                for (int i = 0; i < 48; i++) holding_registers[i] = cell_voltages_backup[i];
                balsim_has_backup = false;
            }
            if (bal_force_on) {
                holding_registers[0x0034] = 1;
                bal_status = (cell_count >= 48) ? 0xFFFFFFFFFFFFULL : ((1ULL << cell_count) - 1ULL);
            } else {
                holding_registers[0x0034] = 0;
                bal_status = 0;
            }
            Serial.println("[DALY SIM] Balancing completed. Previous cell values restored.");
        } else {
            int balance_candidates[48];
            int candidate_count = 0;
            float excess_sum = 0.0f;
            for (int i = 0; i < cell_count; i++) {
                if (bal_cell_float[i] > min_v + acc_mv) {
                    balance_candidates[candidate_count++] = i;
                    excess_sum += (bal_cell_float[i] - (min_v + acc_mv));
                }
            }

            for (int i = 0; i < candidate_count; i++) {
                for (int j = i + 1; j < candidate_count; j++) {
                    if (bal_cell_float[balance_candidates[j]] > bal_cell_float[balance_candidates[i]]) {
                        int temp = balance_candidates[i];
                        balance_candidates[i] = balance_candidates[j];
                        balance_candidates[j] = temp;
                    }
                }
            }

            int max_balance = (candidate_count > 4) ? 4 : candidate_count;
            float step_per_cell = 0.0f;
            if (max_balance > 0 && balsim_remaining_s > 0.05f) {
                float by_sum = (excess_sum * (dt / balsim_remaining_s)) / (float)max_balance;
                float by_max = ((max_v - (min_v + acc_mv)) * (dt / balsim_remaining_s));
                step_per_cell = (by_sum > by_max) ? by_sum : by_max;
            }
            balsim_remaining_s -= dt;

            bal_status = 0;
            for (int i = 0; i < max_balance; i++) {
                int cell_idx = balance_candidates[i];
                bal_cell_float[cell_idx] -= step_per_cell;
                if (bal_cell_float[cell_idx] < min_v + acc_mv) bal_cell_float[cell_idx] = min_v + acc_mv;
                holding_registers[cell_idx] = (uint16_t)roundf(bal_cell_float[cell_idx]);
                bal_status |= (1ULL << cell_idx);
            }
            holding_registers[0x0034] = 1;
        }
    } else if (bal_force_on) {
        holding_registers[0x0034] = 1;
        bal_status = (cell_count >= 48) ? 0xFFFFFFFFFFFFULL : ((1ULL << cell_count) - 1ULL);
    } else {
        holding_registers[0x0034] = 0;
        bal_status = 0;
    }

    updateCalculatedFields();

    if (nvs_dirty && (millis() - nvs_dirty_ms >= 400)) {
        saveSettingsToNVS();
    }

    if (protection_mask != 0) {
        statusLed.setState(LED_STATE_ALARM);
    } else {
        statusLed.setState(dalyBleServer.isConnected() ? LED_STATE_CONNECTED : LED_STATE_ADV);
    }
}

void DalyBMSSimulator::writeRegister(uint16_t reg, uint16_t val) {
    if (reg < 1024) {
        holding_registers[reg] = val;
        
        // Intercept writes to Settings to update internal simulator state
        if (reg == 0x0083 || reg == 0x0103) { // Board 1 cell count
            if (val > 0 && val <= 48) {
                cell_count = val;
                
                // Initialize any newly added cells if count increased, and clear unused ones
                float cv = readRegister(0) / 1000.0f;
                if (cv < 1.0f) cv = 3.7f;
                for (int i = 1; i <= cell_count; i++) {
                    if (readRegister(i - 1) == 0) {
                        setCellVoltage(i, cv);
                    }
                }
                for (int i = cell_count + 1; i <= 48; i++) {
                    setCellVoltage(i, 0.0f);
                }
                
                // Keep the other protocol's register in sync
                if (reg == 0x0083) holding_registers[0x0103] = val;
                else holding_registers[0x0083] = val;
                
                // Also update the status register & scale pack OVP/UVP limits!
                holding_registers[0x0031] = val; // D2 status cell count
                if (holding_registers[0x008B] > 0) holding_registers[0x008F] = holding_registers[0x0138] = (uint16_t)((val * (uint32_t)holding_registers[0x008B]) / 100);
                if (holding_registers[0x008C] > 0) holding_registers[0x0090] = holding_registers[0x0139] = (uint16_t)((val * (uint32_t)holding_registers[0x008C]) / 100);
                if (holding_registers[0x008D] > 0) holding_registers[0x0091] = holding_registers[0x013C] = (uint16_t)((val * (uint32_t)holding_registers[0x008D]) / 100);
                if (holding_registers[0x008E] > 0) holding_registers[0x0092] = holding_registers[0x013D] = (uint16_t)((val * (uint32_t)holding_registers[0x008E]) / 100);
            }
        }
        else if (reg == 0x00A7 || reg == 0x0116) { // SOC setting (0.1%)
            if (val <= 1000) {
                soc = (val / 10.0f);
                soc_override_active = true;
            }
            if (reg == 0x00A7) holding_registers[0x0116] = val;
            else holding_registers[0x00A7] = val;
        }
        else if (reg == 0x00CF) { // Balancer toggle
            holding_registers[0x0119] = val; // Sync P81
            bal_force_on = (val != 0);
            holding_registers[0x0034] = bal_force_on ? 1 : 0;
        }
        else if (reg == 0x0119) { // Active Balance Switch
            holding_registers[0x00CF] = val; // Sync D2
            bal_force_on = (val != 0);
            holding_registers[0x0034] = bal_force_on ? 1 : 0;
        }
        else if (reg == 0x00F1 && val != 0) { // Factory data reset
            resetToFactoryDefaults();
            clearSettingsFromNVS();
        }
        else if (reg == 0x0121) {
            holding_registers[0x00A5] = val; // Sync D2 Chg MOS setting
            holding_registers[0x0035] = val; // Immediate Dash update D2
            holding_registers[0x0052] = val; // Immediate Dash update P81
        }
        else if (reg == 0x0122) {
            holding_registers[0x00A6] = val; // Sync D2 Dsg MOS setting
            holding_registers[0x0036] = val; // Immediate Dash update D2
            holding_registers[0x0053] = val; // Immediate Dash update P81
        }
        else if (reg == 0x00A5) {
            holding_registers[0x0121] = val; // Sync P81 Chg MOS setting
            holding_registers[0x0035] = val; // Immediate Dash update D2
            holding_registers[0x0052] = val; // Immediate Dash update P81
        }
        else if (reg == 0x00A6) {
            holding_registers[0x0122] = val; // Sync P81 Dsg MOS setting
            holding_registers[0x0036] = val; // Immediate Dash update D2
            holding_registers[0x0053] = val; // Immediate Dash update P81
        }
        else {
            // Table-driven D2 (0x008B..0x00A2) <-> P81 (0x0130..0x015E) threshold pair mirror
            static constexpr struct { uint16_t d2; uint16_t p81; } kSyncPairs[] = {
                {0x008B, 0x0130}, {0x008C, 0x0131}, {0x008D, 0x0134}, {0x008E, 0x0135},
                {0x008F, 0x0138}, {0x0090, 0x0139}, {0x0091, 0x013C}, {0x0092, 0x013D},
                {0x0093, 0x0140}, {0x0094, 0x0141}, {0x0095, 0x0144}, {0x0096, 0x0145},
                {0x0097, 0x014A}, {0x0098, 0x014B}, {0x0099, 0x014E}, {0x009A, 0x014F},
                {0x009B, 0x0152}, {0x009C, 0x0153}, {0x009D, 0x0156}, {0x009E, 0x0157},
                {0x00A0, 0x015A}, {0x00A2, 0x015E}
            };
            for (size_t i = 0; i < sizeof(kSyncPairs) / sizeof(kSyncPairs[0]); i++) {
                if (reg == kSyncPairs[i].d2) { holding_registers[kSyncPairs[i].p81] = val; break; }
                if (reg == kSyncPairs[i].p81) { holding_registers[kSyncPairs[i].d2] = val; break; }
            }
        }
    }
}

uint16_t DalyBMSSimulator::readRegister(uint16_t reg) const {
    if (reg < 1024) return holding_registers[reg];
    return 0;
}

void DalyBMSSimulator::resetToFactoryDefaults() {
    memset(holding_registers, 0, sizeof(holding_registers));
    cell_count = 16;
    ntc_count = 2;
    current_ma = 0;
    protection_mask = 0;
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    auto_protect_enabled = true;
    nominal_capacity_mah = 25000;
    soc = 85.0f;
    soc_override_active = true;
    bal_force_on = false;
    balsim_active = false;
    balsim_has_backup = false;
    bal_duration_s = 45;
    balsim_remaining_s = 0.0f;
    bal_status = 0;

    // Static hardware, current, temperature, string, and password registers
    writeRegister(0x0080, 250);   // 25.0 Ah (0.1 Ah)
    writeRegister(0x0082, 1);     // 1 Acquisition board
    writeRegister(0x0083, cell_count);
    writeRegister(0x0086, ntc_count);
    writeRegister(0x008A, 3600);  // Sleep wait 3600s
    writeRegister(0x0093, 30450); // Chg OC Warn 45A
    writeRegister(0x0094, 30500); // Chg OC Protect 50A
    writeRegister(0x0095, 29100); // Dsg OC Warn -90A
    writeRegister(0x0096, 29000); // Dsg OC Protect -100A
    // Unified Temp Limits (+40 offset): Chg OTP 55/50C, Chg UTP -5/0C, Dsg OTP 65/55C, Dsg UTP -15/-10C
    writeRegister(0x0097, 90);    // Chg OT Warn 50C
    writeRegister(0x0098, 95);    // Chg OT Protect 55C
    writeRegister(0x0099, 40);    // Chg UT Warn 0C
    writeRegister(0x009A, 35);    // Chg UT Protect -5C
    writeRegister(0x009B, 100);   // Dsg OT Warn 60C
    writeRegister(0x009C, 105);   // Dsg OT Protect 65C
    writeRegister(0x009D, 30);    // Dsg UT Warn -10C
    writeRegister(0x009E, 25);    // Dsg UT Protect -15C
    writeRegister(0x009F, 300);
    writeRegister(0x00A0, 800);
    writeRegister(0x00A1, 50);
    writeRegister(0x00A2, 15);
    writeRegister(0x00A4, 10);    // Balance diff 10 mV
    writeRegister(0x00A5, 1);     // Charge MOS ON
    writeRegister(0x00A6, 1);     // Discharge MOS ON
    writeRegister(0x00A8, 87);    // Fan On 47C
    writeRegister(0x00C0, cell_count);
    writeRegister(0x00CE, cell_count);
    writeRegister(0x00CF, 0);     // Balance switch OFF
    writeRegister(0x00D0, 10);    // Balance current 1.0A
    writeRegister(0x00E4, 40);
    writeRegister(0x00E7, 40);
    writeRegister(0x0031, cell_count);
    writeRegister(0x0033, 42);    // 42 Cycles

    writeString(0x00C9, "123456", 6);
    writeStringReversed(0x00A9, "HW-ESP32 Rev X", 16);
    writeStringReversed(0x00A9 + 8, "Daly-Sim FW1.0", 16);
    writeString(0x00A9 + 16, "20260700", 16);
    writeString(0x0057, "DL-123456789", 16);

    writeString(0x0178, "HW-ESP32 Rev X", 14);
    writeString(0x017F, "Daly-Sim FW1.0", 14);
    writeString(0x018D, "DL-123456789", 28);
    writeString(0x019B, "20260700", 28);

    writeRegister(0x0220, 0xFFFF); writeRegister(0x0221, 0xFFFF);
    writeRegister(0x0222, 0xFFFF); writeRegister(0x0223, 0xFFFF);
    writeRegister(0x0224, 0xFFFF); writeRegister(0x0225, 0xFFFF);
    writeRegister(0x0226, 0x0000);
    writeRegister(0x0228, 3000);
    writeRegister(0x022A, 3000);
    writeRegister(0x024B, 0x00AA);
    writeRegister(0x024C, 0x0003);
    writeRegister(0x01B8, 0x3132); writeRegister(0x01B9, 0x3334); writeRegister(0x01BA, 0x3536);

    writeRegister(0x0100, 1);
    writeRegister(0x0103, cell_count);
    writeRegister(0x0106, ntc_count);
    writeRegister(0x0109, 0);
    writeRegister(0x010A, 25000); // 25.0 Ah
    writeRegister(0x010D, 16); writeRegister(0x010E, 1424); // 1050000 mAh (42 * 25 Ah)
    writeRegister(0x010F, 16); writeRegister(0x0110, 1424); // 1050000 mAh (42 * 25 Ah)
    writeRegister(0x0111, 40);
    writeRegister(0x0112, 40);
    writeRegister(0x0115, 360);
    writeRegister(0x0116, 0);
    writeRegister(0x0119, 0);     // Active Balance OFF
    writeRegister(0x011B, 10);    // Balance diff 10 mV
    writeRegister(0x011C, 10);    // Balance current 1.0A
    writeRegister(0x0120, 0x55);
    writeRegister(0x0121, 1);     // Charge MOS ON
    writeRegister(0x0122, 1);     // Discharge MOS ON
    writeString(0x0126, "123456", 6);
    writeRegister(0x016E, 400);
    writeRegister(0x0176, 1);
    writeRegister(0x020F, 1);
    writeRegister(0x01F5, 87);

    for (int i = 0; i < 80; i++) writeRegister(0x01C3 + i, 50);
    for (int i = 0x01D6; i < 0x01FC; i++) writeRegister(i, 0);
    writeRegister(0x01C5, 2); writeRegister(0x01C8, 2);
    writeRegister(0x01C9, 500); writeRegister(0x01CA, 300); writeRegister(0x01CB, 2);
    writeRegister(0x01CC, 55); writeRegister(0x01CD, 65);
    writeRegister(0x01CE, 0); writeRegister(0x01CF, 0); writeRegister(0x01D0, 2);
    writeRegister(0x01D1, 500);  writeRegister(0x01D2, 10);
    writeRegister(0x01D3, 1000); writeRegister(0x01D4, 10);
    writeRegister(0x01D5, 100);

    writeRegister(0x0331, 500);  writeRegister(0x0332, 1000);
    writeRegister(0x0333, 55); writeRegister(0x0334, 35); // 55C / -5C (+40)
    writeRegister(0x0335, 65); writeRegister(0x0336, 25); // 65C / -15C (+40)
    writeRegister(0x0337, 800); writeRegister(0x0338, 15);

    writeRegister(0x0140, 30450); writeRegister(0x0141, 30500); writeRegister(0x0142, 30400); writeRegister(0x0143, 10);
    writeRegister(0x0144, 29100); writeRegister(0x0145, 29000); writeRegister(0x0146, 29000); writeRegister(0x0147, 10);
    writeRegister(0x014A, 90);  writeRegister(0x014B, 95);  writeRegister(0x014C, 90);  writeRegister(0x014D, 2);
    writeRegister(0x014E, 40);  writeRegister(0x014F, 35);  writeRegister(0x0150, 40);  writeRegister(0x0151, 2);
    writeRegister(0x0152, 100); writeRegister(0x0153, 105); writeRegister(0x0154, 95);  writeRegister(0x0155, 2);
    writeRegister(0x0156, 30);  writeRegister(0x0157, 25);  writeRegister(0x0158, 30);  writeRegister(0x0159, 2);
    writeRegister(0x015A, 800); writeRegister(0x015B, 800); writeRegister(0x015C, 800); writeRegister(0x015D, 800);
    writeRegister(0x015E, 15); writeRegister(0x015F, 15); writeRegister(0x0160, 15); writeRegister(0x0161, 15);

    // Temperatures: MOS = 20C (60), NTC1 = 25C (65), NTC2 = 30C (70)
    writeRegister(0x0042, 60);
    writeRegister(0x0350, 65);
    writeRegister(0x0351, 70);
    writeRegister(0x0352, 64);
    writeRegister(0x0353, 66);

    applyChemistryPreset(DALY_CHEMISTRY_LION);
}

void DalyBMSSimulator::applyChemistryPreset(DalyChemistryPreset chemistry) {
    float default_cell_v = 3.950f;
    uint16_t cell_ref_mv = 3700;
    uint16_t bat_type = 1; // Daly D2/P81: 0=LiFePO4, 1=Li-Ion, 2=LTO
    uint16_t ov_warn_mv = 4150, ov_alarm_mv = 4200, ov_rec_mv = 4100;
    uint16_t uv_warn_mv = 3000, uv_alarm_mv = 2900, uv_rec_mv = 3100;
    uint16_t bal_start_mv = 3800, bal_stop_mv = 3700;
    uint16_t soc0_mv = 3000, soc100_mv = 4150;

    if (chemistry == DALY_CHEMISTRY_LION) {
        active_chem = 0;
        default_cell_v = 3.950f;
        cell_ref_mv = 3700;
        bat_type = 1;
        ov_warn_mv = 4150; ov_alarm_mv = 4200; ov_rec_mv = 4100;
        uv_warn_mv = 3000; uv_alarm_mv = 2900; uv_rec_mv = 3100;
        bal_start_mv = 3800; bal_stop_mv = 3700;
        soc0_mv = 3000; soc100_mv = 4150;
    } else if (chemistry == DALY_CHEMISTRY_LFP) {
        active_chem = 1;
        default_cell_v = 3.330f;
        cell_ref_mv = 3200;
        bat_type = 0;
        ov_warn_mv = 3550; ov_alarm_mv = 3650; ov_rec_mv = 3500;
        uv_warn_mv = 2650; uv_alarm_mv = 2500; uv_rec_mv = 2700;
        bal_start_mv = 3350; bal_stop_mv = 3300;
        soc0_mv = 2600; soc100_mv = 3500;
    } else if (chemistry == DALY_CHEMISTRY_LTO) {
        active_chem = 2;
        default_cell_v = 2.480f;
        cell_ref_mv = 2400;
        bat_type = 2;
        ov_warn_mv = 2700; ov_alarm_mv = 2800; ov_rec_mv = 2650;
        uv_warn_mv = 1900; uv_alarm_mv = 1800; uv_rec_mv = 1950;
        bal_start_mv = 2500; bal_stop_mv = 2450;
        soc0_mv = 1850; soc100_mv = 2700;
    }

    stopBalancing();
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    for (int i = 0; i < 48; i++) holding_registers[i] = (i < cell_count) ? (uint16_t)roundf(default_cell_v * 1000.0f) : 0;
    soc = 85.0f;
    soc_override_active = true;

    uint16_t tot_ov_w_01v = (uint16_t)((cell_count * (uint32_t)ov_warn_mv) / 100);
    uint16_t tot_ov_a_01v = (uint16_t)((cell_count * (uint32_t)ov_alarm_mv) / 100);
    uint16_t tot_ov_r_01v = (uint16_t)((cell_count * (uint32_t)ov_rec_mv) / 100);
    uint16_t tot_uv_w_01v = (uint16_t)((cell_count * (uint32_t)uv_warn_mv) / 100);
    uint16_t tot_uv_a_01v = (uint16_t)((cell_count * (uint32_t)uv_alarm_mv) / 100);
    uint16_t tot_uv_r_01v = (uint16_t)((cell_count * (uint32_t)uv_rec_mv) / 100);

    // D2 chemistry & voltage limits (preserving cell_count, capacity & NTCs!)
    writeRegister(0x0081, cell_ref_mv);
    writeRegister(0x0089, bat_type);
    writeRegister(0x008B, ov_warn_mv);
    writeRegister(0x008C, ov_alarm_mv);
    writeRegister(0x008D, uv_warn_mv);
    writeRegister(0x008E, uv_alarm_mv);
    writeRegister(0x008F, tot_ov_w_01v);
    writeRegister(0x0090, tot_ov_a_01v);
    writeRegister(0x0091, tot_uv_w_01v);
    writeRegister(0x0092, tot_uv_a_01v);
    writeRegister(0x00A3, bal_start_mv);
    writeRegister(0x00E3, bal_stop_mv);
    holding_registers[0x00A7] = 850; // 85.0%

    // P81 chemistry & voltage limits
    holding_registers[0x0113] = bat_type;
    writeRegister(0x011A, bal_start_mv);
    writeRegister(0x01FB, bal_stop_mv);
    writeRegister(0x0227, soc0_mv);
    writeRegister(0x0229, soc100_mv);

    writeRegister(0x0130, ov_warn_mv); writeRegister(0x0131, ov_alarm_mv); writeRegister(0x0132, ov_rec_mv); writeRegister(0x0133, 2);
    writeRegister(0x0134, uv_warn_mv); writeRegister(0x0135, uv_alarm_mv); writeRegister(0x0136, uv_rec_mv); writeRegister(0x0137, 2);
    writeRegister(0x0138, tot_ov_w_01v); writeRegister(0x0139, tot_ov_a_01v); writeRegister(0x013A, tot_ov_r_01v); writeRegister(0x013B, 2);
    writeRegister(0x013C, tot_uv_w_01v); writeRegister(0x013D, tot_uv_a_01v); writeRegister(0x013E, tot_uv_r_01v); writeRegister(0x013F, 2);

    writeRegister(0x01C3, ov_alarm_mv); writeRegister(0x01C4, ov_rec_mv);
    writeRegister(0x01C6, uv_alarm_mv); writeRegister(0x01C7, uv_rec_mv);

    writeRegister(0x032D, ov_alarm_mv);
    writeRegister(0x032E, uv_alarm_mv);
    writeRegister(0x032F, (uint16_t)((cell_count * (uint32_t)ov_alarm_mv) / 10));
    writeRegister(0x0330, (uint16_t)((cell_count * (uint32_t)uv_alarm_mv) / 10));

    setCellDiffMv(60);
    updateCalculatedFields();
}

void DalyBMSSimulator::writeString(uint16_t start_reg, const char* str, uint8_t max_len) {
    int len = strlen(str);
    if (len > max_len) len = max_len;
    
    // Write 2 characters per register, forward order
    for(int i=0; i < (max_len / 2); i++) {
        uint16_t chars = 0x0000;
        // Big endian packing (e.g. 'D' in high byte, 'L' in low byte)
        if (i*2 < len) chars = (str[i*2] << 8);
        if (i*2+1 < len) chars |= (uint8_t)str[i*2+1];
        
        if (start_reg + i < 1024) {
            holding_registers[start_reg + i] = chars;
        }
    }
}

void DalyBMSSimulator::writeStringSpacePadded(uint16_t start_reg, const char* str, uint8_t max_len) {
    int len = strlen(str);
    if (len > max_len) len = max_len;
    
    for(int i=0; i < (max_len / 2); i++) {
        uint16_t chars = 0x2020; // Default to two spaces
        if (i*2 < len) chars = (str[i*2] << 8) | 0x20;
        if (i*2+1 < len) chars = (chars & 0xFF00) | (uint8_t)str[i*2+1];
        
        if (start_reg + i < 1024) {
            holding_registers[start_reg + i] = chars;
        }
    }
}

void DalyBMSSimulator::writeStringReversed(uint16_t start_reg, const char* str, uint8_t max_len) {
    char rev[65] = {0};
    int len = strlen(str);
    if (len > max_len) len = max_len;
    
    // Reverse the string
    for(int i=0; i<len; i++) {
        rev[i] = str[len - 1 - i];
    }
    
    // Write 2 characters per register
    for(int i=0; i < (max_len / 2); i++) {
        uint16_t chars = 0x0000;
        if (i*2 < len) chars = (rev[i*2] << 8);
        if (i*2+1 < len) chars |= (uint8_t)rev[i*2+1];
        
        if (start_reg + i < 512) {
            holding_registers[start_reg + i] = chars;
        }
    }
}

uint16_t DalyBMSSimulator::calculateCRC16(const uint8_t* data, size_t len) {
    return bms_crc16_modbus(data, len);
}

size_t DalyBMSSimulator::processRequest(const uint8_t* req_buf, size_t req_len, uint8_t* resp_buf, size_t max_resp_len) {
    if (req_len == 0) return 0;
    
    uint8_t header = req_buf[0];
    if (header == DALY_HEADER_A5) {
        if (protocol_mode == DALY_PROTO_MODBUS) return 0;
        return processA5Request(req_buf, req_len, resp_buf, max_resp_len);
    } else if (header == DALY_HEADER_D2_REQ || header == DALY_HEADER_P81_REQ) {
        if (protocol_mode == DALY_PROTO_CLASSIC) return 0;
        return processModbusRequest(req_buf, req_len, resp_buf, max_resp_len);
    }
    
    return 0; // Unknown protocol
}

size_t DalyBMSSimulator::processA5Request(const uint8_t* req_buf, size_t req_len, uint8_t* resp_buf, size_t max_resp_len) {
    if (req_len < 13) return 0; // A5 frames are 13 bytes
    
    uint8_t host_addr = req_buf[1];
    uint8_t cmd = req_buf[2];
    
    // Checksum verification
    uint8_t rx_sum = 0;
    for (int i = 0; i < 12; i++) {
        rx_sum += req_buf[i];
    }
    if (rx_sum != req_buf[12]) {
        return 0; // Checksum mismatch
    }
    
    // Prepare response
    resp_buf[0] = 0xA5;
    resp_buf[1] = 0x01; // BMS Address
    resp_buf[2] = cmd;
    resp_buf[3] = 0x08; // Data length is always 8
    
    memset(&resp_buf[4], 0, 8); // Clear data payload
    
    float total_v = getTotalVoltage();
    
    switch (cmd) {
        case 0x90: { // Total Volts, Current, SOC
            uint16_t v = (uint16_t)(total_v * 10.0f);
            uint16_t i_val = (uint16_t)((current_ma / 100.0f) + 30000.0f);
            uint16_t soc_val = (uint16_t)(soc * 10.0f);
            resp_buf[4] = (v >> 8) & 0xFF;
            resp_buf[5] = v & 0xFF;
            resp_buf[8] = (i_val >> 8) & 0xFF;
            resp_buf[9] = i_val & 0xFF;
            resp_buf[10] = (soc_val >> 8) & 0xFF;
            resp_buf[11] = soc_val & 0xFF;
            break;
        }
        case 0x91: { // Max/Min Voltage
            uint16_t max_v = readRegister(0);
            uint16_t min_v = readRegister(0);
            uint8_t max_cell = 1;
            uint8_t min_cell = 1;
            
            for (uint8_t i = 1; i <= cell_count; i++) {
                uint16_t cv = readRegister(i - 1);
                if (cv > max_v) { max_v = cv; max_cell = i; }
                if (cv < min_v) { min_v = cv; min_cell = i; }
            }
            resp_buf[4] = (max_v >> 8) & 0xFF;
            resp_buf[5] = max_v & 0xFF;
            resp_buf[6] = max_cell;
            resp_buf[7] = (min_v >> 8) & 0xFF;
            resp_buf[8] = min_v & 0xFF;
            resp_buf[9] = min_cell;
            break;
        }
        case 0x92: { // Max/Min Temp
            uint8_t t1 = readRegister(0x0020);
            uint8_t t2 = readRegister(0x0021);
            if (t1 == 0) t1 = 60;
            if (t2 == 0) t2 = 62;
            resp_buf[4] = t1 > t2 ? t1 : t2; // Max Temp
            resp_buf[5] = 1;
            resp_buf[6] = t1 < t2 ? t1 : t2; // Min Temp
            resp_buf[7] = 2;
            break;
        }
        case 0x93: { // MOS Status
            bool chg_on = isChgMosActive();
            bool dsg_on = isDsgMosActive();
            resp_buf[4] = (current_ma > 100) ? 1 : ((current_ma < -100) ? 2 : 0);
            resp_buf[5] = chg_on ? 1 : 0;
            resp_buf[6] = dsg_on ? 1 : 0;
            resp_buf[7] = 1; // BMS Life (heartbeat)
            uint32_t rem_cap = nominal_capacity_mah * (soc / 100.0f);
            resp_buf[8] = (rem_cap >> 24) & 0xFF;
            resp_buf[9] = (rem_cap >> 16) & 0xFF;
            resp_buf[10] = (rem_cap >> 8) & 0xFF;
            resp_buf[11] = rem_cap & 0xFF;
            break;
        }
        case 0x94: { // Status Info
            resp_buf[4] = cell_count;
            resp_buf[5] = ntc_count;
            resp_buf[6] = 0; // Charge status
            resp_buf[7] = 0; // Load status
            resp_buf[8] = 0; // DI/DO status
            resp_buf[9] = (uint8_t)readRegister(0x0033); // Cycles (5)
            break;
        }
        case 0x95: { // Cell Voltages
            uint8_t frame = req_buf[4];
            resp_buf[4] = frame;
            for (int i = 0; i < 3; i++) {
                int cell_idx = (frame - 1) * 3 + i;
                if (cell_idx < cell_count) {
                    uint16_t cv = readRegister(cell_idx);
                    resp_buf[5 + (i * 2)] = (cv >> 8) & 0xFF;
                    resp_buf[6 + (i * 2)] = cv & 0xFF;
                }
            }
            break;
        }
        case 0x96: { // Cell Temps
            uint8_t frame = req_buf[4];
            resp_buf[4] = frame;
            if (frame == 1) {
                uint8_t t1 = readRegister(0x0020);
                resp_buf[5] = (t1 > 0) ? t1 : 60;
            }
            break;
        }
        case 0x97: { // Balancer status
            resp_buf[4] = (bal_status >> 0) & 0xFF;
            resp_buf[5] = (bal_status >> 8) & 0xFF;
            resp_buf[6] = (bal_status >> 16) & 0xFF;
            resp_buf[7] = (bal_status >> 24) & 0xFF;
            resp_buf[8] = (bal_status >> 32) & 0xFF;
            resp_buf[9] = (bal_status >> 40) & 0xFF;
            resp_buf[10] = (bal_status >> 48) & 0xFF;
            resp_buf[11] = 0; // bit 0 = balance active
            if (bal_status > 0) resp_buf[11] = 1;
            break;
        }
        case 0x98: { // Battery Failure
            resp_buf[4] = (protection_mask >> 0) & 0xFF;
            resp_buf[5] = (protection_mask >> 8) & 0xFF;
            resp_buf[6] = (protection_mask >> 16) & 0xFF;
            resp_buf[7] = (protection_mask >> 24) & 0xFF;
            resp_buf[8] = (protection_mask >> 32) & 0xFF;
            resp_buf[9] = (protection_mask >> 40) & 0xFF;
            resp_buf[10] = (protection_mask >> 48) & 0xFF;
            resp_buf[11] = (protection_mask >> 56) & 0xFF;
            break;
        }
        default:
            // Echo back for unsupported
            break;
    }
    
    // Calculate response checksum
    uint8_t tx_sum = 0;
    for (int i = 0; i < 12; i++) {
        tx_sum += resp_buf[i];
    }
    resp_buf[12] = tx_sum;
    
    if (protocol_log_level == 2) {
        Serial.printf("[Daly] BLE A5 Response -> Cmd: 0x%02X\n", cmd);
    }
    
    return 13;
}

size_t DalyBMSSimulator::processModbusRequest(const uint8_t* req_buf, size_t req_len, uint8_t* resp_buf, size_t max_resp_len) {
    if (req_len < 8) return 0;

    uint8_t header = req_buf[0];
    if (header != DALY_HEADER_D2_REQ && header != DALY_HEADER_P81_REQ) {
        return 0;
    }

    uint16_t received_crc = req_buf[req_len-2] | (req_buf[req_len-1] << 8);
    uint16_t calc_crc = calculateCRC16(req_buf, req_len - 2);
    if (received_crc != calc_crc) {
        return 0;
    }

    uint8_t func_code = req_buf[1];
    uint16_t start_reg = (req_buf[2] << 8) | req_buf[3];
    uint16_t count_or_val = (req_buf[4] << 8) | req_buf[5];

    // --- AUTO-DETECT APP VERSION AND TRANSLATE ADDRESS ---
    uint16_t internal_start_reg = start_reg;

    resp_buf[0] = (header == DALY_HEADER_D2_REQ) ? DALY_HEADER_D2_RESP : DALY_HEADER_P81_RESP;
    resp_buf[1] = func_code;

    size_t resp_len = 0;

    if (func_code == 0x03) { // Read Holding Registers
if (protocol_log_level == 2) {         Serial.printf("[Daly] BLE Read Request -> Reg: 0x%04X, Count: %d\n", start_reg, count_or_val); }
        if (count_or_val > 125) count_or_val = 125;
        uint8_t byte_count = count_or_val * 2;
        resp_buf[2] = byte_count;
        
        for (uint16_t i = 0; i < count_or_val; i++) {
            uint16_t reg_val = readRegister(internal_start_reg + i);
            
            // --- DYNAMIC DASHBOARD OVERRIDE FOR P81 (RED APP) ---
            if (header == DALY_HEADER_P81_REQ) {
                uint16_t p81_reg = start_reg + i;
                
                if (p81_reg >= 0x0100) {
                    // Settings & Strings Block: Native pass-through with specific overrides
                    if (p81_reg == 0x0113) {
                        reg_val = holding_registers[0x0089]; // Battery Type (Red App uses 0x0113)
                    }
                } else {
                    // Dashboard Block (0x0000 to 0x00FF)
                    if (p81_reg < cell_count) {
                        reg_val = holding_registers[p81_reg]; // Pass through valid cell voltages
                    } else if (p81_reg <= 0x002F) {
                        reg_val = 0; // Clear empty cells to avoid reading D2 dashboard
                    } else if (p81_reg >= 0x00A0 && p81_reg <= 0x00B0) {
                        reg_val = 0; // Block Green App strings
                    } else {
                        switch (p81_reg) {
                            case 0x0030: reg_val = holding_registers[0x0350]; break; // Temp 1
                            case 0x0031: reg_val = holding_registers[0x0351]; break; // Temp 2
                            case 0x0032: reg_val = holding_registers[0x0352]; break; // Temp 3
                            case 0x0033: reg_val = holding_registers[0x0353]; break; // Temp 4
                            case 0x0041: reg_val = holding_registers[0x0103]; break; // Cell Count
                            case 0x0042: reg_val = holding_registers[0x002B] - holding_registers[0x002C]; break; // Volt diff
                            case 0x0043: reg_val = holding_registers[0x002D]; break; // Max Temp
                            case 0x0044: reg_val = 1; break; // Index
                            case 0x0045: reg_val = holding_registers[0x002E]; break; // Min Temp
                            case 0x0046: reg_val = 2; break; // Index
                            case 0x0038: reg_val = holding_registers[0x0028]; break;
                            case 0x0039: reg_val = holding_registers[0x0029]; break;
                            case 0x003A: reg_val = holding_registers[0x002A]; break;
                            case 0x003C: reg_val = cell_count; break;
                            case 0x003D: reg_val = ntc_count; break;
                            case 0x003E: reg_val = holding_registers[0x002B]; break;
                            case 0x003F: reg_val = 1; break;
                            case 0x0040: reg_val = holding_registers[0x002C]; break;
                            case 0x0048: reg_val = holding_registers[0x002F]; break;
                            case 0x004B: reg_val = holding_registers[0x0030]; break;
                            case 0x004C: reg_val = holding_registers[0x0033]; break; // Cycles (5)
                            case 0x004D: reg_val = holding_registers[0x0034]; break;
                            case 0x004E: reg_val = holding_registers[0x0040]; break; // Balance Current
                            case 0x004F: reg_val = holding_registers[0x003E]; break; // Balance Bitmask 1-16
                            case 0x0050: reg_val = holding_registers[0x003F]; break; // Balance Bitmask 17-32
                            case 0x0051: reg_val = 0; break; // Balance Bitmask 33-48
                            case 0x0052: reg_val = holding_registers[0x0035]; break;
                            case 0x0053: reg_val = holding_registers[0x0036]; break;
                            case 0x0054: reg_val = 0; break; // Pre-charge MOS
                            case 0x0055: reg_val = 0; break; // Heating MOS
                            case 0x0057: reg_val = (holding_registers[0x002B] + holding_registers[0x002C])/2; break;
                            case 0x0058: reg_val = 0; break;
                            case 0x005A: reg_val = holding_registers[0x0042]; break;
                            case 0x005B: reg_val = 60; break;
                            case 0x006D: reg_val = (uint16_t)((getP81ProtectionMask() >> 48) & 0xFFFF); break; // Alarms 1
                            case 0x006E: reg_val = (uint16_t)((getP81ProtectionMask() >> 32) & 0xFFFF); break; // Alarms 2
                            case 0x006F: reg_val = (uint16_t)((getP81ProtectionMask() >> 16) & 0xFFFF); break; // Alarms 3
                            case 0x0070: reg_val = (uint16_t)(getP81ProtectionMask() & 0xFFFF); break; // Alarms 4
                            default: reg_val = 0; break;
                        }
                    }
                }
            }

            
            resp_buf[3 + (i * 2)] = (reg_val >> 8) & 0xFF;
            resp_buf[4 + (i * 2)] = reg_val & 0xFF;
        }
        resp_len = 3 + byte_count;
    } else if (func_code == 0x06) { // Write Single Register
        if (header == DALY_HEADER_D2_REQ) {
            Serial.printf("[Daly] BLE Write Request -> Reg: 0x%04X, Val: 0x%04X\n", start_reg, count_or_val);
            writeRegister(internal_start_reg, count_or_val);
            if (internal_start_reg != 0x00F1) markSettingsDirty();
            // Echo request data
            resp_buf[2] = req_buf[2]; resp_buf[3] = req_buf[3];
            resp_buf[4] = req_buf[4]; resp_buf[5] = req_buf[5];
            resp_len = 6;
        } else { // P81
            if (start_reg == 0x0113) {
                holding_registers[0x0089] = count_or_val; // Save Battery Type to internal register
            }
            writeRegister(internal_start_reg, count_or_val);
            if (start_reg != 0x0174) { // Don't log or save the spammy 0x0174 keep-alive
                Serial.printf("[DALY] P81 Write Reg 0x%04X = 0x%04X\n", start_reg, count_or_val);
                markSettingsDirty();
            }
            // Echo request data
            resp_buf[2] = req_buf[2]; resp_buf[3] = req_buf[3];
            resp_buf[4] = req_buf[4]; resp_buf[5] = req_buf[5];
            resp_len = 6;
        }
    } else if (func_code == 0x10) { // Write Multiple Registers
        if (header == DALY_HEADER_D2_REQ) {
            Serial.printf("[Daly] BLE Write Request -> Reg: 0x%04X, Count: %d\n", start_reg, count_or_val);
            uint16_t expected_data_len = count_or_val * 2;
            if (req_len < (6 + expected_data_len + 2)) return 0; // Check length (Header..Count + Data + CRC)
            
            for (uint16_t i = 0; i < count_or_val; i++) {
                uint16_t val = (req_buf[6 + (i * 2)] << 8) | req_buf[7 + (i * 2)];
                writeRegister(internal_start_reg + i, val);
            }
            markSettingsDirty();
            
            // Response is echo of first 6 bytes
            memcpy(resp_buf, req_buf, 6);
            resp_len = 6;
        } else { // P81
            uint16_t num_regs = count_or_val;
            // Daly's P81 implementation of 0x10 OMITS the standard Modbus ByteCount field!
            // Data starts directly at req_buf[6].
            for (uint16_t i = 0; i < num_regs; i++) {
                uint16_t val = (req_buf[6 + i * 2] << 8) | req_buf[7 + i * 2];
                writeRegister(internal_start_reg + i, val);
            }
            Serial.printf("[DALY] P81 Write Multi %d Regs at 0x%04X\n", num_regs, start_reg);
            markSettingsDirty();
            
            // Response
            resp_buf[2] = req_buf[2]; resp_buf[3] = req_buf[3];
            resp_buf[4] = req_buf[4]; resp_buf[5] = req_buf[5];
            resp_len = 6;
        }
    } else {
        return 0; // Unsupported
    }

    uint16_t resp_crc = calculateCRC16(resp_buf, resp_len);
    resp_buf[resp_len++] = resp_crc & 0xFF;
    resp_buf[resp_len++] = (resp_crc >> 8) & 0xFF;
if (protocol_log_level == 2) {     
    Serial.printf("[Daly] BLE Response -> Status: 0x00, Payload Len: %d\n", resp_len); }

    return resp_len;
}

void DalyBMSSimulator::setCellVoltage(uint8_t cell_index_1_based, float volts) {
    if (cell_index_1_based < 1 || cell_index_1_based > 48) return;
    stopBalancing();
    uint16_t mv = (uint16_t)roundf(volts * 1000.0f);
    writeRegister(cell_index_1_based - 1, mv);
    updateCalculatedFields();
}

void DalyBMSSimulator::setAllCellVoltages(float volts) {
    stopBalancing();
    uint16_t cur_diff_mv = 0;
    if (cell_count >= 2) {
        uint16_t min_v = 0xFFFF, max_v = 0;
        for (int i = 0; i < cell_count && i < 48; i++) {
            if (holding_registers[i] < min_v) min_v = holding_registers[i];
            if (holding_registers[i] > max_v) max_v = holding_registers[i];
        }
        if (max_v > min_v) cur_diff_mv = max_v - min_v;
    }
    uint16_t mv = (uint16_t)roundf(volts * 1000.0f);
    for (int i = 0; i < 48; i++) {
        holding_registers[i] = (i < cell_count) ? mv : 0;
    }
    soc_override_active = false;
    if (cur_diff_mv > 0 && cell_count >= 2) {
        setCellDiffMv(cur_diff_mv);
    } else {
        updateCalculatedFields();
    }
}

void DalyBMSSimulator::setPackCurrent(float amps) {
    current_ma = (int32_t)(amps * 1000.0f);
    updateCalculatedFields();
}

void DalyBMSSimulator::setSOC(uint8_t soc_percent) {
    soc = soc_percent > 100 ? 100.0f : (float)soc_percent;
    soc_override_active = true;
    updateCalculatedFields();
}

float DalyBMSSimulator::getMosTemp() const {
    return (float)readRegister(0x0042) - 40.0f;
}

float DalyBMSSimulator::getPackTemp(uint8_t sensor_index_1_based) const {
    if (sensor_index_1_based >= 1 && sensor_index_1_based <= 4) {
        return (float)readRegister(0x0350 + sensor_index_1_based - 1) - 40.0f;
    }
    return 0.0f;
}

void DalyBMSSimulator::setMosTemp(float temp_celsius) {
    writeRegister(0x0042, (uint16_t)(temp_celsius + 40.0f));
    updateCalculatedFields();
}

void DalyBMSSimulator::setPackTemp(uint8_t sensor_index_1_based, float temp_celsius) {
    if (sensor_index_1_based >= 1 && sensor_index_1_based <= 4) {
        writeRegister(0x0350 + sensor_index_1_based - 1, (uint16_t)(temp_celsius + 40.0f));
        updateCalculatedFields();
    }
}

void DalyBMSSimulator::toggleChargeMOS(bool enable) {
    writeRegister(0x0121, enable ? 1 : 0);
    writeRegister(0x00A5, enable ? 1 : 0);
    updateCalculatedFields();
}

void DalyBMSSimulator::toggleDischargeMOS(bool enable) {
    writeRegister(0x0122, enable ? 1 : 0);
    writeRegister(0x00A6, enable ? 1 : 0);
    updateCalculatedFields();
}

bool DalyBMSSimulator::isChgMosActive() const {
    static constexpr uint64_t CHG_L2_FAULT_MASK =
        (1ULL << 49) | (1ULL << 53) | (1ULL << 57) | (1ULL << 59) |
        (1ULL << 33) | (1ULL << 2)  | (1ULL << 16) | (1ULL << 24);
    return (readRegister(0x0121) != 0) && ((protection_mask & CHG_L2_FAULT_MASK) == 0);
}

bool DalyBMSSimulator::isDsgMosActive() const {
    static constexpr uint64_t DSG_L2_FAULT_MASK =
        (1ULL << 51) | (1ULL << 55) | (1ULL << 61) | (1ULL << 63) |
        (1ULL << 35) | (1ULL << 2)  | (1ULL << 17) | (1ULL << 24);
    return (readRegister(0x0122) != 0) && ((protection_mask & DSG_L2_FAULT_MASK) == 0);
}

void DalyBMSSimulator::setProtectionFlag(uint8_t bit_index, bool active) {
    if (bit_index >= 64) return;
    if (active) manual_protection_mask |= (1ULL << bit_index);
    else manual_protection_mask &= ~(1ULL << bit_index);
    updateCalculatedFields();
}

void DalyBMSSimulator::setProtectionMask(uint64_t mask) {
    manual_protection_mask = mask;
    updateCalculatedFields();
}

void DalyBMSSimulator::clearAllProtections() {
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    updateCalculatedFields();
}

void DalyBMSSimulator::setAutoProtectEnabled(bool en) {
    auto_protect_enabled = en;
    if (!en) auto_protection_mask = 0;
    updateCalculatedFields();
}

uint64_t DalyBMSSimulator::getP81ProtectionMask() {
    uint64_t p81 = 0;
    // Map D2 bits to P81 bits based on manufacturer's spreadsheet
    if (protection_mask & (1ULL << 38)) p81 |= (1ULL << 0);  // SOC Low Lv1
    if (protection_mask & (1ULL << 39)) p81 |= (1ULL << 1);  // SOC Low Lv2
    
    if (protection_mask & (1ULL << 6))  p81 |= (1ULL << 11); // Thermal Runaway Lv1
    
    if (protection_mask & (1ULL << 52)) p81 |= (1ULL << 16); // Sum volt high Lv1
    if (protection_mask & (1ULL << 53)) p81 |= (1ULL << 17); // Sum volt high Lv2
    if (protection_mask & (1ULL << 54)) p81 |= (1ULL << 19); // Sum volt low Lv1
    if (protection_mask & (1ULL << 55)) p81 |= (1ULL << 20); // Sum volt low Lv2
    
    if (protection_mask & (1ULL << 2))  p81 |= (1ULL << 22); // Short circuit
    
    if (protection_mask & (1ULL << 32)) p81 |= (1ULL << 24); // Chg overcurrent Lv1
    if (protection_mask & (1ULL << 33)) p81 |= (1ULL << 25); // Chg overcurrent Lv2
    if (protection_mask & (1ULL << 34)) p81 |= (1ULL << 27); // Dsg overcurrent Lv1
    if (protection_mask & (1ULL << 35)) p81 |= (1ULL << 28); // Dsg overcurrent Lv2
    
    if (protection_mask & (1ULL << 3))  p81 |= (1ULL << 30); // Low volt forbidden chg
    
    if (protection_mask & (1ULL << 58)) p81 |= (1ULL << 32); // Chg low temp Lv1
    if (protection_mask & (1ULL << 59)) p81 |= (1ULL << 33); // Chg low temp Lv2
    
    if (protection_mask & (1ULL << 60)) p81 |= (1ULL << 35); // Dsg high temp Lv1
    if (protection_mask & (1ULL << 61)) p81 |= (1ULL << 36); // Dsg high temp Lv2
    
    if (protection_mask & (1ULL << 16)) p81 |= (1ULL << 38); // Chg MOS temp high
    
    if (protection_mask & (1ULL << 62)) p81 |= (1ULL << 40); // Dsg low temp Lv1
    if (protection_mask & (1ULL << 63)) p81 |= (1ULL << 41); // Dsg low temp Lv2
    
    if (protection_mask & (1ULL << 42)) p81 |= (1ULL << 43); // Temp diff Lv1
    if (protection_mask & (1ULL << 43)) p81 |= (1ULL << 44); // Temp diff Lv2
    
    if (protection_mask & (1ULL << 17)) p81 |= (1ULL << 46); // Dsg MOS temp high
    
    if (protection_mask & (1ULL << 48)) p81 |= (1ULL << 48); // Cell volt high Lv1
    if (protection_mask & (1ULL << 49)) p81 |= (1ULL << 49); // Cell volt high Lv2
    
    if (protection_mask & (1ULL << 50)) p81 |= (1ULL << 51); // Cell volt low Lv1
    if (protection_mask & (1ULL << 51)) p81 |= (1ULL << 52); // Cell volt low Lv2
    
    if (protection_mask & (1ULL << 40)) p81 |= (1ULL << 56); // Diff volt Lv1
    if (protection_mask & (1ULL << 41)) p81 |= (1ULL << 57); // Diff volt Lv2
    
    if (protection_mask & (1ULL << 56)) p81 |= (1ULL << 59); // Chg high temp Lv1
    if (protection_mask & (1ULL << 57)) p81 |= (1ULL << 60); // Chg high temp Lv2
    
    return p81;
}

float DalyBMSSimulator::getTotalVoltage() const {
    float total = 0.0f;
    for (int i = 1; i <= cell_count; i++) {
        total += readRegister(i - 1) / 1000.0f;
    }
    return total;
}

float DalyBMSSimulator::getPackCurrent() const {
    return current_ma / 1000.0f;
}

void DalyBMSSimulator::updateCalculatedFields() {
    // Re-calculate the telemetry fields that change over time based on the state
    float total_v = getTotalVoltage();
    uint16_t v_01 = (uint16_t)(total_v * 10.0f);
    uint16_t i_offset = (uint16_t)( (current_ma / 100.0f) + 30000.0f );
    
    // Dynamic SOC using chemistry OCV curve (11-point interpolation) when not locked
    if (!soc_override_active) {
        float avg_cell_v = total_v / (cell_count > 0 ? cell_count : 1);
        static const float lion_ocv[11] = {4.15f, 4.03f, 3.93f, 3.85f, 3.75f, 3.68f, 3.58f, 3.50f, 3.40f, 3.30f, 3.00f};
        static const float lfp_ocv[11]  = {3.50f, 3.36f, 3.33f, 3.31f, 3.29f, 3.26f, 3.22f, 3.18f, 3.10f, 2.95f, 2.60f};
        static const float lto_ocv[11]  = {2.70f, 2.55f, 2.47f, 2.42f, 2.37f, 2.32f, 2.27f, 2.22f, 2.16f, 2.08f, 1.85f};
        const float* ocv = (active_chem == 1) ? lfp_ocv : (active_chem == 2) ? lto_ocv : lion_ocv;

        if (avg_cell_v >= ocv[0]) {
            soc = 100.0f;
        } else if (avg_cell_v <= ocv[10]) {
            soc = 0.0f;
        } else {
            for (int i = 0; i < 10; i++) {
                if (avg_cell_v <= ocv[i] && avg_cell_v >= ocv[i + 1]) {
                    float range = ocv[i] - ocv[i + 1];
                    if (range > 0) {
                        float fraction = (avg_cell_v - ocv[i + 1]) / range;
                        soc = roundf((100 - (i + 1) * 10) + (fraction * 10.0f));
                    } else {
                        soc = (float)(100 - i * 10);
                    }
                    break;
                }
            }
        }
    }
    
    // Update remaining capacity
    uint16_t rated_cap = readRegister(0x0080);
    (void)rated_cap;

    // SOC is 0.1% resolution. So 100.0% = 1000.
    uint16_t soc_val = (uint16_t)(soc * 10.0f);

    // Real-time threshold protection & warning evaluation (L1 = Warn, L2 = Protect/Cutoff)
    uint16_t max_cell_v = 0;
    uint16_t min_cell_v = 0xFFFF;
    for (int i = 0; i < cell_count; i++) {
        uint16_t cv = readRegister(i);
        if (cv > max_cell_v) max_cell_v = cv;
        if (cv < min_cell_v) min_cell_v = cv;
    }
    if (cell_count == 0) { max_cell_v = 0; min_cell_v = 0; }
    int32_t diff_mv = (max_cell_v >= min_cell_v) ? (max_cell_v - min_cell_v) : 0;

    uint64_t prev_p = auto_protection_mask;
    uint64_t next_p = 0;

    if (auto_protect_enabled) {
        // Cell & Pack OVP / UVP (L1 warn + L2 protect with P81 recovery registers)
        if (bms_hyst_hi((prev_p & (1ULL << 48)) != 0, max_cell_v, readRegister(0x008B), readRegister(0x008B) - 50)) next_p |= (1ULL << 48);
        if (bms_hyst_hi((prev_p & (1ULL << 49)) != 0, max_cell_v, readRegister(0x008C), readRegister(0x0132)))      next_p |= (1ULL << 49);
        if (bms_hyst_lo((prev_p & (1ULL << 50)) != 0, min_cell_v, readRegister(0x008D), readRegister(0x008D) + 50)) next_p |= (1ULL << 50);
        if (bms_hyst_lo((prev_p & (1ULL << 51)) != 0, min_cell_v, readRegister(0x008E), readRegister(0x0136)))      next_p |= (1ULL << 51);

        if (bms_hyst_hi((prev_p & (1ULL << 52)) != 0, v_01, readRegister(0x008F), readRegister(0x008F) - 5))  next_p |= (1ULL << 52);
        if (bms_hyst_hi((prev_p & (1ULL << 53)) != 0, v_01, readRegister(0x0090), readRegister(0x013A)))      next_p |= (1ULL << 53);
        if (bms_hyst_lo((prev_p & (1ULL << 54)) != 0, v_01, readRegister(0x0091), readRegister(0x0091) + 5))  next_p |= (1ULL << 54);
        if (bms_hyst_lo((prev_p & (1ULL << 55)) != 0, v_01, readRegister(0x0092), readRegister(0x013E)))      next_p |= (1ULL << 55);

        // Cell Diff L1 (0x009F) & L2 (0x00A0)
        if (bms_hyst_hi((prev_p & (1ULL << 40)) != 0, diff_mv, readRegister(0x009F), (readRegister(0x009F) * 80) / 100)) next_p |= (1ULL << 40);
        if (bms_hyst_hi((prev_p & (1ULL << 41)) != 0, diff_mv, readRegister(0x00A0), (readRegister(0x00A0) * 80) / 100)) next_p |= (1ULL << 41);

        // Current L1/L2 (0.1 A + 30000 offset)
        int32_t curr_01a = current_ma / 100;
        int32_t chg_oc1 = (int32_t)readRegister(0x0093) - 30000;
        int32_t chg_oc2 = (int32_t)readRegister(0x0094) - 30000;
        int32_t dsg_oc1 = 30000 - (int32_t)readRegister(0x0095);
        int32_t dsg_oc2 = 30000 - (int32_t)readRegister(0x0096);
        if (chg_oc1 > 0 && bms_hyst_hi((prev_p & (1ULL << 32)) != 0, curr_01a,  chg_oc1, (chg_oc1 * 90) / 100)) next_p |= (1ULL << 32);
        if (chg_oc2 > 0 && bms_hyst_hi((prev_p & (1ULL << 33)) != 0, curr_01a,  chg_oc2, (chg_oc2 * 90) / 100)) next_p |= (1ULL << 33);
        if (dsg_oc1 > 0 && bms_hyst_hi((prev_p & (1ULL << 34)) != 0, -curr_01a, dsg_oc1, (dsg_oc1 * 90) / 100)) next_p |= (1ULL << 34);
        if (dsg_oc2 > 0 && bms_hyst_hi((prev_p & (1ULL << 35)) != 0, -curr_01a, dsg_oc2, (dsg_oc2 * 90) / 100)) next_p |= (1ULL << 35);

        // Short-circuit threshold (0x016E = 400 A)
        int32_t scp_a = readRegister(0x016E);
        if (scp_a > 0 && abs(current_ma / 1000) >= scp_a) next_p |= (1ULL << 2);

        // Temperatures (+40 offset in registers)
        int32_t min_t_reg = (ntc_count > 0) ? 9999 : readRegister(0x0042);
        int32_t max_t_reg = (ntc_count > 0) ? 0    : readRegister(0x0042);
        for (uint8_t i = 0; i < ntc_count && i < 4; i++) {
            int32_t tr = readRegister(0x0350 + i);
            if (tr < min_t_reg) min_t_reg = tr;
            if (tr > max_t_reg) max_t_reg = tr;
        }
        if (current_ma >= -50) {
            if (bms_hyst_hi((prev_p & (1ULL << 56)) != 0, max_t_reg, readRegister(0x0097), readRegister(0x0097) - 3)) next_p |= (1ULL << 56);
            if (bms_hyst_hi((prev_p & (1ULL << 57)) != 0, max_t_reg, readRegister(0x0098), readRegister(0x014C)))     next_p |= (1ULL << 57);
            if (bms_hyst_lo((prev_p & (1ULL << 58)) != 0, min_t_reg, readRegister(0x0099), readRegister(0x0099) + 3)) next_p |= (1ULL << 58);
            if (bms_hyst_lo((prev_p & (1ULL << 59)) != 0, min_t_reg, readRegister(0x009A), readRegister(0x0150)))     next_p |= (1ULL << 59);
        }
        if (current_ma <= 50) {
            if (bms_hyst_hi((prev_p & (1ULL << 60)) != 0, max_t_reg, readRegister(0x009B), readRegister(0x009B) - 5)) next_p |= (1ULL << 60);
            if (bms_hyst_hi((prev_p & (1ULL << 61)) != 0, max_t_reg, readRegister(0x009C), readRegister(0x0154)))     next_p |= (1ULL << 61);
            if (bms_hyst_lo((prev_p & (1ULL << 62)) != 0, min_t_reg, readRegister(0x009D), readRegister(0x009D) + 3)) next_p |= (1ULL << 62);
            if (bms_hyst_lo((prev_p & (1ULL << 63)) != 0, min_t_reg, readRegister(0x009E), readRegister(0x0158)))     next_p |= (1ULL << 63);
        }

        // MOS OTP (>= 85C => reg >= 125) & Temp Diff (0x00A2)
        int32_t mos_t_reg = readRegister(0x0042);
        if (bms_hyst_hi((prev_p & (1ULL << 16)) != 0, mos_t_reg, 125, 115)) {
            next_p |= (1ULL << 16) | (1ULL << 17);
        }
        int32_t tdiff_lim = readRegister(0x00A2);
        if (ntc_count >= 2 && tdiff_lim > 0 && (max_t_reg - min_t_reg) >= tdiff_lim) {
            next_p |= (1ULL << 42);
        }

        // SoC Low L1 (0x01D5 in 0.1%, default 100 = 10.0%) & L2 (0x00A1 in 0.1%, default 50 = 5.0%)
        int32_t soc_l1 = readRegister(0x01D5);
        int32_t soc_l2 = readRegister(0x00A1);
        if (soc_l1 > 0 && (int32_t)soc_val <= soc_l1) next_p |= (1ULL << 38);
        if (soc_l2 > 0 && (int32_t)soc_val <= soc_l2) next_p |= (1ULL << 39);
    }

    auto_protection_mask = next_p;
    protection_mask = manual_protection_mask | auto_protection_mask;

    // Write 64-bit Alarm/Protection Mask to registers 0x003A .. 0x003D
    writeRegister(0x003A, (uint16_t)((protection_mask >> 48) & 0xFFFF));
    writeRegister(0x003B, (uint16_t)((protection_mask >> 32) & 0xFFFF));
    writeRegister(0x003C, (uint16_t)((protection_mask >> 16) & 0xFFFF));
    writeRegister(0x003D, (uint16_t)(protection_mask & 0xFFFF));
    
    // D2 Protocol Mapping ONLY (To avoid collisions with p81)
    writeRegister(0x0028, v_01);
    writeRegister(0x0029, i_offset);
    writeRegister(0x002A, soc_val);
    writeRegister(0x0031, cell_count); // D2 Cell count
    writeRegister(0x0032, ntc_count);  // D2 Temp sensor count
    
    // Balance Bitmask (D2: 0x003E, 0x003F)
    writeRegister(0x003E, (uint16_t)((bal_status >> 0) & 0xFFFF));
    writeRegister(0x003F, (uint16_t)((bal_status >> 16) & 0xFFFF));
    
    // Balance Current (D2: 0x0040)
    uint16_t d2_bal_current = 30000; // Offset 30000 = 0A
    if (bal_status > 0) d2_bal_current = 30000 + 500; // Simulate 0.5A balance current if active
    writeRegister(0x0040, d2_bal_current);
    
    // Remaining capacity in 0.1Ah units
    uint16_t rem_cap_01ah = (uint16_t)(((float)nominal_capacity_mah / 1000.0f) * (soc / 100.0f) * 10.0f);
    writeRegister(0x0030, rem_cap_01ah);

    writeRegister(0x002B, max_cell_v); // D2 Max Cell V
    writeRegister(0x002C, min_cell_v); // D2 Min Cell V
    writeRegister(0x0037, (uint16_t)(total_v * 1000.0f / (cell_count > 0 ? cell_count : 1))); // D2 Average Cell V (mV)
    writeRegister(0x0038, max_cell_v - min_cell_v); // D2 Delta Cell V (mV)
    
    // Copy temperatures from safe internal registers to D2 registers
    uint16_t t1 = readRegister(0x0350);
    uint16_t t2 = readRegister(0x0351);
    writeRegister(0x0020, t1); // D2 Temp1
    writeRegister(0x0021, t2); // D2 Temp2
    writeRegister(0x0022, readRegister(0x0352));
    writeRegister(0x0023, readRegister(0x0353));
    writeRegister(0x002D, (t1 >= t2) ? t1 : t2); // D2 Max Temp
    writeRegister(0x002E, (t1 <= t2) ? t1 : t2); // D2 Min Temp
    
    float pack_current = getPackCurrent();
    float power_w = (total_v * pack_current); 
    writeRegister(0x0039, (uint16_t)abs(power_w)); // D2 Power in W
    
    // Status (0=Idle, 1=Chg, 2=Dis)
    uint16_t run_status = 0;
    if (pack_current > 0.1f) run_status = 1;
    else if (pack_current < -0.1f) run_status = 2;
    writeRegister(0x002F, run_status); // D2
    writeRegister(0x0048, run_status); // P81
    
    // MOS Status (reflects automatic L2 protection cutoff + manual switch)
    uint16_t chg_eff = isChgMosActive() ? 1 : 0;
    uint16_t dsg_eff = isDsgMosActive() ? 1 : 0;
    writeRegister(0x0035, chg_eff); // D2 Chg MOS Status
    writeRegister(0x0036, dsg_eff); // D2 Dsg MOS Status
    writeRegister(0x0052, chg_eff); // P81 Chg MOS Status
    writeRegister(0x0053, dsg_eff); // P81 Dsg MOS Status
}

void DalyBMSSimulator::loadSettingsFromNVS() {
    Preferences prefs;
    if (!prefs.begin(DALY_NVS_NAMESPACE, true)) {
        Serial.println("[DALY SIM] No NVS namespace yet. Using factory defaults.");
        return;
    }
    size_t storedLen = prefs.getBytesLength(DALY_NVS_KEY);
    if (storedLen != sizeof(DalyNvsState)) {
        prefs.end();
        Serial.println("[DALY SIM] No saved NVS state found. Using factory defaults.");
        return;
    }
    std::unique_ptr<DalyNvsState> st(new (std::nothrow) DalyNvsState());
    if (!st) {
        prefs.end();
        Serial.println("[DALY SIM] Out of memory reading NVS state. Using factory defaults.");
        return;
    }
    size_t readLen = prefs.getBytes(DALY_NVS_KEY, st.get(), sizeof(DalyNvsState));
    prefs.end();

    if (readLen != sizeof(DalyNvsState) || st->magic != DALY_NVS_MAGIC || st->version != DALY_NVS_VERSION) {
        Serial.println("[DALY SIM] NVS state version mismatch. Using factory defaults.");
        return;
    }

    active_chem = (st->active_chem <= 2) ? st->active_chem : 0;
    cell_count = (st->cell_count >= 1 && st->cell_count <= 48) ? st->cell_count : 16;
    ntc_count = (st->ntc_count <= 4) ? st->ntc_count : 2;
    soc_override_active = (st->soc_override_active != 0);
    bal_force_on = (st->bal_force_on != 0);
    auto_protect_enabled = ((st->reserved & 0x01) == 0);
    uint8_t pm = (uint8_t)((st->reserved >> 1) & 0x03);
    protocol_mode = (pm <= DALY_PROTO_CLASSIC) ? pm : DALY_PROTO_AUTO;
    bal_duration_s = (st->bal_duration_s >= 5 && st->bal_duration_s <= 3600) ? st->bal_duration_s : 45;
    current_ma = st->current_ma;
    nominal_capacity_mah = (st->nominal_capacity_mah > 0) ? st->nominal_capacity_mah : 25000;
    soc = (st->soc >= 0.0f && st->soc <= 100.0f) ? st->soc : 85.0f;
    memcpy(holding_registers, st->holding_registers, sizeof(holding_registers));

    balsim_active = false;
    balsim_has_backup = false;
    balsim_remaining_s = 0.0f;
    protection_mask = 0;
    setBalancerEnabled(bal_force_on);
    nvs_dirty = false;

    Serial.printf("[DALY SIM] Loaded settings from NVS (%uS, %.1f Ah)\n",
                  (unsigned)cell_count, nominal_capacity_mah / 1000.0f);
}

void DalyBMSSimulator::markSettingsDirty() {
    nvs_dirty = true;
    nvs_dirty_ms = millis();
}

void DalyBMSSimulator::saveSettingsToNVS() {
    std::unique_ptr<DalyNvsState> st(new (std::nothrow) DalyNvsState());
    if (!st) return;
    memset(st.get(), 0, sizeof(DalyNvsState));
    st->magic = DALY_NVS_MAGIC;
    st->version = DALY_NVS_VERSION;
    st->active_chem = active_chem;
    st->cell_count = cell_count;
    st->ntc_count = ntc_count;
    st->soc_override_active = soc_override_active ? 1 : 0;
    st->bal_force_on = bal_force_on ? 1 : 0;
    st->reserved = (uint8_t)((auto_protect_enabled ? 0 : 1) | ((protocol_mode & 0x03) << 1));
    st->bal_duration_s = bal_duration_s;
    st->current_ma = current_ma;
    st->nominal_capacity_mah = nominal_capacity_mah;
    st->soc = soc;
    memcpy(st->holding_registers, holding_registers, sizeof(st->holding_registers));
    if (balsim_has_backup) {
        for (int i = 0; i < 48; i++) st->holding_registers[i] = cell_voltages_backup[i];
    }

    Preferences prefs;
    if (prefs.begin(DALY_NVS_NAMESPACE, false)) {
        prefs.putBytes(DALY_NVS_KEY, st.get(), sizeof(DalyNvsState));
        prefs.end();
        nvs_dirty = false;
    }
}

void DalyBMSSimulator::clearSettingsFromNVS() {
    Preferences prefs;
    if (prefs.begin(DALY_NVS_NAMESPACE, false)) {
        prefs.clear();
        prefs.end();
    }
    nvs_dirty = false;
    Serial.println("[DALY SIM] NVS cleared (Factory Defaults active).");
}
