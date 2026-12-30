#include "ant_bms_simulator.h"
#include "ant_ble_server.h"
#include "bms_common.h"
#include "mode_manager.h"
#include <Arduino.h>
#include <Preferences.h>
#include <memory>
#include <new>
#include <string.h>

static constexpr uint32_t ANT_NVS_MAGIC = 0x414E5432UL; // "ANT2"
static constexpr uint16_t ANT_NVS_VERSION = 2;
static constexpr const char* ANT_NVS_NAMESPACE = "ant_sim";
static constexpr const char* ANT_NVS_KEY = "state";

AntBMSSimulator* g_antBmsSim = nullptr;

AntBMSSimulator::AntBMSSimulator() {
    cell_count = 16;
    ntc_count = 4;
    mos_temp = 30.0f;
    bal_temp = 28.0f;
    current_a = 0.0f;
    soc = 85.0f;
    uptime_s = 0;
    protection_mask = 0;
    warning_mask = 0;
    
    battery_status_override = 0xFF;
    chg_mos_status = 1;
    dsg_mos_status = 1;
    bal_status = 0;
    
    authenticated = false;
    
    for (int i = 0; i < ANT_MAX_CELLS; i++) {
        cell_voltages[i] = 4.000f; // Rest liegt bei 4V
    }
    cell_voltages[1] = 3.940f; // Tiefste Zelle (Cell 2, 0.06V diff)
    for (int i = 0; i < ANT_MAX_NTC; i++) ntc_temps[i] = 25.0f;
    memset(history_counts, 0, sizeof(history_counts));
    history_counts[13] = 42;
    history_counts[14] = 42;
    memset(settings_map, 0, sizeof(settings_map));
    memset(telemetry_buf, 0, sizeof(telemetry_buf));
    authenticated = true; // Always authenticated by default
}

AntBMSSimulator::~AntBMSSimulator() {}

void AntBMSSimulator::init() {
    applyPreset("default");
    loadSettingsFromNVS();
    updateCalculatedFields();
}

void AntBMSSimulator::update(uint32_t delta_ms) {
    if (delta_ms > 200) delta_ms = 200; // Prevent massive jumps from blocking calls
    static uint32_t uptime_accum = 0;
    uptime_accum += delta_ms;

    // Balancing simulation
    if (balsim_active) {
        float min_v = 100.0f;
        float max_v = 0.0f;
        for (uint8_t i = 0; i < cell_count; i++) {
            if (cell_voltages[i] < min_v) min_v = cell_voltages[i];
            if (cell_voltages[i] > max_v) max_v = cell_voltages[i];
        }

        uint16_t diff_off_mv = settings_map[0x0092] | (settings_map[0x0093] << 8);
        float target_diff = diff_off_mv / 1000.0f;
        if (target_diff < 0.001f || target_diff > 0.5f) target_diff = 0.005f;

        bool all_balanced = ((max_v - min_v) <= target_diff);
        float dt = delta_ms / 1000.0f;

        if (all_balanced || balsim_remaining_s <= dt) {
            balsim_active = false;
            balsim_remaining_s = 0.0f;
            if (balsim_has_backup) {
                memcpy(cell_voltages, cell_voltages_backup, sizeof(cell_voltages));
                balsim_has_backup = false;
            }
            if (bal_force_on) {
                bal_status = 0x05; // ManualBalance
                warning_mask &= ~(1ULL << 29);
                warning_mask |= (1ULL << 25);
                bal_status_mask = (cell_count >= 32) ? 0xFFFFFFFFUL : ((1UL << cell_count) - 1UL);
            } else {
                bal_status = 0x00;
                warning_mask &= ~((1ULL << 29) | (1ULL << 25));
                bal_status_mask = 0;
            }
            updateCalculatedFields();
            Serial.println("[ANT SIM] Balancing completed. Previous cell values restored.");
        } else {
            int balance_candidates[ANT_MAX_CELLS];
            int candidate_count = 0;
            float excess_sum = 0.0f;
            for (uint8_t i = 0; i < cell_count; i++) {
                if (cell_voltages[i] > min_v + target_diff) {
                    balance_candidates[candidate_count++] = i;
                    excess_sum += (cell_voltages[i] - (min_v + target_diff));
                }
            }

            for (int i = 0; i < candidate_count; i++) {
                for (int j = i + 1; j < candidate_count; j++) {
                    if (cell_voltages[balance_candidates[j]] > cell_voltages[balance_candidates[i]]) {
                        int temp = balance_candidates[i];
                        balance_candidates[i] = balance_candidates[j];
                        balance_candidates[j] = temp;
                    }
                }
            }

            int active_count = (candidate_count > 4) ? 4 : candidate_count;
            float step_per_cell = 0.0f;
            if (active_count > 0 && balsim_remaining_s > 0.05f) {
                float by_sum = (excess_sum * (dt / balsim_remaining_s)) / (float)active_count;
                float by_max = ((max_v - (min_v + target_diff)) * (dt / balsim_remaining_s));
                step_per_cell = (by_sum > by_max) ? by_sum : by_max;
            }
            balsim_remaining_s -= dt;

            bal_status = 0x04; // AutoBalance
            warning_mask |= (1ULL << 29) | (1ULL << 25);
            bal_status_mask = 0;
            for (int i = 0; i < active_count; i++) {
                int idx = balance_candidates[i];
                cell_voltages[idx] -= step_per_cell;
                if (cell_voltages[idx] < min_v + target_diff) cell_voltages[idx] = min_v + target_diff;
                bal_status_mask |= (1UL << idx);
            }
            updateCalculatedFields();
        }
    } else if (bal_force_on) {
        bal_status = 0x05;
        bal_status_mask = (cell_count >= 32) ? 0xFFFFFFFFUL : ((1UL << cell_count) - 1UL);
    } else if (bal_status == 0) {
        bal_status_mask = 0;
    }

    if (uptime_accum >= 1000) {
        uptime_s += (uptime_accum / 1000);
        uptime_accum %= 1000;
        updateCalculatedFields();
    }

    if (nvs_dirty && (millis() - nvs_dirty_ms >= 400)) {
        saveSettingsToNVS();
    }

    if (protection_mask != 0) {
        statusLed.setState(LED_STATE_ALARM);
    } else {
        statusLed.setState(antBleServer.isConnected() ? LED_STATE_CONNECTED : LED_STATE_ADV);
    }
}

uint16_t AntBMSSimulator::calculateCRC16(const uint8_t* data, size_t len) {
    return bms_crc16_modbus(data, len);
}

void AntBMSSimulator::setCellVoltage(uint8_t cell_index_1_based, float volts) {
    if (cell_index_1_based > 0 && cell_index_1_based <= ANT_MAX_CELLS) {
        stopBalancing();
        cell_voltages[cell_index_1_based - 1] = volts;
        updateCalculatedFields();
    }
}

void AntBMSSimulator::setAllCellVoltages(float volts) {
    stopBalancing();
    uint16_t cur_diff_mv = 0;
    if (cell_count >= 2) {
        float min_v = 100.0f, max_v = 0.0f;
        for (uint8_t i = 0; i < cell_count; i++) {
            if (cell_voltages[i] < min_v) min_v = cell_voltages[i];
            if (cell_voltages[i] > max_v) max_v = cell_voltages[i];
        }
        if (max_v > min_v) cur_diff_mv = (uint16_t)roundf((max_v - min_v) * 1000.0f);
    }
    for (uint8_t i = 0; i < ANT_MAX_CELLS; i++) cell_voltages[i] = volts;
    soc_override_active = false;
    if (cur_diff_mv > 0 && cell_count >= 2) {
        setCellDiffMv(cur_diff_mv);
    } else {
        updateCalculatedFields();
    }
}

void AntBMSSimulator::setCellDiffMv(uint16_t diff_mv) {
    stopBalancing();
    if (cell_count == 0) return;
    float sum = 0.0f;
    for (int i = 0; i < cell_count; i++) sum += cell_voltages[i];
    float avg = sum / cell_count;

    if (diff_mv == 0 || cell_count < 2) {
        for (int i = 0; i < ANT_MAX_CELLS; i++) cell_voltages[i] = avg;
        updateCalculatedFields();
        return;
    }

    float diff_v = diff_mv / 1000.0f;
    float v_low = avg - (diff_v * 0.5f);
    float v_high = v_low + diff_v;
    if (v_low < 0.500f) {
        v_low = 0.500f;
        v_high = v_low + diff_v;
    }

    for (int i = 0; i < ANT_MAX_CELLS; i++) {
        if (i >= cell_count) {
            cell_voltages[i] = avg;
        } else if (i == 0) {
            cell_voltages[i] = v_low;
        } else if (i == 1) {
            cell_voltages[i] = v_high;
        } else {
            float frac = (float)((i * 37) % 100) / 100.0f;
            cell_voltages[i] = v_low + frac * diff_v;
        }
    }
    updateCalculatedFields();
}

void AntBMSSimulator::setCapacityAh(float ah) {
    if (ah < 0.5f) ah = 0.5f;
    uint32_t nom_uah = (uint32_t)roundf(ah * 1000000.0f);
    uint32_t rem_uah = (uint32_t)roundf(nom_uah * (soc / 100.0f));
    uint64_t tot_uah = (uint64_t)history_counts[14] * (uint64_t)nom_uah;
    uint32_t tot_uah32 = (tot_uah > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)tot_uah;
    memcpy(&settings_map[0x00A2], &nom_uah, 4);
    memcpy(&settings_map[0x00A6], &rem_uah, 4);
    memcpy(&settings_map[0x00AA], &tot_uah32, 4);
    updateCalculatedFields();
}

void AntBMSSimulator::setCycles(uint16_t cyc) {
    history_counts[14] = cyc;
    uint64_t tot_uah = (uint64_t)cyc * (uint64_t)roundf(getCapacityAh() * 1000000.0f);
    uint32_t tot_uah32 = (tot_uah > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)tot_uah;
    memcpy(&settings_map[0x00AA], &tot_uah32, 4);
    updateCalculatedFields();
}

float AntBMSSimulator::getCapacityAh() const {
    uint32_t nom_uah = 0;
    memcpy(&nom_uah, &settings_map[0x00A2], 4);
    return (nom_uah > 0) ? (nom_uah / 1000000.0f) : 25.0f;
}

void AntBMSSimulator::setPackCurrent(float amps) {
    current_a = amps;
    
    // Auto-update WarningInfo bits based on current
    if (current_a > 0) {
        warning_mask |= (1ULL << 18); // Charging
        warning_mask |= (1ULL << 22); // ChargerIn
        warning_mask &= ~(1ULL << 19); // Clear Discharging
    } else if (current_a < 0) {
        warning_mask &= ~(1ULL << 18); // Clear Charging
        warning_mask &= ~(1ULL << 22); // Clear ChargerIn
        warning_mask |= (1ULL << 19); // Discharging
    } else {
        warning_mask &= ~(1ULL << 18);
        warning_mask &= ~(1ULL << 22);
        warning_mask &= ~(1ULL << 19);
    }
    
    updateCalculatedFields();
}

void AntBMSSimulator::resetAuth() {
    // authenticated = false; // User wants this to be permanently true
    Serial.println("[ANT] Auth state reset requested, but ignored (permanently true).");
}

void AntBMSSimulator::setSOC(uint8_t soc_percent) {
    if (soc_percent <= 100) {
        soc = soc_percent;
        soc_override_active = true;
    }
    updateCalculatedFields();
}

void AntBMSSimulator::setPackTemp(uint8_t sensor_index_1_based, float temp_celsius) {
    if (sensor_index_1_based > 0 && sensor_index_1_based <= ntc_count) {
        ntc_temps[sensor_index_1_based - 1] = temp_celsius;
        updateCalculatedFields();
    }
}

void AntBMSSimulator::setProtectionFlag(uint8_t bit_index, bool active) {
    if (bit_index < 64) {
        if (active) manual_protection_mask |= (1ULL << bit_index);
        else manual_protection_mask &= ~(1ULL << bit_index);
        updateCalculatedFields();
    }
}

void AntBMSSimulator::setProtectionMask(uint64_t mask) {
    manual_protection_mask = mask;
    updateCalculatedFields();
}

void AntBMSSimulator::clearAllProtections() {
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    updateCalculatedFields();
}

void AntBMSSimulator::setAutoProtectEnabled(bool en) {
    auto_protect_enabled = en;
    if (!en) {
        auto_protection_mask = 0;
        auto_warning_mask = 0;
    }
    suppress_counter_inc = true;
    updateCalculatedFields();
    suppress_counter_inc = false;
}

void AntBMSSimulator::clearAllWarnings() {
    manual_warning_mask = 0;
    auto_warning_mask = 0;
    updateCalculatedFields();
}

void AntBMSSimulator::setWarningFlag(uint8_t bit_index, bool active) {
    if (bit_index < 64) {
        if (active) manual_warning_mask |= (1ULL << bit_index);
        else manual_warning_mask &= ~(1ULL << bit_index);
        updateCalculatedFields();
    }
}

float AntBMSSimulator::getTotalVoltage() const {
    float sum = 0;
    for (uint8_t i = 0; i < cell_count; i++) sum += cell_voltages[i];
    return sum;
}

float AntBMSSimulator::getPackCurrent() const {
    return current_a;
}

void AntBMSSimulator::setBatteryStatusOverride(uint8_t status) {
    battery_status_override = status;
    updateCalculatedFields();
}

uint8_t AntBMSSimulator::getEffectiveBatteryStatus() const {
    if (battery_status_override != 0xFF) {
        return battery_status_override;
    }
    return (protection_mask != 0) ? 0x05 : (current_a > 0 ? 0x02 : (current_a < 0 ? 0x03 : 0x01));
}

void AntBMSSimulator::setChgMosStatus(uint8_t status) {
    chg_mos_manual_on = (status == 0x01);
    chg_mos_status = status;
    updateCalculatedFields();
}

void AntBMSSimulator::setDsgMosStatus(uint8_t status) {
    dsg_mos_manual_on = (status == 0x01);
    dsg_mos_status = status;
    updateCalculatedFields();
}

void AntBMSSimulator::triggerUnbalance() {
    if (cell_count < 2) return;
    float sum = 0.0f;
    for (int i = 0; i < cell_count; i++) sum += cell_voltages[i];
    float avg = sum / cell_count;

    uint16_t uvp_mv = settings_map[0x000C] | (settings_map[0x000D] << 8);
    uint16_t ovp_mv = settings_map[0x0000] | (settings_map[0x0001] << 8);
    float v_min_bound = (uvp_mv > 1000) ? (uvp_mv / 1000.0f + 0.05f) : 2.0f;
    float v_max_bound = (ovp_mv > 1500) ? (ovp_mv / 1000.0f - 0.02f) : 4.2f;

    static uint8_t last_min_idx = 255;
    uint8_t min_idx = (uint8_t)(esp_random() % cell_count);
    if (min_idx == last_min_idx) min_idx = (min_idx + 3) % cell_count;
    last_min_idx = min_idx;

    for (int i = 0; i < ANT_MAX_CELLS; i++) {
        if (i >= cell_count) {
            cell_voltages[i] = avg;
        } else if (i == min_idx) {
            cell_voltages[i] = constrain(avg - 0.045f, v_min_bound, v_max_bound);
        } else {
            float jitter_mv = 8.0f + (float)(esp_random() % 31);
            cell_voltages[i] = constrain(avg + (jitter_mv / 1000.0f), v_min_bound, v_max_bound);
        }
    }
}

void AntBMSSimulator::setBalDuration(uint16_t sec) {
    if (sec < 5) sec = 5;
    if (sec > 3600) sec = 3600;
    bal_duration_s = sec;
    if (balsim_active) balsim_remaining_s = (float)bal_duration_s;
}

void AntBMSSimulator::setBalancerEnabled(bool en) {
    bal_force_on = en;
    if (!en && balsim_active) {
        stopBalancing();
    }
    if (en && !balsim_active) {
        bal_status = 0x05; // ManualBalance
        warning_mask &= ~(1ULL << 29);
        warning_mask |= (1ULL << 25);
        bal_status_mask = (cell_count >= 32) ? 0xFFFFFFFFUL : ((1UL << cell_count) - 1UL);
    } else if (!en) {
        bal_status = 0x00;
        warning_mask &= ~((1ULL << 29) | (1ULL << 25));
        bal_status_mask = 0;
    }
    updateCalculatedFields();
}

void AntBMSSimulator::startBalancing(bool createDrift) {
    if (!balsim_has_backup) {
        memcpy(cell_voltages_backup, cell_voltages, sizeof(cell_voltages));
        balsim_has_backup = true;
    }
    if (createDrift) {
        triggerUnbalance();
    }
    float min_v = 10.0f, max_v = 0.0f;
    for (int i = 0; i < cell_count; i++) {
        if (cell_voltages[i] < min_v) min_v = cell_voltages[i];
        if (cell_voltages[i] > max_v) max_v = cell_voltages[i];
    }
    uint16_t diff_off_mv = settings_map[0x0092] | (settings_map[0x0093] << 8);
    float target_diff = (diff_off_mv > 0 && diff_off_mv <= 500) ? (diff_off_mv / 1000.0f) : 0.005f;
    if ((max_v - min_v) > target_diff) {
        balsim_active = true;
        balsim_remaining_s = (float)bal_duration_s;
        bal_status = 0x04;
        warning_mask |= (1ULL << 29) | (1ULL << 25);
    } else {
        stopBalancing();
    }
    updateCalculatedFields();
}

void AntBMSSimulator::stopBalancing() {
    bool wasActive = balsim_active || balsim_has_backup;
    balsim_active = false;
    balsim_remaining_s = 0.0f;
    if (balsim_has_backup) {
        memcpy(cell_voltages, cell_voltages_backup, sizeof(cell_voltages));
        balsim_has_backup = false;
    }
    if (bal_force_on) {
        bal_status = 0x05;
        warning_mask &= ~(1ULL << 29);
        warning_mask |= (1ULL << 25);
        bal_status_mask = (cell_count >= 32) ? 0xFFFFFFFFUL : ((1UL << cell_count) - 1UL);
    } else {
        bal_status = 0x00;
        warning_mask &= ~((1ULL << 29) | (1ULL << 25));
        bal_status_mask = 0;
    }
    if (wasActive) updateCalculatedFields();
}

void AntBMSSimulator::setBalancingStatus(uint8_t status) {
    bal_status = status;
    updateCalculatedFields();
}

void AntBMSSimulator::syncPackVoltageLimits() {
    auto setU16 = [&](uint16_t addr, uint16_t val) {
        settings_map[addr] = val & 0xFF;
        settings_map[addr + 1] = (val >> 8) & 0xFF;
    };
    uint16_t ovp = settings_map[0x0000] | (settings_map[0x0001] << 8);
    uint16_t ovpr = settings_map[0x0002] | (settings_map[0x0003] << 8);
    uint16_t uvp = settings_map[0x000C] | (settings_map[0x000D] << 8);
    uint16_t uvpr = settings_map[0x000E] | (settings_map[0x000F] << 8);
    uint16_t ovw = settings_map[0x0020] | (settings_map[0x0021] << 8);
    uint16_t ovwr = settings_map[0x0022] | (settings_map[0x0023] << 8);
    uint16_t uvw = settings_map[0x0028] | (settings_map[0x0029] << 8);
    uint16_t uvwr = settings_map[0x002A] | (settings_map[0x002B] << 8);
    if (ovp > 0)  setU16(0x0008, (uint16_t)((cell_count * (uint32_t)ovp) / 100));
    if (ovpr > 0) setU16(0x000A, (uint16_t)((cell_count * (uint32_t)ovpr) / 100));
    if (uvp > 0)  setU16(0x0014, (uint16_t)((cell_count * (uint32_t)uvp) / 100));
    if (uvpr > 0) setU16(0x0016, (uint16_t)((cell_count * (uint32_t)uvpr) / 100));
    if (ovw > 0)  setU16(0x0024, (uint16_t)((cell_count * (uint32_t)ovw) / 100));
    if (ovwr > 0) setU16(0x0026, (uint16_t)((cell_count * (uint32_t)ovwr) / 100));
    if (uvw > 0)  setU16(0x002C, (uint16_t)((cell_count * (uint32_t)uvw) / 100));
    if (uvwr > 0) setU16(0x002E, (uint16_t)((cell_count * (uint32_t)uvwr) / 100));
}

void AntBMSSimulator::updateCalculatedFields() {
    // Sync cell_count from settings_map
    uint16_t map_cell_count = settings_map[0x009A] | (settings_map[0x009B] << 8);
    if (map_cell_count >= 1 && map_cell_count <= ANT_MAX_CELLS) {
        cell_count = (uint8_t)map_cell_count;
    }

    // Dynamic SOC from ANT 11-point OCV curve (0x00AE = 100% down to 0x00C2 = 0%) when not locked
    if (!soc_override_active && cell_count > 0) {
        float sum_cells = 0.0f;
        for (uint8_t i = 0; i < cell_count; i++) sum_cells += cell_voltages[i];
        float avg_mv = (sum_cells / cell_count) * 1000.0f;
        uint16_t ocv_asc[11];
        for (int i = 0; i < 11; i++) {
            uint16_t addr = 0x00C2 - (i * 2); // 0% up to 100%
            ocv_asc[i] = settings_map[addr] | (settings_map[addr + 1] << 8);
        }
        if (ocv_asc[10] > ocv_asc[0]) {
            if (avg_mv <= ocv_asc[0]) soc = 0.0f;
            else if (avg_mv >= ocv_asc[10]) soc = 100.0f;
            else {
                for (int i = 0; i < 10; i++) {
                    if (avg_mv >= ocv_asc[i] && avg_mv <= ocv_asc[i + 1]) {
                        float range = (float)(ocv_asc[i + 1] - ocv_asc[i]);
                        soc = (range > 0) ? roundf(i * 10.0f + ((avg_mv - ocv_asc[i]) / range) * 10.0f) : (i * 10.0f);
                        break;
                    }
                }
            }
        }
    }

    // Real-time threshold protection & warning evaluation against settings_map (NVS)
    auto rdU16 = [&](uint16_t addr) -> int32_t {
        return (int32_t)(uint16_t)(settings_map[addr] | (settings_map[addr + 1] << 8));
    };
    auto rdS16 = [&](uint16_t addr) -> int32_t {
        return (int32_t)(int16_t)(settings_map[addr] | (settings_map[addr + 1] << 8));
    };

    int32_t min_cell_mv = 99999, max_cell_mv = 0, sum_cell_mv = 0;
    for (uint8_t i = 0; i < cell_count; i++) {
        int32_t mv = (int32_t)roundf(cell_voltages[i] * 1000.0f);
        sum_cell_mv += mv;
        if (mv < min_cell_mv) min_cell_mv = mv;
        if (mv > max_cell_mv) max_cell_mv = mv;
    }
    if (cell_count == 0) { min_cell_mv = 0; max_cell_mv = 0; }
    int32_t diff_mv = (max_cell_mv >= min_cell_mv) ? (max_cell_mv - min_cell_mv) : 0;
    int32_t pack_01v = (sum_cell_mv + 50) / 100;

    int32_t min_ntc_c = (ntc_count > 0) ? 9999 : (int32_t)roundf(mos_temp);
    int32_t max_ntc_c = (ntc_count > 0) ? -9999 : (int32_t)roundf(mos_temp);
    for (uint8_t i = 0; i < ntc_count; i++) {
        int32_t tc = (int32_t)roundf(ntc_temps[i]);
        if (tc < min_ntc_c) min_ntc_c = tc;
        if (tc > max_ntc_c) max_ntc_c = tc;
    }
    int32_t mos_c = (int32_t)roundf(mos_temp);
    int32_t curr_01a = (int32_t)roundf(current_a * 10.0f);
    int32_t curr_abs_a = (int32_t)roundf(fabsf(current_a));
    int32_t soc_pct = (int32_t)roundf(soc);

    uint64_t prev_p = auto_protection_mask;
    uint64_t next_p = 0;
    if (auto_protect_enabled) {
        if (bms_hyst_hi((prev_p & (1ULL << 1)) != 0, max_cell_mv, rdU16(0x0000), rdU16(0x0002))) next_p |= (1ULL << 1);
        if (bms_hyst_hi((prev_p & (1ULL << 2)) != 0, max_cell_mv, rdU16(0x0004), rdU16(0x0006))) next_p |= (1ULL << 2);
        if (bms_hyst_hi((prev_p & (1ULL << 3)) != 0, pack_01v,    rdU16(0x0008), rdU16(0x000A))) next_p |= (1ULL << 3);
        if (bms_hyst_lo((prev_p & (1ULL << 4)) != 0, min_cell_mv, rdU16(0x000C), rdU16(0x000E))) next_p |= (1ULL << 4);
        if (bms_hyst_lo((prev_p & (1ULL << 5)) != 0, min_cell_mv, rdU16(0x0010), rdU16(0x0012))) next_p |= (1ULL << 5);
        if (bms_hyst_lo((prev_p & (1ULL << 6)) != 0, pack_01v,    rdU16(0x0014), rdU16(0x0016))) next_p |= (1ULL << 6);
        if (bms_hyst_hi((prev_p & (1ULL << 7)) != 0, diff_mv,     rdU16(0x0018), rdU16(0x001A))) next_p |= (1ULL << 7);

        if (current_a >= -0.05f) {
            if (bms_hyst_hi((prev_p & (1ULL << 8)) != 0,  max_ntc_c, rdS16(0x0038), rdS16(0x003A), true)) next_p |= (1ULL << 8);
            if (bms_hyst_lo((prev_p & (1ULL << 11)) != 0, min_ntc_c, rdS16(0x0048), rdS16(0x004A), true)) next_p |= (1ULL << 11);
        }
        if (current_a <= 0.05f) {
            if (bms_hyst_hi((prev_p & (1ULL << 9)) != 0,  max_ntc_c, rdS16(0x003C), rdS16(0x003E), true)) next_p |= (1ULL << 9);
            if (bms_hyst_lo((prev_p & (1ULL << 12)) != 0, min_ntc_c, rdS16(0x004C), rdS16(0x004E), true)) next_p |= (1ULL << 12);
        }
        if (bms_hyst_hi((prev_p & (1ULL << 10)) != 0, mos_c, rdS16(0x0040), rdS16(0x0042), true)) next_p |= (1ULL << 10);

        int32_t chg_ocp_01a = rdU16(0x0068);
        int32_t dsg_ocp_01a = rdU16(0x006C);
        int32_t scp_a       = rdU16(0x0074);
        if (chg_ocp_01a > 0 && bms_hyst_hi((prev_p & (1ULL << 13)) != 0, curr_01a,  chg_ocp_01a, (chg_ocp_01a * 95) / 100)) next_p |= (1ULL << 13);
        if (dsg_ocp_01a > 0 && bms_hyst_hi((prev_p & (1ULL << 14)) != 0, -curr_01a, dsg_ocp_01a, (dsg_ocp_01a * 95) / 100)) next_p |= (1ULL << 14);
        if (scp_a > 0 && curr_abs_a >= scp_a) next_p |= (1ULL << 16);
    }

    if (!chg_mos_manual_on) next_p |= (1ULL << 21); // ManualOFF_ChargeMOS1
    if (!dsg_mos_manual_on) next_p |= (1ULL << 17); // ManualOFF_DischargeMOS1

    uint64_t rising_p = next_p & ~prev_p;
    if (auto_protect_enabled && rising_p && !suppress_counter_inc) {
        static const uint8_t bit_to_hist[13] = {1, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 16};
        for (int k = 0; k < 13; k++) {
            if ((rising_p & (1ULL << bit_to_hist[k])) && history_counts[k] < 65535) {
                history_counts[k]++;
            }
        }
    }
    auto_protection_mask = next_p;
    protection_mask = manual_protection_mask | auto_protection_mask;

    // Evaluate ANT Warnings (bits 0..13) + dynamic status bits (18,19,22,23,24,25,29)
    uint64_t prev_w = auto_warning_mask;
    uint64_t next_w = 0;
    if (auto_protect_enabled) {
        if (bms_hyst_hi((prev_w & (1ULL << 0)) != 0, max_cell_mv, rdU16(0x0020), rdU16(0x0022))) next_w |= (1ULL << 0);
        if (bms_hyst_hi((prev_w & (1ULL << 1)) != 0, pack_01v,    rdU16(0x0024), rdU16(0x0026))) next_w |= (1ULL << 1);
        if (bms_hyst_lo((prev_w & (1ULL << 2)) != 0, min_cell_mv, rdU16(0x0028), rdU16(0x002A))) next_w |= (1ULL << 2);
        if (bms_hyst_lo((prev_w & (1ULL << 3)) != 0, pack_01v,    rdU16(0x002C), rdU16(0x002E))) next_w |= (1ULL << 3);
        if (bms_hyst_hi((prev_w & (1ULL << 4)) != 0, diff_mv,     rdU16(0x0030), rdU16(0x0032))) next_w |= (1ULL << 4);

        if (current_a >= -0.05f) {
            if (bms_hyst_hi((prev_w & (1ULL << 5)) != 0, max_ntc_c, rdS16(0x0050), rdS16(0x0052), true)) next_w |= (1ULL << 5);
            if (bms_hyst_lo((prev_w & (1ULL << 7)) != 0, min_ntc_c, rdS16(0x0060), rdS16(0x0062), true)) next_w |= (1ULL << 7);
        }
        if (current_a <= 0.05f) {
            if (bms_hyst_hi((prev_w & (1ULL << 6)) != 0, max_ntc_c, rdS16(0x0054), rdS16(0x0056), true)) next_w |= (1ULL << 6);
            if (bms_hyst_lo((prev_w & (1ULL << 8)) != 0, min_ntc_c, rdS16(0x0064), rdS16(0x0066), true)) next_w |= (1ULL << 8);
        }
        if (bms_hyst_hi((prev_w & (1ULL << 9)) != 0,  mos_c,     rdS16(0x0058), rdS16(0x005A), true)) next_w |= (1ULL << 9);
        if (bms_hyst_hi((prev_w & (1ULL << 10)) != 0, curr_01a,  rdU16(0x007C), rdU16(0x007E)))       next_w |= (1ULL << 10);
        if (bms_hyst_hi((prev_w & (1ULL << 11)) != 0, -curr_01a, rdU16(0x0080), rdU16(0x0082)))       next_w |= (1ULL << 11);

        int32_t soc_lo1 = rdU16(0x0084);
        int32_t soc_lo2 = rdU16(0x0086);
        if (soc_lo1 > 0 && soc_pct <= soc_lo1) next_w |= (1ULL << 12);
        if (soc_lo2 > 0 && soc_pct <= soc_lo2) next_w |= (1ULL << 13);
    }

    // Derive effective Charge & Discharge MOSFET statuses from manual switch + active protections
    if (!chg_mos_manual_on || (protection_mask & (1ULL << 21))) {
        chg_mos_status = 0x0F; // Manual OFF
    } else if (protection_mask & ((1ULL << 1) | (1ULL << 2) | (1ULL << 3))) {
        chg_mos_status = 0x02; // OVP cutoff
    } else if (protection_mask & ((1ULL << 13) | (1ULL << 16))) {
        chg_mos_status = 0x04; // OCP / Short cutoff
    } else if (protection_mask & ((1ULL << 8) | (1ULL << 10) | (1ULL << 11))) {
        chg_mos_status = 0x07; // Temp cutoff
    } else {
        chg_mos_status = 0x01; // ON
        next_w |= (1ULL << 23); // ChargeMOSon
    }

    if (!dsg_mos_manual_on || (protection_mask & (1ULL << 17))) {
        dsg_mos_status = 0x0F; // Manual OFF
    } else if (protection_mask & ((1ULL << 4) | (1ULL << 5) | (1ULL << 6))) {
        dsg_mos_status = 0x03; // UVP cutoff
    } else if (protection_mask & ((1ULL << 14) | (1ULL << 16))) {
        dsg_mos_status = 0x04; // OCP / Short cutoff
    } else if (protection_mask & ((1ULL << 9) | (1ULL << 10) | (1ULL << 12))) {
        dsg_mos_status = 0x07; // Temp cutoff
    } else if (protection_mask & (1ULL << 7)) {
        dsg_mos_status = 0x0D; // Cell Diff cutoff
    } else {
        dsg_mos_status = 0x01; // ON
        next_w |= (1ULL << 24); // DischargeMOSon
    }

    if (current_a > 0.05f && chg_mos_status == 0x01) {
        next_w |= (1ULL << 18) | (1ULL << 22); // Charging + ChargerIn
    } else if (current_a < -0.05f && dsg_mos_status == 0x01) {
        next_w |= (1ULL << 19); // Discharging
    }
    if (balsim_active) {
        next_w |= (1ULL << 25) | (1ULL << 29);
    } else if (bal_force_on) {
        next_w |= (1ULL << 25);
    }

    auto_warning_mask = next_w;
    warning_mask = manual_warning_mask | auto_warning_mask;

    // Build modern ANT telemetry frame
    uint8_t* buf = telemetry_buf;
    buf[0] = 0x7E;
    buf[1] = 0xA1;
    buf[2] = 0x11; // Response Function for Status
    buf[3] = 0x00;
    buf[4] = 0x00;
    
    // Will set length (buf[5]) later
    
    // Offset 6: Permissions
    buf[6] = 0x05; // Set to 5 (Level 5) to see if app auto-authenticates
    // Offset 7: Battery Status Code
    buf[7] = getEffectiveBatteryStatus();
    // Offset 8: NTC count
    buf[8] = ntc_count;
    // Offset 9: Cell count
    buf[9] = cell_count;
    
    // Offset 10..17: Protection Bitmask (LE)
    memcpy(&buf[10], &protection_mask, 8);
    // Offset 18..25: Warning Bitmask (LE)
    memcpy(&buf[18], &warning_mask, 8);
    // Offset 26..33: Balancing Active
    uint32_t bal_mask_32 = bal_status_mask;
    if (bal_status != 0 && bal_mask_32 == 0) {
        float min_v = 100.0f;
        for (uint8_t i = 0; i < cell_count; i++) {
            if (cell_voltages[i] < min_v) min_v = cell_voltages[i];
        }
        int active_count = 0;
        for (uint8_t i = 0; i < cell_count; i++) {
            if (cell_voltages[i] > min_v + 0.001f) {
                bal_mask_32 |= (1UL << i);
                active_count++;
                if (active_count >= 4) break; // Simulate max 4 cells balancing
            }
        }
    }
    memcpy(&buf[26], &bal_mask_32, 4);
    
    // We already copied 4 bytes to offset 26.
    // The next field is cell voltages dynamically at offset 34.
    
    uint16_t offset = 34;
    float max_v = 0, min_v = 100.0f, sum_v = 0;
    uint16_t max_id = 0, min_id = 0;
    
    // Offset 34..: Cell voltages
    for (uint8_t i = 0; i < cell_count; i++) {
        uint16_t v = (uint16_t)(cell_voltages[i] * 1000.0f);
        buf[offset++] = v & 0xFF;
        buf[offset++] = (v >> 8) & 0xFF;
        sum_v += cell_voltages[i];
        if (cell_voltages[i] > max_v) { max_v = cell_voltages[i]; max_id = i + 1; }
        if (cell_voltages[i] < min_v) { min_v = cell_voltages[i]; min_id = i + 1; }
    }
    
    // NTC temps
    for (uint8_t i = 0; i < ntc_count; i++) {
        int16_t t = (int16_t)(ntc_temps[i]);
        buf[offset++] = t & 0xFF;
        buf[offset++] = (t >> 8) & 0xFF;
    }
    
    // MOS Temp
    int16_t mt = (int16_t)mos_temp;
    buf[offset++] = mt & 0xFF; buf[offset++] = (mt >> 8) & 0xFF;
    // BAL Temp
    int16_t bt = (int16_t)bal_temp;
    buf[offset++] = bt & 0xFF; buf[offset++] = (bt >> 8) & 0xFF;
    
    // Total Voltage (x 0.01)
    uint16_t tot_v = (uint16_t)(sum_v * 100.0f);
    buf[offset++] = tot_v & 0xFF; buf[offset++] = (tot_v >> 8) & 0xFF;
    
    // Current (x 0.1)
    int16_t cur = (int16_t)(current_a * 10.0f);
    buf[offset++] = cur & 0xFF; buf[offset++] = (cur >> 8) & 0xFF;
    
    // SOC
    uint16_t s = (uint16_t)soc;
    buf[offset++] = s & 0xFF; buf[offset++] = (s >> 8) & 0xFF;
    
    // SOH
    buf[offset++] = 100; buf[offset++] = 0;
    
    // Charge MOS Status
    buf[offset++] = chg_mos_status;
    // Discharge MOS Status
    buf[offset++] = dsg_mos_status;
    // Balancer Status
    buf[offset++] = bal_status;
    
    // Padding / Reserved byte at offset 49 + N*2 + T*2
    buf[offset++] = 0x00;
    
    // NennkapazitÃƒÆ’Ã‚Â¤t (uint32 uAh)
    uint32_t nom_cap;
    memcpy(&nom_cap, &settings_map[0x00A2], 4);
    if (nom_cap == 0) nom_cap = 100000000;
    memcpy(&buf[offset], &nom_cap, 4); offset += 4;
    
    // RestkapazitÃƒÆ’Ã‚Â¤t
    uint32_t rem_cap = nom_cap * (soc / 100.0f);
    memcpy(&buf[offset], &rem_cap, 4); offset += 4;
    
    // Zyklenerfassungs-Kapazitaet (mAh): cycles * nominal capacity
    uint64_t cyc_mah64 = ((uint64_t)history_counts[14] * (uint64_t)nom_cap) / 1000ULL;
    uint32_t cyc_cap = (cyc_mah64 > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)cyc_mah64;
    memcpy(&buf[offset], &cyc_cap, 4); offset += 4;
    
    // Leistung (W)
    int32_t pwr = (int32_t)(sum_v * current_a);
    memcpy(&buf[offset], &pwr, 4); offset += 4;
    
    // Uptime
    memcpy(&buf[offset], &uptime_s, 4); offset += 4;
    
    // Ausgleichsmaske uint32
    uint32_t bm = bal_mask_32;
    memcpy(&buf[offset], &bm, 4); offset += 4;
    
    // Max V
    uint16_t mx_v = (uint16_t)(max_v * 1000.0f);
    buf[offset++] = mx_v & 0xFF; buf[offset++] = (mx_v >> 8) & 0xFF;
    buf[offset++] = max_id & 0xFF; buf[offset++] = (max_id >> 8) & 0xFF;
    
    // Min V
    uint16_t mn_v = (uint16_t)(min_v * 1000.0f);
    buf[offset++] = mn_v & 0xFF; buf[offset++] = (mn_v >> 8) & 0xFF;
    buf[offset++] = min_id & 0xFF; buf[offset++] = (min_id >> 8) & 0xFF;
    
    // Diff V
    uint16_t df_v = mx_v - mn_v;
    buf[offset++] = df_v & 0xFF; buf[offset++] = (df_v >> 8) & 0xFF;
    
    // Avg V
    uint16_t av_v = (uint16_t)((sum_v / cell_count) * 1000.0f);
    buf[offset++] = av_v & 0xFF; buf[offset++] = (av_v >> 8) & 0xFF;
    
    // MOS V D-S
    buf[offset++] = 0; buf[offset++] = 0;
    // Dischg MOS drive V
    buf[offset++] = 100; buf[offset++] = 0;
    // Chg MOS drive V
    buf[offset++] = 100; buf[offset++] = 0;
    // Comparator
    buf[offset++] = 0; buf[offset++] = 0;
    
    // Battery Type ID (0xFAF1 Ternary Li-Ion, 0xFAF2 LiFePO4, 0xFAF3 LTO)
    uint8_t btype_lo = (active_chem == 1) ? 0xF2 : (active_chem == 2) ? 0xF3 : 0xF1;
    buf[offset++] = btype_lo; buf[offset++] = 0xFA;
    
    // Capacity accumulations
    uint32_t zeros = 0;
    memcpy(&buf[offset], &zeros, 4); offset += 4;
    memcpy(&buf[offset], &zeros, 4); offset += 4;
    memcpy(&buf[offset], &uptime_s, 4); offset += 4;
    memcpy(&buf[offset], &uptime_s, 4); offset += 4;

    uint8_t L = offset - 6;
    buf[5] = L;
    
    uint16_t crc = calculateCRC16(&buf[1], offset - 1);
    buf[offset++] = crc & 0xFF;
    buf[offset++] = (crc >> 8) & 0xFF;
    buf[offset++] = 0xAA;
    buf[offset++] = 0x55;
    
    telemetry_len = offset;
}

size_t AntBMSSimulator::processBleRequest(const uint8_t* req_buf, size_t req_len, uint8_t* resp_buf, size_t max_resp_len) {
    if (req_len < 10) return 0;
    if (req_buf[0] != 0x7E || req_buf[1] != 0xA1) return 0;
    
    uint8_t func = req_buf[2];
    uint16_t addr = req_buf[3] | (req_buf[4] << 8);
    uint8_t L = req_buf[5];
    
    if (func == 0x01) {
if (protocol_log_level == 2) {         Serial.printf("[ANT] BLE Read Request -> Reg: 0x%02X (Status)\n", func);
 }
    } else {
if (protocol_log_level == 2) {         Serial.printf("[ANT] BLE Write Request -> Reg: 0x%02X, Addr: 0x%04X, Len: %d\n", func, addr, L);
 }
    }
    
    // For Read requests (0x01, 0x02, 0x04, 0x05, 0x07), there is no payload. L is the requested length.
    // For Write/Auth requests (0x51, 0x23, 0x56, 0x22), L is the payload length.
    uint8_t payload_len = (func == 0x01 || func == 0x02 || func == 0x04 || func == 0x05 || func == 0x07) ? 0 : L;
    
    if (req_len < (size_t)(10 + payload_len)) return 0; // Incomplete packet
    
    // Verify CRC
    uint16_t req_crc = calculateCRC16(&req_buf[1], payload_len + 5);
    uint16_t pkt_crc = req_buf[6 + payload_len] | (req_buf[7 + payload_len] << 8);
    if (req_crc != pkt_crc) {
        Serial.printf("[ANT] CRC mismatch! Func: 0x%02X, Calc: 0x%04X, Pkt: 0x%04X\n", func, req_crc, pkt_crc);
        return 0;
    }
    
    statusLed.triggerActivity(0xFFFF00, 50); // Yellow flash for BLE RX

    size_t resp_len = 0;
    
    if (func == 0x01) {
        // Status Request -> send telemetry_buf
        if (max_resp_len >= telemetry_len) {
            memcpy(resp_buf, telemetry_buf, telemetry_len);
            resp_len = telemetry_len;
        }
    } else if (func == 0x02) {
        if (addr == 0x026C || addr == 0x027C || addr == 0x028C || addr == 0x02E0) {
            resp_len = handleDeviceInfo(addr, L, resp_buf, max_resp_len);
        } else {
            resp_len = handleReadSettings(addr, L, resp_buf, max_resp_len);
        }
    } else if (func == 0x03) { // System Log
        if (max_resp_len >= 16) {
            resp_buf[0] = 0x7E; resp_buf[1] = 0xA1;
            resp_buf[2] = 0x13; // Response for 0x03
            resp_buf[3] = addr & 0xFF; resp_buf[4] = (addr >> 8) & 0xFF;
            resp_buf[5] = 0x00; // Empty payload (no logs)
            
            uint16_t crc = calculateCRC16(&resp_buf[1], 5);
            resp_buf[6] = crc & 0xFF; resp_buf[7] = (crc >> 8) & 0xFF;
            resp_buf[8] = 0xAA; resp_buf[9] = 0x55;
            resp_len = 10;
        }
    } else if (func == 0x04 || func == 0x05 || func == 0x07) { // V2 Read Requests (e.g. 0x04, 0x05, 0x07)
        if (max_resp_len >= (size_t)(10 + L)) {
            resp_buf[0] = 0x7E; resp_buf[1] = 0xA1;
            resp_buf[2] = func + 0x10; // 0x14, 0x15, or 0x17
            resp_buf[3] = addr & 0xFF; resp_buf[4] = (addr >> 8) & 0xFF;
            resp_buf[5] = L;
            memset(&resp_buf[6], 0, L); // Return zeros
            if (func == 0x04 && L > 0) {
                resp_buf[6] = 0x05; // Level 5 for auth level requests
            } else if (func == 0x05 && L >= 30) {
                for (int i = 0; i < 15 && (i * 2 + 1) < L; i++) {
                    resp_buf[6 + i * 2]     = history_counts[i] & 0xFF;
                    resp_buf[6 + i * 2 + 1] = (history_counts[i] >> 8) & 0xFF;
                }
            }
            
            uint16_t crc = calculateCRC16(&resp_buf[1], 5 + L);
            resp_buf[6 + L] = crc & 0xFF; resp_buf[7 + L] = (crc >> 8) & 0xFF;
            resp_buf[8 + L] = 0xAA; resp_buf[9 + L] = 0x55;
            resp_len = 10 + L;
        }
    } else if (func == 0x56) { // V2 Write Settings
        if (max_resp_len >= 10) {
            resp_buf[0] = 0x7E; resp_buf[1] = 0xA1;
            resp_buf[2] = 0x66; // ACK for 0x56
            resp_buf[3] = addr & 0xFF; resp_buf[4] = (addr >> 8) & 0xFF;
            resp_buf[5] = 0; // Empty payload for ACK
            
            uint16_t crc = calculateCRC16(&resp_buf[1], 5);
            resp_buf[6] = crc & 0xFF; resp_buf[7] = (crc >> 8) & 0xFF;
            resp_buf[8] = 0xAA; resp_buf[9] = 0x55;
            resp_len = 10;
        }
    } else if (func == 0x22) {
        if (authenticated && addr < sizeof(settings_map) - payload_len) {
            memcpy(&settings_map[addr], &req_buf[6], payload_len);
            
            uint32_t val32 = 0;
            if (payload_len == 1) val32 = req_buf[6];
            else if (payload_len == 2) val32 = req_buf[6] | (req_buf[7] << 8);
            else if (payload_len == 4) val32 = req_buf[6] | (req_buf[7] << 8) | (req_buf[8] << 16) | (req_buf[9] << 24);
            
            Serial.printf("[ANT] 0x22 wrote to 0x%04X, len %d, Val: %u (0x%X)\n", addr, payload_len, val32, val32);
            updateCalculatedFields();
            markSettingsDirty();
        }
        // Send ACK for 0x22? Let's send 0x32 (Response for 0x22)
        if (max_resp_len >= 10) {
            resp_buf[0] = 0x7E; resp_buf[1] = 0xA1;
            resp_buf[2] = 0x32; 
            resp_buf[3] = addr & 0xFF; resp_buf[4] = (addr >> 8) & 0xFF;
            resp_buf[5] = 0; // Empty payload
            uint16_t crc = calculateCRC16(&resp_buf[1], 5);
            resp_buf[6] = crc & 0xFF; resp_buf[7] = (crc >> 8) & 0xFF;
            resp_buf[8] = 0xAA; resp_buf[9] = 0x55;
            resp_len = 10;
        }

    } else if (func == 0x51) {
        resp_len = handleWriteSetting(addr, &req_buf[6], L, resp_buf, max_resp_len);
    } else if (func == 0x23) {
        resp_len = handlePasswordAuth(&req_buf[6], L, resp_buf, max_resp_len);
    }
    
    if (resp_len > 0) {
if (protocol_log_level == 2) {         Serial.printf("[ANT] BLE Response -> Status: 0x00, Payload Len: %d\n", resp_len);
 }
    } else {
if (protocol_log_level == 2) {         Serial.printf("[ANT] BLE Response -> Status: 0x80, Payload Len: 0\n");
 }
    }

    return resp_len;
}

size_t AntBMSSimulator::handleDeviceInfo(uint16_t addr, uint8_t req_L, uint8_t* resp_buf, size_t max_resp_len) {
    // Determine how many bytes we need to respond with.
    // 0x026C usually responds with 32 bytes (0x20).
    // 0x027C usually responds with 16 bytes (0x10).
    // 0x028C usually responds with 16 bytes (0x10).
    // 0x02E0 usually responds with 32 bytes (0x20).
    uint8_t resp_payload_len = req_L;
    if (addr == 0x026C) resp_payload_len = 32;
    if (addr == 0x027C) resp_payload_len = 16;
    if (addr == 0x028C) resp_payload_len = 16;
    if (addr == 0x02E0) resp_payload_len = 32;

    if (max_resp_len < (size_t)(10 + resp_payload_len)) return 0; 
    
    resp_buf[0] = 0x7E;
    resp_buf[1] = 0xA1;
    resp_buf[2] = 0x12; // Response for 0x02
    resp_buf[3] = addr & 0xFF;
    resp_buf[4] = (addr >> 8) & 0xFF;
    resp_buf[5] = resp_payload_len; 
    
    memset(&resp_buf[6], 0, resp_payload_len);
    
    if (addr == 0x026C) {
        strcpy((char*)&resp_buf[6], "ANT-SIM16ZMUB"); 
        strcpy((char*)&resp_buf[22], "ANT-SIM16-211026"); 
    } else if (addr == 0x027C) {
        strcpy((char*)&resp_buf[6], "16ZxUB00-xxxxxxA"); 
    } else if (addr == 0x028C) {
        memset(&resp_buf[6], 0x78, 16); // 'x'
    } else if (addr == 0x02E0) {
        // Return 32 bytes of zeros
    }
    
    uint16_t crc = calculateCRC16(&resp_buf[1], 5 + resp_payload_len);
    resp_buf[6 + resp_payload_len] = crc & 0xFF;
    resp_buf[7 + resp_payload_len] = (crc >> 8) & 0xFF;
    resp_buf[8 + resp_payload_len] = 0xAA;
    resp_buf[9 + resp_payload_len] = 0x55;
    
    return 10 + resp_payload_len;
}

size_t AntBMSSimulator::handleReadSettings(uint16_t addr, uint8_t req_L, uint8_t* resp_buf, size_t max_resp_len) {
    if (max_resp_len < (size_t)(10 + req_L)) return 0;
    
    resp_buf[0] = 0x7E; resp_buf[1] = 0xA1;
    resp_buf[2] = 0x12; // Response for 0x02
    resp_buf[3] = addr & 0xFF; resp_buf[4] = (addr >> 8) & 0xFF;
    resp_buf[5] = req_L; 
    
    if (addr + req_L <= sizeof(settings_map)) {
        memcpy(&resp_buf[6], &settings_map[addr], req_L);
    } else {
        memset(&resp_buf[6], 0, req_L);
    }
    
    uint16_t crc = calculateCRC16(&resp_buf[1], 5 + req_L);
    resp_buf[6 + req_L] = crc & 0xFF; resp_buf[7 + req_L] = (crc >> 8) & 0xFF;
    resp_buf[8 + req_L] = 0xAA; resp_buf[9 + req_L] = 0x55;
    return 10 + req_L;
}

size_t AntBMSSimulator::handleWriteSetting(uint16_t addr, const uint8_t* payload, uint8_t payload_len, uint8_t* resp_buf, size_t max_resp_len) {
    if (!authenticated) {
        Serial.println("[ANT] Write denied. Not authenticated.");
        return 0; 
    }
    
    uint16_t target_addr = addr;
    if (addr == 0x0007) {
        Serial.printf("[ANT] Received 0x51 Commit/Trigger for setting ID 0x0007\n");
    }
    
    if (target_addr < sizeof(settings_map) - payload_len) {
        memcpy(&settings_map[target_addr], payload, payload_len);
        
        // Print the written value in clear text
        uint32_t val32 = 0;
        if (payload_len == 1) val32 = payload[0];
        else if (payload_len == 2) val32 = payload[0] | (payload[1] << 8); // Little Endian? Actually, might be Big Endian, just print hex
        else if (payload_len == 4) val32 = payload[0] | (payload[1] << 8) | (payload[2] << 16) | (payload[3] << 24);
        
        Serial.printf("[ANT] Setting updated at addr 0x%04X, Len: %d, Val: %u (0x%X)\n", target_addr, payload_len, val32, val32);
        
        if (payload_len == 0) {
            uint8_t action = target_addr & 0xFF;
            switch(action) {
                case 0x06: // Charge On
                    chg_mos_manual_on = true;
                    Serial.println("[ANT] Remote Command: Charge MOS ON");
                    break;
                case 0x04: // Charge Off
                    chg_mos_manual_on = false;
                    Serial.println("[ANT] Remote Command: Charge MOS OFF");
                    break;
                case 0x03: // Discharge On
                    dsg_mos_manual_on = true;
                    Serial.println("[ANT] Remote Command: Discharge MOS ON");
                    break;
                case 0x01: // Discharge Off
                    dsg_mos_manual_on = false;
                    Serial.println("[ANT] Remote Command: Discharge MOS OFF");
                    break;
                case 0x08: current_a = 0.0f; Serial.println("[ANT] Remote Command: Clear Current"); break;
                case 0x09: Serial.println("[ANT] Remote Command: Reset BMS"); break;
                case 0x0B: Serial.println("[ANT] Remote Command: Shutdown BMS"); break;
                case 0x0C:
                    Serial.println("[ANT] Remote Command: Reset Factory Settings");
                    applyPreset("default");
                    clearSettingsFromNVS();
                    break;
                case 0x0F: Serial.println("[ANT] Remote Command: Clear System Log"); break;
                case 0x10: Serial.println("[ANT] Remote Command: Bluetooth Init"); break;
                case 0x13: Serial.println("[ANT] Remote Command: Turn Off DTU 10s"); break;
                case 0x1C: Serial.println("[ANT] Remote Command: Bluetooth Power Off"); break;
                case 0x1D: Serial.println("[ANT] Remote Command: Bluetooth Power On"); break;
                case 0x1E: Serial.println("[ANT] Remote Command: Force On Buzzer"); break;
                case 0x1F: Serial.println("[ANT] Remote Command: Force Off Buzzer"); break;
                case 0x20: Serial.println("[ANT] Remote Command: Clear Discharge AH"); break;
                case 0x21: Serial.println("[ANT] Remote Command: Clear Charge AH"); break;
                case 0x22: Serial.println("[ANT] Remote Command: Clear Discharge Time"); break;
                case 0x23: Serial.println("[ANT] Remote Command: Clear Charge Time"); break;
                case 0x24: uptime_s = 0; Serial.println("[ANT] Remote Command: Clear Running Time"); break;
                case 0x25:
                    memset(history_counts, 0, 13 * sizeof(uint16_t));
                    Serial.println("[ANT] Remote Command: Clear Protection Time (Fault counters zeroed)");
                    break;
                case 0x26: 
                    applyPreset("lto");
                    Serial.println("[ANT] Remote Command: TILion (LTO)"); break;
                case 0x27: 
                    applyPreset("lion");
                    Serial.println("[ANT] Remote Command: Li-Ion"); break;
                case 0x28: 
                    applyPreset("lfp");
                    Serial.println("[ANT] Remote Command: LiFePO4"); break;
                case 0x2A: Serial.println("[ANT] Remote Command: Reset Hardware Settings"); break;
                case 0x2C:
                    saveSettingsToNVS();
                    Serial.println("[ANT] Remote Command: Save To User Params (Saved to NVS)"); break;
                case 0x34: Serial.println("[ANT] Remote Command: Force Enable Charging"); break;
                case 0x35: 
                    Serial.println("[ANT] Remote Command: Set Typ Sodium-Ion"); break;
                case 0x0D: // Start Auto Balance
                    startBalancing(true);
                    Serial.println("[ANT] Remote Command: Start Auto Balance");
                    break;
                case 0x0E: // Stop Auto Balance
                    stopBalancing();
                    Serial.println("[ANT] Remote Command: Stop Auto Balance (Cells restored)");
                    break;
            }
        }
        
        updateCalculatedFields();
        bool skip_dirty = (payload_len == 0 && ((target_addr & 0xFF) == 0x0C || (target_addr & 0xFF) == 0x2C));
        if (target_addr == 0x0007) {
            saveSettingsToNVS();
        } else if (!skip_dirty) {
            markSettingsDirty();
        }
    }
    
    // Ack format
    if (max_resp_len < 16) return 0;
    resp_buf[0] = 0x7E; resp_buf[1] = 0xA1;
    resp_buf[2] = 0x61; // Response for 0x51
    resp_buf[3] = addr & 0xFF; resp_buf[4] = (addr >> 8) & 0xFF;
    resp_buf[5] = 0; // Empty payload for ACK
    
    uint16_t crc = calculateCRC16(&resp_buf[1], 5);
    resp_buf[6] = crc & 0xFF; resp_buf[7] = (crc >> 8) & 0xFF;
    resp_buf[8] = 0xAA; resp_buf[9] = 0x55;
    return 10;
}

size_t AntBMSSimulator::handlePasswordAuth(const uint8_t* payload, uint8_t payload_len, uint8_t* resp_buf, size_t max_resp_len) {
    bool valid = false;
    if (payload_len == 12 && (memcmp(payload, "123456789abc", 12) == 0 || memcmp(payload, "000000000000", 12) == 0)) {
        valid = true;
        Serial.println("[ANT] BLE Client Authenticated (Lv5).");
    } else if (payload_len == 8 && (memcmp(payload, "12345678", 8) == 0 || memcmp(payload, "00000000", 8) == 0)) {
        valid = true;
        Serial.println("[ANT] BLE Client Authenticated (Lv1-4).");
    }

    if (valid) {
        authenticated = true;
    } else {
        // authenticated = false; // Don't block access even if wrong password, per user request
        Serial.println("[ANT] Auth Failed (Wrong Password). Ignoring and staying authenticated.");
    }
    
    // Ack Response for Auth (Function 0x43)
    // 0x7E 0xA1 0x43 0x6A 0x01 0x02 0x05 0x00 [CRC] 0xAA 0x55
    if (max_resp_len < 16) return 0;
    resp_buf[0] = 0x7E; resp_buf[1] = 0xA1;
    resp_buf[2] = 0x43;
    resp_buf[3] = 0x6A; resp_buf[4] = 0x01; // Example addr from wiki
    resp_buf[5] = 0x02; // length 2
    resp_buf[6] = authenticated ? 0x05 : 0x00; // Value
    resp_buf[7] = 0x00; 
    
    uint16_t crc = calculateCRC16(&resp_buf[1], 7);
    resp_buf[8] = crc & 0xFF; resp_buf[9] = (crc >> 8) & 0xFF;
    resp_buf[10] = 0xAA; resp_buf[11] = 0x55;
    return 12;
}

void AntBMSSimulator::loadSettingsFromNVS() {
    Preferences prefs;
    if (!prefs.begin(ANT_NVS_NAMESPACE, true)) {
        Serial.println("[ANT SIM] No NVS namespace yet. Using factory defaults.");
        return;
    }
    size_t storedLen = prefs.getBytesLength(ANT_NVS_KEY);
    if (storedLen != sizeof(AntNvsState)) {
        prefs.end();
        Serial.println("[ANT SIM] No saved NVS state found. Using factory defaults.");
        return;
    }
    std::unique_ptr<AntNvsState> st(new (std::nothrow) AntNvsState());
    if (!st) {
        prefs.end();
        Serial.println("[ANT SIM] Out of memory loading NVS state.");
        return;
    }
    size_t readLen = prefs.getBytes(ANT_NVS_KEY, st.get(), sizeof(AntNvsState));
    prefs.end();

    if (readLen != sizeof(AntNvsState) || st->magic != ANT_NVS_MAGIC || st->version != ANT_NVS_VERSION) {
        Serial.println("[ANT SIM] NVS state version mismatch. Using factory defaults.");
        return;
    }

    active_chem = (st->active_chem <= 2) ? st->active_chem : 0;
    cell_count = (st->cell_count >= 1 && st->cell_count <= ANT_MAX_CELLS) ? st->cell_count : 16;
    ntc_count = (st->ntc_count <= ANT_MAX_NTC) ? st->ntc_count : 2;
    soc_override_active = (st->soc_override_active != 0);
    chg_mos_manual_on = (st->chg_mos_status != 0x0F);
    dsg_mos_manual_on = (st->dsg_mos_status != 0x0F);
    chg_mos_status = chg_mos_manual_on ? 0x01 : 0x0F;
    dsg_mos_status = dsg_mos_manual_on ? 0x01 : 0x0F;
    bal_force_on = ((st->bal_force_on & 0x01) != 0);
    auto_protect_enabled = ((st->bal_force_on & 0x80) == 0);
    battery_status_override = st->battery_status_override;
    bal_duration_s = (st->bal_duration_s >= 5 && st->bal_duration_s <= 3600) ? st->bal_duration_s : 45;
    memcpy(cell_voltages, st->cell_voltages, sizeof(cell_voltages));
    memcpy(ntc_temps, st->ntc_temps, sizeof(ntc_temps));
    mos_temp = st->mos_temp;
    bal_temp = st->bal_temp;
    current_a = st->current_a;
    soc = (st->soc >= 0.0f && st->soc <= 100.0f) ? st->soc : 85.0f;
    memcpy(history_counts, st->history_counts, sizeof(history_counts));
    memcpy(settings_map, st->settings_map, sizeof(settings_map));

    balsim_active = false;
    balsim_has_backup = false;
    balsim_remaining_s = 0.0f;
    protection_mask = 0;
    warning_mask = 0;
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    manual_warning_mask = 0;
    auto_warning_mask = 0;
    suppress_counter_inc = true;
    setPackCurrent(current_a);
    setBalancerEnabled(bal_force_on);
    updateCalculatedFields();
    suppress_counter_inc = false;
    nvs_dirty = false;

    Serial.printf("[ANT SIM] Loaded settings from NVS (%uS, %.1f Ah)\n", (unsigned)cell_count, getCapacityAh());
}

void AntBMSSimulator::markSettingsDirty() {
    nvs_dirty = true;
    nvs_dirty_ms = millis();
}

void AntBMSSimulator::saveSettingsToNVS() {
    std::unique_ptr<AntNvsState> st(new (std::nothrow) AntNvsState());
    if (!st) {
        Serial.println("[ANT SIM] Out of memory saving NVS state.");
        return;
    }
    memset(st.get(), 0, sizeof(AntNvsState));
    st->magic = ANT_NVS_MAGIC;
    st->version = ANT_NVS_VERSION;
    st->active_chem = active_chem;
    st->cell_count = cell_count;
    st->ntc_count = ntc_count;
    st->soc_override_active = soc_override_active ? 1 : 0;
    st->chg_mos_status = chg_mos_manual_on ? 0x01 : 0x0F;
    st->dsg_mos_status = dsg_mos_manual_on ? 0x01 : 0x0F;
    st->bal_force_on = (uint8_t)((bal_force_on ? 1 : 0) | (auto_protect_enabled ? 0 : 0x80));
    st->battery_status_override = battery_status_override;
    st->bal_duration_s = bal_duration_s;

    const float* cells_src = balsim_has_backup ? cell_voltages_backup : cell_voltages;
    memcpy(st->cell_voltages, cells_src, sizeof(st->cell_voltages));
    memcpy(st->ntc_temps, ntc_temps, sizeof(st->ntc_temps));
    st->mos_temp = mos_temp;
    st->bal_temp = bal_temp;
    st->current_a = current_a;
    st->soc = soc;
    memcpy(st->history_counts, history_counts, sizeof(st->history_counts));
    memcpy(st->settings_map, settings_map, sizeof(st->settings_map));

    Preferences prefs;
    if (prefs.begin(ANT_NVS_NAMESPACE, false)) {
        prefs.putBytes(ANT_NVS_KEY, st.get(), sizeof(AntNvsState));
        prefs.end();
        nvs_dirty = false;
    }
}

void AntBMSSimulator::clearSettingsFromNVS() {
    Preferences prefs;
    if (prefs.begin(ANT_NVS_NAMESPACE, false)) {
        prefs.clear();
        prefs.end();
    }
    nvs_dirty = false;
    Serial.println("[ANT SIM] NVS cleared (Factory Defaults active).");
}

void AntBMSSimulator::applyPreset(const char* preset_name) {
    bool isFactoryReset = (!preset_name || strcasecmp(preset_name, "default") == 0);
    auto setU16 = [&](uint16_t addr, uint16_t val) {
        settings_map[addr] = val & 0xFF;
        settings_map[addr + 1] = (val >> 8) & 0xFF;
    };

    if (isFactoryReset) {
        cell_count = 16;
        ntc_count = 2;
        mos_temp = 20.0f;
        bal_temp = 22.0f;
        current_a = 0.0f;
        soc = 85.0f;
        soc_override_active = true;
        uptime_s = 0;
        protection_mask = 0;
        warning_mask = (1ULL << 23) | (1ULL << 24);
        manual_protection_mask = 0;
        auto_protection_mask = 0;
        manual_warning_mask = 0;
        auto_warning_mask = 0;
        chg_mos_manual_on = true;
        dsg_mos_manual_on = true;
        auto_protect_enabled = true;
        
        battery_status_override = 0xFF;
        chg_mos_status = 1;
        dsg_mos_status = 1;
        bal_status = 0;
        bal_force_on = false;
        balsim_active = false;
        balsim_has_backup = false;
        bal_duration_s = 45;
        balsim_remaining_s = 0.0f;
        bal_status_mask = 0;
        
        authenticated = true;
        
        for (int i = 0; i < ANT_MAX_CELLS; i++) cell_voltages[i] = 3.950f;
        for (int i = 0; i < ANT_MAX_NTC; i++) ntc_temps[i] = 24.0f + (i % 5);
        ntc_temps[0] = 25.0f;
        ntc_temps[1] = 30.0f;
        memset(history_counts, 0, sizeof(history_counts));
        history_counts[13] = 42; // Battery Charge Count
        history_counts[14] = 42; // Cycle Count
        memset(settings_map, 0, sizeof(settings_map));
        memset(telemetry_buf, 0, sizeof(telemetry_buf));
    
    setU16(0x0000, 4250); // CellOvervoltageProtection
    setU16(0x0002, 4150); // CellOvervoltageRecovery
    setU16(0x0004, 4300); // CellOvervoltageProtectionL2
    setU16(0x0006, 4200); // CellOvervoltageRecoveryL2
    setU16(0x0008, 680);  // PackOvervoltageProtection (Scale: 0.1V)
    setU16(0x000A, 660);  // PackOvervoltageRecovery (Scale: 0.1V)
    
    setU16(0x000C, 2700); // CellUndervoltageProtection
    setU16(0x000E, 2900); // CellUndervoltageRecovery
    setU16(0x0010, 2600); // CellUndervoltageProtectionL2
    setU16(0x0012, 2800); // CellUndervoltageRecoveryL2
    setU16(0x0014, 420);  // PackUndervoltageProtection (Scale: 0.1V)
    setU16(0x0016, 460);  // PackUndervoltageRecovery (Scale: 0.1V)
    
    setU16(0x0018, 500);  // CellVoltageDifferenceProtection
    setU16(0x001A, 300);  // CellVoltageDifferenceRecovery
    
    // Warnings
    setU16(0x0020, 4200); // CellOvervoltageWarning
    setU16(0x0022, 4100); // CellOvervoltageWarningRecovery
    setU16(0x0024, 670);  // PackOvervoltageWarning
    setU16(0x0026, 650);  // PackOvervoltageWarningRecovery
    setU16(0x0028, 2800); // CellUndervoltageWarning
    setU16(0x002A, 3000); // CellUndervoltageWarningRecovery
    setU16(0x002C, 440);  // PackUndervoltageWarning
    setU16(0x002E, 480);  // PackUndervoltageWarningRecovery
    setU16(0x0030, 400);  // CellVoltageDifferenceWarning
    setU16(0x0032, 250);  // CellVoltageDifferenceWarningRecovery
    
    // Temperatures (Unified: Chg OTP 55/50C, Dsg OTP 65/55C, MOS OTP 85/75C, Chg UTP -5/0C, Dsg UTP -15/-10C)
    setU16(0x0038, 55);           // ChargeOverTempProtection
    setU16(0x003A, 50);           // ChargeOverTempRecovery
    setU16(0x003C, 65);           // DischargeOverTempProtection
    setU16(0x003E, 55);           // DischargeOverTempRecovery
    setU16(0x0040, 85);           // MOSOverTempProtection
    setU16(0x0042, 75);           // MOSOverTempRecovery
    setU16(0x0044, 75);           // BalancerOverTempProtection
    setU16(0x0046, 65);           // BalancerOverTempRecovery
    setU16(0x0048, (uint16_t)-5); // ChargeUnderTempProtection
    setU16(0x004A, 0);            // ChargeUnderTempRecovery
    setU16(0x004C, (uint16_t)-15);// DischargeUnderTempProtection
    setU16(0x004E, (uint16_t)-10);// DischargeUnderTempRecovery
    
    // Warning Block
    setU16(0x0050, 50);           // ChargeOverTempWarning
    setU16(0x0052, 45);           // ChargeOverTempWarningRecovery
    setU16(0x0054, 60);           // DischargeOverTempWarning
    setU16(0x0056, 50);           // DischargeOverTempWarningRecovery
    setU16(0x0058, 80);           // MOSOverTempWarning
    setU16(0x005A, 70);           // MOSOverTempWarningRecovery
    setU16(0x005C, 70);           // BalancerOverTempWarning
    setU16(0x005E, 60);           // BalancerOverTempWarningRecovery
    setU16(0x0060, 0);            // ChargeUnderTempWarning
    setU16(0x0062, 5);            // ChargeUnderTempWarningRecovery
    setU16(0x0064, (uint16_t)-10);// DischargeUnderTempWarning
    setU16(0x0066, (uint16_t)-5); // DischargeUnderTempWarningRecovery
    
    // Currents (Unified: 50A Charge OCP / 100A Discharge OCP)
    setU16(0x0068, 500);  // ChargeOvercurrentProtection (Scale 0.1A -> 50.0A)
    setU16(0x006A, 10);   // ChargeOvercurrentDelay (s)
    setU16(0x006C, 1000); // DischargeOvercurrentProtection (Scale 0.1A -> 100.0A)
    setU16(0x006E, 10);   // DischargeOvercurrentDelay (s)
    setU16(0x0070, 1500); // DischargeOvercurrentProtectionL2 (150.0A)
    setU16(0x0072, 500);  // DischargeOvercurrentDelayL2 (ms)
    setU16(0x0074, 400);  // ShortCircuitProtection (Scale 1A -> 400A)
    setU16(0x0076, 100);  // ShortCircuitDelay (us)
    setU16(0x007C, 450);  // ChargeOvercurrentWarning (45.0A)
    setU16(0x007E, 400);  // ChargeOvercurrentWarningRecovery
    setU16(0x0080, 900);  // DischargeOvercurrentWarning (90.0A)
    setU16(0x0082, 800);  // DischargeOvercurrentWarningRecovery
    setU16(0x0084, 20);   // SOCLowLevel1Warning (%)
    setU16(0x0086, 10);   // SOCLowLevel2Warning (%)
    
    // Balancer
    setU16(0x008C, 4000); // CellBalancingVoltage
    setU16(0x008E, 3800); // CellBalancingStartVoltage
    setU16(0x0090, 30);   // CellVoltageDifferenceBalancingOn
    setU16(0x0092, 10);   // CellVoltageDifferenceBalancingOff
    setU16(0x0094, 200);  // BalancingCurrent (200 mA)
    setU16(0x0096, 100);  // BalancingChargingCurrent (Scale 0.1A -> 10.0A)

    // Populate some default settings
    setU16(0x0098, 0);    // CellType (0 = Li-Ion, 1 = LiFePO4, 2 = LTO)
    // 0x009A CellNumber (uint16_t)
    setU16(0x009A, cell_count);
    
    setU16(0x009C, 5);    // CellInternalResistanceCalibration (5 mOhm)
    setU16(0x009E, 2600); // ShutdownVoltage (2.6V)
    setU16(0x00A0, 500);  // RequestChargeCurrent (50.0A)
    
    // 0x00A2 NominalCapacity (uint32_t, uAh)
    uint32_t nom_cap = 25000000; // 25.0 Ah
    memcpy(&settings_map[0x00A2], &nom_cap, 4);
    
    // 0x00A6 RemainingCapacity (uint32_t, uAh)
    uint32_t rem_cap = 21250000; // 21.25 Ah (85%)
    memcpy(&settings_map[0x00A6], &rem_cap, 4); 
    
    // 0x00AA TotalCycleCapacity (uint32_t, uAh) -> 42 cycles * 25 Ah = 1050 Ah
    uint32_t tot_cyc = 1050000000; // 1050.0 Ah
    memcpy(&settings_map[0x00AA], &tot_cyc, 4);
    
    // OCV Curve (11 points, 100% down to 0%, at 0x00AE)
    setU16(0x00AE, 4175); // 100%
    setU16(0x00B0, 4000); // 90%
    setU16(0x00B2, 3900); // 80%
    setU16(0x00B4, 3800); // 70%
    setU16(0x00B6, 3700); // 60%
    setU16(0x00B8, 3600); // 50%
    setU16(0x00BA, 3500); // 40%
    setU16(0x00BC, 3400); // 30%
    setU16(0x00BE, 3300); // 20%
    setU16(0x00C0, 3200); // 10%
    setU16(0x00C2, 3000); // 0%
    
    setU16(0x00C4, 1);    // StateOfChargeMethod (e.g. OCV = 1)
    
    // 0x00C6 to 0x0105 is Cell Internal Resistances (32 cells, uint16_t, 0.1 mOhm)
    // We leave them at 0 so the app shows 0.0 mOhm.
    
    // Pack ID string (e.g. at 0x0106, 32 bytes)
    memcpy(&settings_map[0x0106], "SIM-PACK-123\0\0\0\0", 16);
    
    // SystemParams & Passwords
    setU16(0x012A, 440);  // CurrentSensorRange (440A)
    setU16(0x012C, 3600); // NoCurrentSleepTime (1 hour)
    setU16(0x0130, 15);   // SilentCurrent (1.5 mA = 15 x 0.1mA)
    setU16(0x0134, 20);   // PrechargeCurrent (20A, scale 1A)
    setU16(0x0136, 2998); // CellVoltRef (2.998V -> 2998 mV)
    setU16(0x0138, 3500); // TotalvoltRef (3500N)
    setU16(0x013A, 0);    // SystemRunningTime (0 Days)
    
    // Prohibited/Allowed (Dis)Charge Times (43200 min)
    setU16(0x013C, 43200); // ProhibitedDischargeTime
    setU16(0x013E, 43200); // ProhibitedChargeTime
    setU16(0x0140, 43200); // AllowedDischargeTime
    setU16(0x0142, 43200); // AllowedChargeTime
    
    // Passwords for Authority Levels 1-5
    memcpy(&settings_map[0x014A], "12345678", 8); // Lv1
    memcpy(&settings_map[0x0152], "12345678", 8); // Lv2
    memcpy(&settings_map[0x015A], "12345678", 8); // Lv3
    memcpy(&settings_map[0x0162], "12345678", 8); // Lv4
    memcpy(&settings_map[0x016A], "123456789abc", 12); // Lv5
    
    // OtherParams
    setU16(0x017A, 254); // TireLength (10")
    setU16(0x017C, 0);   // PulseValue
    setU16(0x017E, 0);   // SlaveModuleNumber
    setU16(0x0180, 1000);// AdressHigh / Reverse Parameter 1
    setU16(0x0182, 3000);// Reverse Parameter 2
    setU16(0x0184, 15);  // Reverse Parameter 3
    setU16(0x0186, 80);  // Reverse Parameter 4
    setU16(0x0188, 123); // Reverse Parameter 5
    setU16(0x018A, 123); // Reverse Parameter 6
    
    // Factory Params (Calibration, etc.)
    // 0x0200 Block: Strings and Identifiers
    memcpy(&settings_map[0x0210], "BT16ZxNUB-xxxxxxA\0", 17); // BootVersion
    memcpy(&settings_map[0x0220], "AUTHOR-123\0\0\0\0\0\0", 16); // SystemAuthorCode
    memcpy(&settings_map[0x0230], "MYXN\0\0\0\0\0\0\0\0\0\0\0\0", 16); // Customer_ID
    
    // 0x0250 Block: Hardware & Config
    setU16(0x0250, 19200); // UART0Baudrate
    setU16(0x0252, 19200); // UART1Baudrate
    setU16(0x0254, 0);     // UART2Baudrate
    setU16(0x0256, 19200); // UART3Baudrate
    setU16(0x0258, 250);   // CAN Baud_Rate
    setU16(0x025A, 32768); // Function0
    setU16(0x025C, 0);     // Function1
    setU16(0x025E, 80);    // BMSHardwareCurrent (8.0A -> 80)
    setU16(0x0260, cell_count); // SystemCellNumber
    setU16(0x0262, 2);     // SystemTempNumber
    setU16(0x0264, 2998);  // CellVoltReference
    setU16(0x0266, 3500);  // CurrentSensorCalibration
    setU16(0x0268, 440);   // DTU_Port_Number
    
    // 0x026C Block: More Strings
    memcpy(&settings_map[0x026C], "16ZxxxxxxxxA\0\0\0\0", 16); // HardwareVersion
    memcpy(&settings_map[0x027C], "16ZxUB00-xxxxxxA", 16);     // SoftwareVersion
    memcpy(&settings_map[0x028C], "xxxxxxxxxxxxxxxx", 16);     // UniqueID
    
    // 0x029C Block: Dates (8 bytes each, likely strings)
    memcpy(&settings_map[0x029C], "2026x0x1", 8); // ProductionDate
    memcpy(&settings_map[0x02A4], "2026x1x0", 8); // SellTime
    
    // 0x02AC Block: Bluetooth Name
    memcpy(&settings_map[0x02AC], "16ZxUB\0\0\0\0\0\0\0\0\0\0", 16); // BluetoothName
    
    // Set V2 specific factory defaults
    setU16(0x025A, 0x8008); // Function Config 1 Menu (32776)
    setU16(0x025C, 2);      // Function Configuration 2 Menu (Dec 2 = Bluetooth On)
    setU16(0x0260, 2);      // DTU USART Port (Dec 2)
    setU16(0x0256, 65407);  // System Reference Voltage Offset (65407 = 0xFF7F)
    setU16(0x0264, 3500);   // Factory Short-Circuit Current (350.0 A = 3500)
    setU16(0x0266, 1500);   // Factory Short-Circuit Delay (1500 us)
    setU16(0x02C0, 1);      // ModBus Adresse (Dec 1)
    setU16(0x02C2, 161);    // ANT Adresse (Dec 161)
    setU16(0x0310, 65535);  // Vehicle Protocol Configuration Menu (Dec 65535)
    setU16(0x0312, 65535);  // Inverter Protocol Configuration Menu (Dec 65535)
    }

    // Apply chemistry-specific voltages, L1/L2 (HW) OVP/UVP, and 11-point OCV curve (preserving cell_count, capacity & NTCs)
    if (isFactoryReset || strcasecmp(preset_name, "lion") == 0 || strcasecmp(preset_name, "nmc") == 0) {
        active_chem = 0;
        for (int i = 0; i < ANT_MAX_CELLS; i++) cell_voltages[i] = 3.950f;
        setU16(0x0098, 0); // Li-Ion / Ternary
        setU16(0x0000, 4200); setU16(0x0002, 4150);
        setU16(0x0004, 4300); setU16(0x0006, 4200); // L2 / Secondary OVP
        setU16(0x000C, 2900); setU16(0x000E, 3100);
        setU16(0x0010, 2800); setU16(0x0012, 2950); // L2 / Secondary UVP
        setU16(0x0020, 4180); setU16(0x0022, 4100);
        setU16(0x0028, 3000); setU16(0x002A, 3150);
        setU16(0x008C, 4000); setU16(0x008E, 3800);
        setU16(0x009E, 2600);
        const uint16_t ocv[11] = {4150, 4030, 3930, 3850, 3750, 3680, 3580, 3500, 3400, 3300, 3000};
        for (int i = 0; i < 11; i++) setU16(0x00AE + i * 2, ocv[i]);
        soc = 85.0f; soc_override_active = true;
    } else if (strcasecmp(preset_name, "lfp") == 0 || strcasecmp(preset_name, "lifepo4") == 0) {
        active_chem = 1;
        for (int i = 0; i < ANT_MAX_CELLS; i++) cell_voltages[i] = 3.330f;
        setU16(0x0098, 1); // LiFePO4
        setU16(0x0000, 3650); setU16(0x0002, 3550);
        setU16(0x0004, 3750); setU16(0x0006, 3600);
        setU16(0x000C, 2500); setU16(0x000E, 2700);
        setU16(0x0010, 2300); setU16(0x0012, 2550);
        setU16(0x0020, 3600); setU16(0x0022, 3500);
        setU16(0x0028, 2650); setU16(0x002A, 2800);
        setU16(0x008C, 3400); setU16(0x008E, 3350);
        setU16(0x009E, 2300);
        const uint16_t ocv[11] = {3500, 3360, 3330, 3310, 3290, 3260, 3220, 3180, 3100, 2950, 2600};
        for (int i = 0; i < 11; i++) setU16(0x00AE + i * 2, ocv[i]);
        soc = 85.0f; soc_override_active = true;
    } else if (strcasecmp(preset_name, "lto") == 0) {
        active_chem = 2;
        for (int i = 0; i < ANT_MAX_CELLS; i++) cell_voltages[i] = 2.480f;
        setU16(0x0098, 2); // LTO
        setU16(0x0000, 2800); setU16(0x0002, 2700);
        setU16(0x0004, 2900); setU16(0x0006, 2750);
        setU16(0x000C, 1800); setU16(0x000E, 1950);
        setU16(0x0010, 1700); setU16(0x0012, 1850);
        setU16(0x0020, 2750); setU16(0x0022, 2650);
        setU16(0x0028, 1900); setU16(0x002A, 2000);
        setU16(0x008C, 2550); setU16(0x008E, 2500);
        setU16(0x009E, 1650);
        const uint16_t ocv[11] = {2700, 2550, 2470, 2420, 2370, 2320, 2270, 2220, 2160, 2080, 1850};
        for (int i = 0; i < 11; i++) setU16(0x00AE + i * 2, ocv[i]);
        soc = 85.0f; soc_override_active = true;
    } else {
        Serial.printf("[ANT SIM] Preset '%s' not found.\n", preset_name);
        return;
    }

    syncPackVoltageLimits();

    stopBalancing();
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    manual_warning_mask = 0;
    auto_warning_mask = 0;
    suppress_counter_inc = true;
    setCellDiffMv(60);
    updateCalculatedFields();
    suppress_counter_inc = false;
}
