#include "jk_bms_simulator.h"
#include "bms_common.h"
#include "mode_manager.h"
#include "led_indicator.h"
#include <Preferences.h>
#include <memory>
#include <new>
#include <string.h>
#include <Arduino.h>

static constexpr uint32_t JK_NVS_MAGIC = 0x4A4B4232UL; // "JKB2"
static constexpr uint16_t JK_NVS_VERSION = 2;
static constexpr const char* JK_NVS_NAMESPACE = "jk_sim";
static constexpr const char* JK_NVS_KEY = "state";

JKBMSSimulator* g_bmsSim = nullptr;

JKBMSSimulator::JKBMSSimulator()
    : protocol_version(PROTOCOL_JK02_24S),
      streaming_active(false),
      frame_counter(0),
      boot_time_ms(0),
      cell_count(16),
      active_cells_mask(0x0000FFFF),
      current_ma(0),
      soc(85),
      soh(100),
      nominal_capacity_mah(25000), // 25 Ah
      remaining_capacity_mah(21250), // 21.25 Ah
      cycle_count(42),
      total_ah_output_mah(1050000), // 42 cycles * 25 Ah = 1050 Ah
      mos_temp_deci_c(200), // 20.0 °C
      balance_current_ma(0),
      balancer_status(0),
      protection_mask(0),
      charge_mos_enabled(true),
      discharge_mos_enabled(true),
      precharge_mos_enabled(false),
      heating_enabled(false),
      balancer_enabled(false)
{
    for (int i = 0; i < 32; i++) {
        cell_voltages_mv[i] = 4000; // 4.000 V
        cell_resistances_mohm[i] = 12; // 0.12 mOhm x 100 or 12 mOhm/1000
    }
    cell_voltages_mv[1] = 3940; // Cell 2 = 3.940 V
    for (int i = 0; i < 5; i++) {
        pack_temps_deci_c[i] = 230 + i * 10; // 23.0°C..27.0°C
    }

    // Default Configuration Registers
    reg_smart_sleep_v_mv = 3000;
    reg_cell_uvp_mv = 2800;
    reg_cell_uvpr_mv = 3000;
    reg_cell_ovp_mv = 4215;
    reg_cell_ovpr_mv = 4200;
    reg_balance_trigger_v_mv = 10; // 10 mV
    reg_soc_100_v_mv = 4170;
    reg_soc_0_v_mv = 2800;
    reg_rcv_v_mv = 4200;
    reg_rfv_v_mv = 2800;
    reg_power_off_v_mv = 2600;
    reg_max_chg_current_ma = 50000;  // 50A
    reg_max_dsg_current_ma = 100000; // 100A
    reg_max_balance_current_ma = 1000; // 1.0A
    reg_chg_otp_deci_c = 550; // 55°C
    reg_dsg_otp_deci_c = 650; // 65°C
    reg_chg_utp_deci_c = -50; // -5.0°C
    reg_mos_otp_deci_c = 850; // 85°C
    reg_start_balance_v_mv = 3200;

    strncpy(device_name, "JK-B2A24S20P", sizeof(device_name));
    strncpy(serial_number, "BT307202012000020052100", sizeof(serial_number));
    strncpy(hardware_ver, "V11.XW", sizeof(hardware_ver));
    strncpy(software_ver, "V11.26", sizeof(software_ver));
    strncpy(password, "123456", sizeof(password));

    for (int i = 0; i < 0x40; i++) {
        setting_modified[i] = false;
        setting_overrides[i] = 0;
    }
}

JKBMSSimulator::~JKBMSSimulator() {}

void JKBMSSimulator::init() {
    resetToDefaults(CHEMISTRY_NMC);
    loadSettingsFromNVS();
    boot_time_ms = millis();
    updateCalculatedFields();
}

uint8_t JKBMSSimulator::calculateCRC8(const uint8_t* data, size_t len) {
    uint32_t sum = 0;
    for (size_t i = 0; i < len; i++) {
        sum += data[i];
    }
    return (uint8_t)(sum & 0xFF);
}

bool JKBMSSimulator::isChgMosActive() const {
    static constexpr uint32_t CHG_FAULT_MASK =
        JK_PROT_MOS_OTP | JK_PROT_PACK_OVP | JK_PROT_CHG_OCP | JK_PROT_CHG_SHORT |
        JK_PROT_CHG_OTP | JK_PROT_CHG_UTP | JK_PROT_CHG_MOS_ERR | JK_PROT_BATT_OTP;
    return charge_mos_enabled && ((protection_mask & CHG_FAULT_MASK) == 0);
}

bool JKBMSSimulator::isDsgMosActive() const {
    static constexpr uint32_t DSG_FAULT_MASK =
        JK_PROT_MOS_OTP | JK_PROT_CELL_UVP | JK_PROT_PACK_UVP | JK_PROT_DSG_OCP |
        JK_PROT_DSG_SHORT | JK_PROT_DSG_OTP | JK_PROT_DSG_MOS_ERR | JK_PROT_BATT_OTP | JK_PROT_DSG_UTP;
    return discharge_mos_enabled && ((protection_mask & DSG_FAULT_MASK) == 0);
}

void JKBMSSimulator::updateCalculatedFields() {
    active_cells_mask = 0;
    float sum_v = 0;
    int32_t min_cell_mv = 99999, max_cell_mv = 0;
    for (uint8_t i = 0; i < cell_count && i < 32; i++) {
        active_cells_mask |= (1UL << i);
        sum_v += cell_voltages_mv[i];
        if (cell_voltages_mv[i] < min_cell_mv) min_cell_mv = cell_voltages_mv[i];
        if (cell_voltages_mv[i] > max_cell_mv) max_cell_mv = cell_voltages_mv[i];
    }
    if (cell_count == 0) { min_cell_mv = 0; max_cell_mv = 0; }
    
    float avg_cell_mv = (cell_count > 0) ? (sum_v / cell_count) : 0;
    
    // Dynamic SOC using linear interpolation when not locked by preset/slider
    if (!soc_override_active) {
        if (avg_cell_mv <= reg_soc_0_v_mv) {
            soc = 0;
        } else if (avg_cell_mv >= reg_soc_100_v_mv) {
            soc = 100;
        } else {
            float range = (float)(reg_soc_100_v_mv - reg_soc_0_v_mv);
            if (range > 0) {
                soc = (uint8_t)roundf(((avg_cell_mv - reg_soc_0_v_mv) / range) * 100.0f);
            }
        }
    }

    remaining_capacity_mah = (uint32_t)(((uint64_t)nominal_capacity_mah * soc) / 100);
    uint64_t tot_mah64 = (uint64_t)cycle_count * (uint64_t)nominal_capacity_mah;
    total_ah_output_mah = (tot_mah64 > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)tot_mah64;
    uptime_seconds = (millis() - boot_time_ms) / 1000;

    // Real-time threshold protection comparator against JK NVS / Setting registers
    uint32_t prev_p = auto_protection_mask;
    uint32_t next_p = 0;

    if (auto_protect_enabled) {
        if (bms_hyst_hi((prev_p & JK_PROT_PACK_OVP) != 0, max_cell_mv, reg_cell_ovp_mv, reg_cell_ovpr_mv)) {
            next_p |= JK_PROT_PACK_OVP;
        }
        if (bms_hyst_lo((prev_p & JK_PROT_CELL_UVP) != 0, min_cell_mv, reg_cell_uvp_mv, reg_cell_uvpr_mv)) {
            next_p |= JK_PROT_CELL_UVP;
        }
        int32_t pack_mv = (int32_t)sum_v;
        int32_t pack_uvp_mv = (int32_t)cell_count * (int32_t)reg_cell_uvp_mv;
        int32_t pack_uvpr_mv = (int32_t)cell_count * (int32_t)reg_cell_uvpr_mv;
        if (cell_count > 0 && bms_hyst_lo((prev_p & JK_PROT_PACK_UVP) != 0, pack_mv, pack_uvp_mv, pack_uvpr_mv)) {
            next_p |= JK_PROT_PACK_UVP;
        }

        if (reg_max_chg_current_ma > 0 &&
            bms_hyst_hi((prev_p & JK_PROT_CHG_OCP) != 0, current_ma, (int32_t)reg_max_chg_current_ma, (int32_t)((reg_max_chg_current_ma * 95) / 100))) {
            next_p |= JK_PROT_CHG_OCP;
        }
        if (reg_max_dsg_current_ma > 0 &&
            bms_hyst_hi((prev_p & JK_PROT_DSG_OCP) != 0, -current_ma, (int32_t)reg_max_dsg_current_ma, (int32_t)((reg_max_dsg_current_ma * 95) / 100))) {
            next_p |= JK_PROT_DSG_OCP;
        }

        int32_t mos_rel = setting_modified[0x1A] ? (int32_t)(int16_t)setting_overrides[0x1A] : (reg_mos_otp_deci_c - 100);
        if (bms_hyst_hi((prev_p & JK_PROT_MOS_OTP) != 0, mos_temp_deci_c, reg_mos_otp_deci_c, mos_rel, true)) {
            next_p |= JK_PROT_MOS_OTP;
        }

        int32_t min_ntc = (ntc_count > 0) ? 9999 : mos_temp_deci_c;
        int32_t max_ntc = (ntc_count > 0) ? -9999 : mos_temp_deci_c;
        for (uint8_t i = 0; i < ntc_count && i < 5; i++) {
            if (pack_temps_deci_c[i] < min_ntc) min_ntc = pack_temps_deci_c[i];
            if (pack_temps_deci_c[i] > max_ntc) max_ntc = pack_temps_deci_c[i];
        }

        int32_t chg_otpr = setting_modified[0x14] ? (int32_t)(int16_t)setting_overrides[0x14] : (reg_chg_otp_deci_c - 50);
        int32_t dsg_otpr = setting_modified[0x16] ? (int32_t)(int16_t)setting_overrides[0x16] : (reg_dsg_otp_deci_c - 100);
        int32_t chg_utpr = setting_modified[0x18] ? (int32_t)(int16_t)setting_overrides[0x18] : (reg_chg_utp_deci_c + 50);
        if (current_ma >= -50) {
            if (bms_hyst_hi((prev_p & JK_PROT_CHG_OTP) != 0, max_ntc, reg_chg_otp_deci_c, chg_otpr, true)) next_p |= JK_PROT_CHG_OTP;
            if (bms_hyst_lo((prev_p & JK_PROT_CHG_UTP) != 0, min_ntc, reg_chg_utp_deci_c, chg_utpr, true)) next_p |= JK_PROT_CHG_UTP;
        }
        if (current_ma <= 50) {
            if (bms_hyst_hi((prev_p & JK_PROT_DSG_OTP) != 0, max_ntc, reg_dsg_otp_deci_c, dsg_otpr, true)) next_p |= JK_PROT_DSG_OTP;
            if (bms_hyst_lo((prev_p & JK_PROT_DSG_UTP) != 0, min_ntc, -150, -100, true)) next_p |= JK_PROT_DSG_UTP;
        }
    }

    auto_protection_mask = next_p;
    protection_mask = manual_protection_mask | auto_protection_mask;
    if (protection_mask != 0) {
        statusLed.setState(LED_STATE_ALARM);
    } else {
        statusLed.setState(streaming_active ? LED_STATE_CONNECTED : LED_STATE_ADV);
    }
}

void JKBMSSimulator::update(uint32_t delta_ms) {
    if (delta_ms > 200) delta_ms = 200;

    if (balsim_active) {
        float min_v = 65535.0f;
        float max_v = 0.0f;
        for (uint8_t i = 0; i < cell_count; i++) {
            if (bal_cell_float_mv[i] < min_v) min_v = bal_cell_float_mv[i];
            if (bal_cell_float_mv[i] > max_v) max_v = bal_cell_float_mv[i];
        }

        float trigger_mv = (reg_balance_trigger_v_mv >= 5) ? (float)reg_balance_trigger_v_mv : 5.0f;
        bool all_balanced = ((max_v - min_v) <= trigger_mv);
        float dt = delta_ms / 1000.0f;

        if (all_balanced || balsim_remaining_s <= dt) {
            balsim_active = false;
            balsim_remaining_s = 0.0f;
            if (balsim_has_backup) {
                memcpy(cell_voltages_mv, cell_voltages_backup_mv, sizeof(cell_voltages_mv));
                balsim_has_backup = false;
            }
            if (bal_force_on) {
                balancer_enabled = true;
                balancer_status = 1;
                balance_current_ma = reg_max_balance_current_ma;
                bal_status_mask = (cell_count >= 32) ? 0xFFFFFFFFUL : ((1UL << cell_count) - 1UL);
            } else {
                balancer_status = 0;
                balance_current_ma = 0;
                bal_status_mask = 0;
            }
            Serial.println("[JK SIM] Balancing completed. Previous cell values restored.");
        } else {
            int balance_candidates[32];
            int candidate_count = 0;
            float excess_sum = 0.0f;
            for (uint8_t i = 0; i < cell_count; i++) {
                if (bal_cell_float_mv[i] > min_v + trigger_mv) {
                    balance_candidates[candidate_count++] = i;
                    excess_sum += (bal_cell_float_mv[i] - (min_v + trigger_mv));
                }
            }

            for (int i = 0; i < candidate_count; i++) {
                for (int j = i + 1; j < candidate_count; j++) {
                    if (bal_cell_float_mv[balance_candidates[j]] > bal_cell_float_mv[balance_candidates[i]]) {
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
                float by_max = ((max_v - (min_v + trigger_mv)) * (dt / balsim_remaining_s));
                step_per_cell = (by_sum > by_max) ? by_sum : by_max;
            }
            balsim_remaining_s -= dt;

            bal_status_mask = 0;
            for (int i = 0; i < active_count; i++) {
                int idx = balance_candidates[i];
                bal_cell_float_mv[idx] -= step_per_cell;
                if (bal_cell_float_mv[idx] < min_v + trigger_mv) bal_cell_float_mv[idx] = min_v + trigger_mv;
                cell_voltages_mv[idx] = (uint16_t)roundf(bal_cell_float_mv[idx]);
                bal_status_mask |= (1UL << idx);
            }
            balance_current_ma = reg_max_balance_current_ma;
            balancer_status = 1;
        }
    } else if (bal_force_on || balancer_enabled) {
        balancer_enabled = true;
        balance_current_ma = reg_max_balance_current_ma;
        balancer_status = (current_ma >= 0) ? 1 : 2;
        bal_status_mask = (cell_count >= 32) ? 0xFFFFFFFFUL : ((1UL << cell_count) - 1UL);
    } else {
        balance_current_ma = 0;
        balancer_status = 0;
        bal_status_mask = 0;
    }

    updateCalculatedFields();

    if (nvs_dirty && (millis() - nvs_dirty_ms >= 400)) {
        saveSettingsToNVS();
    }
}

size_t JKBMSSimulator::buildDeviceInfoFrame(uint8_t* out_buf, size_t max_len, const uint8_t* payload_10b, uint8_t seq_num) {
    size_t frame_len = 300; // Device Info Record 0x03 is always 300 bytes
    if (max_len < frame_len) return 0;

    memset(out_buf, 0, frame_len);
    // Header
    out_buf[0] = 0x55;
    out_buf[1] = 0xAA;
    out_buf[2] = 0xEB;
    out_buf[3] = 0x90;
    out_buf[4] = 0x03; // Record Type: Device Info
    out_buf[5] = frame_counter++; // Sequential frame counter

    // 06..21 (16 bytes): Model Name
    snprintf((char*)&out_buf[6], 16, "%s", device_name);

    // 22..29 (8 bytes): Hardware Version
    snprintf((char*)&out_buf[22], 8, "%s", hardware_ver);

    // 30..37 (8 bytes): Software Version
    snprintf((char*)&out_buf[30], 8, "%s", software_ver);

    // 38..41 (4 bytes uint32 LE): Uptime Seconds
    uint32_t uptime = (millis() - boot_time_ms) / 1000;
    memcpy(&out_buf[38], &uptime, 4);

    // 42..45 (4 bytes uint32 LE): Total Cycles
    memcpy(&out_buf[42], &cycle_count, 4);

    // 46..61 (16 bytes): Vendor / Device Alias
    snprintf((char*)&out_buf[46], 16, "%s", device_name);

    // 62..77 (16 bytes): Passcode 1
    snprintf((char*)&out_buf[62], 16, "1234");

    // 78..85 (8 bytes): Manufacturing Date
    snprintf((char*)&out_buf[78], 8, "230501");

    // 86..101 (16 bytes): Serial Number
    snprintf((char*)&out_buf[86], 16, "%s", serial_number);

    // 102..117 (16 bytes): User Custom Name
    snprintf((char*)&out_buf[102], 16, "%s", device_name);

    // 118..133 (16 bytes): Passcode 2
    snprintf((char*)&out_buf[118], 16, "%s", password);

    // CRC at byte 299
    out_buf[frame_len - 1] = calculateCRC8(out_buf, frame_len - 1);
    return frame_len;
}

size_t JKBMSSimulator::buildSettingsFrame(uint8_t* out_buf, size_t max_len, uint8_t seq_num) {
    size_t frame_len = 300; // Settings Record 0x01 is always 300 bytes
    if (max_len < frame_len) return 0;

    memset(out_buf, 0, frame_len);
    // Header
    out_buf[0] = 0x55;
    out_buf[1] = 0xAA;
    out_buf[2] = 0xEB;
    out_buf[3] = 0x90;
    out_buf[4] = 0x01; // Record Type: Settings
    out_buf[5] = frame_counter++; // Sequential frame counter (modulo 256)

    // JK02_24S Settings Memory Map (32-bit LE mostly)
    // 6..9: Smart sleep voltage
    uint32_t val;
    val = reg_smart_sleep_v_mv; memcpy(&out_buf[6], &val, 4);
    // 10..13: Cell UVP
    val = reg_cell_uvp_mv; memcpy(&out_buf[10], &val, 4);
    // 14..17: Cell UVPR
    val = reg_cell_uvpr_mv; memcpy(&out_buf[14], &val, 4);
    // 18..21: Cell OVP
    val = reg_cell_ovp_mv; memcpy(&out_buf[18], &val, 4);
    // 22..25: Cell OVPR
    val = reg_cell_ovpr_mv; memcpy(&out_buf[22], &val, 4);
    // 26..29: Balance trigger voltage
    val = reg_balance_trigger_v_mv; memcpy(&out_buf[26], &val, 4);
    // 30..33: SOC 100% voltage
    val = reg_soc_100_v_mv; memcpy(&out_buf[30], &val, 4);
    // 34..37: SOC 0% voltage
    val = reg_soc_0_v_mv; memcpy(&out_buf[34], &val, 4);
    // 38..41: Cell request charge voltage (RCV)
    val = reg_rcv_v_mv; memcpy(&out_buf[38], &val, 4);
    // 42..45: Cell request float voltage (RFV)
    val = reg_rfv_v_mv; memcpy(&out_buf[42], &val, 4);
    // 46..49: Power off voltage
    val = reg_power_off_v_mv; memcpy(&out_buf[46], &val, 4);
    // 50..53: Max charge current
    val = reg_max_chg_current_ma; memcpy(&out_buf[50], &val, 4);
    // 54..57: Charge OCP delay (use 30s)
    val = 30; memcpy(&out_buf[54], &val, 4);
    // 58..61: Charge OCP recovery (use 60s)
    val = 60; memcpy(&out_buf[58], &val, 4);
    // 62..65: Max discharge current
    val = reg_max_dsg_current_ma; memcpy(&out_buf[62], &val, 4);
    // 66..69: Discharge OCP delay (use 30s)
    val = 30; memcpy(&out_buf[66], &val, 4);
    // 70..73: Discharge OCP recovery (use 60s)
    val = 60; memcpy(&out_buf[70], &val, 4);
    // 78..81: Max balance current
    val = reg_max_balance_current_ma; memcpy(&out_buf[78], &val, 4);
    // 82..85: Charge OTP (0.1 C)
    val = reg_chg_otp_deci_c; memcpy(&out_buf[82], &val, 4);
    // 86..89: Charge OTP Recovery (0.1 C)
    val = reg_chg_otp_deci_c - 100; memcpy(&out_buf[86], &val, 4);
    // 90..93: Discharge OTP (0.1 C)
    val = reg_dsg_otp_deci_c; memcpy(&out_buf[90], &val, 4);
    // 94..97: Discharge OTP Recovery (0.1 C)
    val = reg_dsg_otp_deci_c - 100; memcpy(&out_buf[94], &val, 4);
    // 98..101: Charge UTP (0.1 C)
    val = reg_chg_utp_deci_c; memcpy(&out_buf[98], &val, 4);
    // 102..105: Charge UTP Recovery (0.1 C)
    val = reg_chg_utp_deci_c + 100; memcpy(&out_buf[102], &val, 4);
    // 106..109: MOS OTP (0.1 C)
    val = reg_mos_otp_deci_c; memcpy(&out_buf[106], &val, 4);
    // 110..113: MOS OTP Recovery (0.1 C)
    val = reg_mos_otp_deci_c - 100; memcpy(&out_buf[110], &val, 4);
    // 114..117: Cell count
    val = cell_count; memcpy(&out_buf[114], &val, 4);

    // 118..121: Charge switch
    val = charge_mos_enabled ? 1 : 0; memcpy(&out_buf[118], &val, 4);
    // 122..125: Discharge switch
    val = discharge_mos_enabled ? 1 : 0; memcpy(&out_buf[122], &val, 4);
    // 126..129: Balancer switch
    val = balancer_enabled ? 1 : 0; memcpy(&out_buf[126], &val, 4);
    // 130..133: Nominal battery capacity (Ah)
    val = nominal_capacity_mah; memcpy(&out_buf[130], &val, 4);
    // 134..137: SCP delay
    // 138..141: Start balance voltage
    val = reg_start_balance_v_mv; memcpy(&out_buf[138], &val, 4);

    // Overlay dynamically modified parameters
    for (int i = 0; i < 0x40; i++) {
        // Skip switch offsets (28=Charge, 29=Discharge, 30=Balancer) as they are handled by bool flags
        if (i == 28 || i == 29 || i == 30) continue;
        
        if (setting_modified[i]) {
            memcpy(&out_buf[6 + i * 4], &setting_overrides[i], 4);
        }
    }

    // CRC at end
    out_buf[frame_len - 1] = calculateCRC8(out_buf, frame_len - 1);
    return frame_len;
}

size_t JKBMSSimulator::buildCellInfoFrame(uint8_t* out_buf, size_t max_len, uint8_t seq_num) {
    bool is_32s = (protocol_version == PROTOCOL_JK02_32S) || (cell_count > 24);
    size_t frame_len = is_32s ? 320 : 300;
    if (max_len < frame_len) return 0;

    memset(out_buf, 0, frame_len);
    // Header
    out_buf[0] = 0x55;
    out_buf[1] = 0xAA;
    out_buf[2] = 0xEB;
    out_buf[3] = 0x90;
    out_buf[4] = 0x02; // Record Type: Cell Info Telemetry
    out_buf[5] = (seq_num != 0) ? seq_num : frame_counter++;

    if (is_32s) {
        // Offsets according to JK02_32S Specification
        // Cell Voltages 1..32 (Bytes 6..69)
        uint16_t total_v_sum = 0;
        uint16_t min_v = 0xFFFF;
        uint16_t max_v = 0;
        uint8_t min_id = 1;
        uint8_t max_id = 1;

        for (int i = 0; i < 32; i++) {
            uint16_t v = (i < cell_count) ? cell_voltages_mv[i] : 0;
            out_buf[6 + i * 2] = v & 0xFF;
            out_buf[7 + i * 2] = (v >> 8) & 0xFF;

            if (i < cell_count) {
                total_v_sum += v;
                if (v < min_v) { min_v = v; min_id = i + 1; }
                if (v > max_v) { max_v = v; max_id = i + 1; }
            }
        }
        if (cell_count == 0) { min_v = 0; max_v = 0; }
        uint16_t avg_v = (cell_count > 0) ? (total_v_sum / cell_count) : 0;
        uint16_t delta_v = (max_v >= min_v) ? (max_v - min_v) : 0;

        // Active Cells Bitmask (Bytes 70..73)
        out_buf[70] = active_cells_mask & 0xFF;
        out_buf[71] = (active_cells_mask >> 8) & 0xFF;
        out_buf[72] = (active_cells_mask >> 16) & 0xFF;
        out_buf[73] = (active_cells_mask >> 24) & 0xFF;

        // Avg V (74..75), Delta V (76..77), Max ID (78), Min ID (79)
        out_buf[74] = avg_v & 0xFF; out_buf[75] = (avg_v >> 8) & 0xFF;
        out_buf[76] = delta_v & 0xFF; out_buf[77] = (delta_v >> 8) & 0xFF;
        out_buf[78] = max_id;
        out_buf[79] = min_id;

        // Cell Resistances (Bytes 80..143)
        for (int i = 0; i < 32; i++) {
            uint16_t r = (i < cell_count) ? cell_resistances_mohm[i] : 0;
            out_buf[80 + i * 2] = r & 0xFF;
            out_buf[81 + i * 2] = (r >> 8) & 0xFF;
        }

        // MOSFET Temp (Bytes 144..145)
        out_buf[144] = mos_temp_deci_c & 0xFF;
        out_buf[145] = (mos_temp_deci_c >> 8) & 0xFF;

        // Pack Voltage (Bytes 150..153 uint32 LE)
        uint32_t pack_v = getTotalVoltage() * 1000.0f;
        out_buf[150] = pack_v & 0xFF;
        out_buf[151] = (pack_v >> 8) & 0xFF;
        out_buf[152] = (pack_v >> 16) & 0xFF;
        out_buf[153] = (pack_v >> 24) & 0xFF;

        // Pack Current (Bytes 158..161 int32 LE)
        out_buf[158] = current_ma & 0xFF;
        out_buf[159] = (current_ma >> 8) & 0xFF;
        out_buf[160] = (current_ma >> 16) & 0xFF;
        out_buf[161] = (current_ma >> 24) & 0xFF;

        // Temp Sensors 1 & 2 (Bytes 162..165)
        out_buf[162] = pack_temps_deci_c[0] & 0xFF; out_buf[163] = (pack_temps_deci_c[0] >> 8) & 0xFF;
        out_buf[164] = pack_temps_deci_c[1] & 0xFF; out_buf[165] = (pack_temps_deci_c[1] >> 8) & 0xFF;

        // Protection Bitmask (Bytes 166..169 uint32 LE)
        out_buf[166] = protection_mask & 0xFF;
        out_buf[167] = (protection_mask >> 8) & 0xFF;
        out_buf[168] = (protection_mask >> 16) & 0xFF;
        out_buf[169] = (protection_mask >> 24) & 0xFF;

        // Balance Current (170..171), Status (172), SOC (173)
        out_buf[170] = balance_current_ma & 0xFF; out_buf[171] = (balance_current_ma >> 8) & 0xFF;
        out_buf[172] = balancer_status;
        out_buf[173] = soc;

        // Remaining Cap (174..177), Nominal Cap (178..181), Cycle Count (182..185), Total Ah (186..189)
        memcpy(&out_buf[174], &remaining_capacity_mah, 4);
        memcpy(&out_buf[178], &nominal_capacity_mah, 4);
        memcpy(&out_buf[182], &cycle_count, 4);
        memcpy(&out_buf[186], &total_ah_output_mah, 4);

        // SOH (190)
        out_buf[190] = soh;

        // Uptime (194..197)
        uint32_t uptime = (millis() - boot_time_ms) / 1000;
        memcpy(&out_buf[194], &uptime, 4);

        // MOS Switches (198 Chg, 199 Dsg, 200 Precharge, 215 Heating)
        out_buf[198] = isChgMosActive() ? 1 : 0;
        out_buf[199] = isDsgMosActive() ? 1 : 0;
        out_buf[200] = precharge_mos_enabled ? 1 : 0;
        out_buf[215] = heating_enabled ? 1 : 0;

        // Temp Sensors 3, 4, 5 (254..259)
        out_buf[254] = pack_temps_deci_c[4] & 0xFF; out_buf[255] = (pack_temps_deci_c[4] >> 8) & 0xFF;
        out_buf[256] = pack_temps_deci_c[3] & 0xFF; out_buf[257] = (pack_temps_deci_c[3] >> 8) & 0xFF;
        out_buf[258] = pack_temps_deci_c[2] & 0xFF; out_buf[259] = (pack_temps_deci_c[2] >> 8) & 0xFF;
    } else { // JK02_24S
        // Offsets according to JK02_24S (300 bytes total frame length)
        
        uint16_t total_v_sum = 0;
        uint16_t min_v = 0xFFFF;
        uint16_t max_v = 0;
        uint8_t min_id = 1;
        uint8_t max_id = 1;

        // 6..53: Cell Voltages (24 cells, 2 bytes each)
        for (int i = 0; i < 24; i++) {
            uint16_t v = (i < cell_count) ? cell_voltages_mv[i] : 0;
            out_buf[6 + i * 2] = v & 0xFF;
            out_buf[7 + i * 2] = (v >> 8) & 0xFF;

            if (i < cell_count) {
                total_v_sum += v;
                if (v < min_v) { min_v = v; min_id = i + 1; }
                if (v > max_v) { max_v = v; max_id = i + 1; }
            }
        }
        if (cell_count == 0) { min_v = 0; max_v = 0; }
        uint16_t avg_v = (cell_count > 0) ? (total_v_sum / cell_count) : 0;
        uint16_t delta_v = (max_v >= min_v) ? (max_v - min_v) : 0;

        // 54..57: Active Cells Bitmask (uint32)
        out_buf[54] = active_cells_mask & 0xFF;
        out_buf[55] = (active_cells_mask >> 8) & 0xFF;
        out_buf[56] = (active_cells_mask >> 16) & 0xFF;
        out_buf[57] = (active_cells_mask >> 24) & 0xFF;

        // 58..59: Avg Cell Voltage
        out_buf[58] = avg_v & 0xFF; out_buf[59] = (avg_v >> 8) & 0xFF;

        // 60..61: Delta Cell Voltage
        out_buf[60] = delta_v & 0xFF; out_buf[61] = (delta_v >> 8) & 0xFF;

        // 62: Max voltage cell ID, 63: Min voltage cell ID
        out_buf[62] = max_id;
        out_buf[63] = min_id;

        // 64..111: Cell Resistances (24 cells, 2 bytes each)
        for (int i = 0; i < 24; i++) {
            uint16_t r = (i < cell_count) ? cell_resistances_mohm[i] : 0;
            out_buf[64 + i * 2] = r & 0xFF;
            out_buf[65 + i * 2] = (r >> 8) & 0xFF;
        }

        // 112..113: Unknown112 (left 0)
        
        // 114..117: Wire resistance warning bitmask (left 0)

        // 118..121: Pack Voltage (uint32 LE, mV)
        uint32_t pack_v = getTotalVoltage() * 1000.0f;
        out_buf[118] = pack_v & 0xFF; out_buf[119] = (pack_v >> 8) & 0xFF;
        out_buf[120] = (pack_v >> 16) & 0xFF; out_buf[121] = (pack_v >> 24) & 0xFF;

        // 122..125: Battery Power (mW uint32)
        uint32_t power_mw = std::abs((int64_t)pack_v * (int64_t)current_ma / 1000);
        out_buf[122] = power_mw & 0xFF; out_buf[123] = (power_mw >> 8) & 0xFF;
        out_buf[124] = (power_mw >> 16) & 0xFF; out_buf[125] = (power_mw >> 24) & 0xFF;

        // 126..129: Pack Current (int32 LE, mA)
        out_buf[126] = current_ma & 0xFF; out_buf[127] = (current_ma >> 8) & 0xFF;
        out_buf[128] = (current_ma >> 16) & 0xFF; out_buf[129] = (current_ma >> 24) & 0xFF;

        // 130..131: Temp 1, 132..133: Temp 2 (0.1 C)
        out_buf[130] = pack_temps_deci_c[0] & 0xFF; out_buf[131] = (pack_temps_deci_c[0] >> 8) & 0xFF;
        out_buf[132] = pack_temps_deci_c[1] & 0xFF; out_buf[133] = (pack_temps_deci_c[1] >> 8) & 0xFF;

        // 134..135: MOS Temp (0.1 C)
        out_buf[134] = mos_temp_deci_c & 0xFF; out_buf[135] = (mos_temp_deci_c >> 8) & 0xFF;

        // 136..137: Protection Bitmask (uint16 LE)
        out_buf[136] = protection_mask & 0xFF; out_buf[137] = (protection_mask >> 8) & 0xFF;

        // 138..139: Balance Current (mA)
        out_buf[138] = balance_current_ma & 0xFF; out_buf[139] = (balance_current_ma >> 8) & 0xFF;

        // 140: Balancer Status (0=off, 1=charge, 2=discharge)
        out_buf[140] = balancer_status;

        // 141: SOC (%)
        out_buf[141] = soc;

        // 142..145: Capacity Remain (mAh uint32)
        memcpy(&out_buf[142], &remaining_capacity_mah, 4);

        // 146..149: Nominal Capacity (mAh uint32)
        memcpy(&out_buf[146], &nominal_capacity_mah, 4);

        // 150..153: Cycle Count (uint32)
        memcpy(&out_buf[150], &cycle_count, 4);

        // 154..157: Cycle Capacity (mAh uint32)
        memcpy(&out_buf[154], &total_ah_output_mah, 4);

        // 158: SOH (%)
        out_buf[158] = soh;

        // 159: Precharge switch
        out_buf[159] = precharge_mos_enabled ? 1 : 0;

        // 160..161: User Alarm
        out_buf[160] = 0x00; out_buf[161] = 0x00;

        // 162..165: Uptime (seconds)
        uint32_t uptime = (millis() - boot_time_ms) / 1000;
        memcpy(&out_buf[162], &uptime, 4);

        // 166: Charge MOS, 167: Discharge MOS
        out_buf[166] = isChgMosActive() ? 1 : 0;
        out_buf[167] = isDsgMosActive() ? 1 : 0;

        // 168: Precharging MOS duplicate flag, 169: Balancer duplicate flag
        out_buf[168] = precharge_mos_enabled ? 1 : 0;
        out_buf[169] = (balancer_status != 0) ? 1 : 0;

        // 182..183: Temperature sensor bitmask (bit0=MOS, bit1=T1, bit2=T2)
        uint8_t t_present = 0x01;
        if (ntc_count >= 1) t_present |= 0x02;
        if (ntc_count >= 2) t_present |= 0x04;
        out_buf[182] = t_present;
        out_buf[183] = heating_enabled ? 1 : 0; // ESPHome parses heating here too for 24S

        // 204..205: Heating current
        out_buf[204] = 0; out_buf[205] = 0;

        // 222..227: Temp Sensors 3, 4, 5 (0.1 C)
        // Set to 25.0 C (250 = 0x00FA) to ensure they are valid if the app checks them
        out_buf[222] = 0xFA; out_buf[223] = 0x00;
        out_buf[224] = 0xFA; out_buf[225] = 0x00;
        out_buf[226] = 0xFA; out_buf[227] = 0x00;
    }

    out_buf[frame_len - 1] = calculateCRC8(out_buf, frame_len - 1);
    return frame_len;
}

size_t JKBMSSimulator::buildLogbookFrame(uint8_t* out_buf, size_t max_len, uint8_t seq_num) {
    size_t frame_len = 300; // Logbook Record 0x04 is always 300 bytes
    if (max_len < frame_len) return 0;

    memset(out_buf, 0, frame_len);
    out_buf[0] = 0x55;
    out_buf[1] = 0xAA;
    out_buf[2] = 0xEB;
    out_buf[3] = 0x90;
    out_buf[4] = 0x04; // Record Type: Logbook
    out_buf[5] = (seq_num != 0) ? seq_num : frame_counter++;

    // Simulated Boot Event Code (0x01 = Boot)
    out_buf[6] = 0x01; // Logbook Code Boot
    out_buf[7] = 0x00;

    out_buf[frame_len - 1] = calculateCRC8(out_buf, frame_len - 1);
    return frame_len;
}

size_t JKBMSSimulator::buildLegacy4E57Frame(uint8_t* out_buf, size_t max_len) {
    if (max_len < 160) return 0;
    size_t pos = 0;
    // Legacy 0x4E 0x57 header (bytes 2..3 filled with frame_len = total_len - 2)
    out_buf[pos++] = 0x4E;
    out_buf[pos++] = 0x57;
    out_buf[pos++] = 0x00;
    out_buf[pos++] = 0x00;
    // Terminal ID (4B), Command 0x06, Source 0x01 (BMS), Transport 0x00
    out_buf[pos++] = 0x00; out_buf[pos++] = 0x00; out_buf[pos++] = 0x00; out_buf[pos++] = 0x00;
    out_buf[pos++] = 0x06;
    out_buf[pos++] = 0x01;
    out_buf[pos++] = 0x00;

    // Tag 0x79: Cell voltages (1 byte len = cell_count * 3, then [idx, mv_hi, mv_lo])
    uint8_t nCells = (cell_count > 32) ? 32 : cell_count;
    out_buf[pos++] = 0x79;
    out_buf[pos++] = (uint8_t)(nCells * 3);
    for (uint8_t i = 0; i < nCells; i++) {
        uint16_t mv = cell_voltages_mv[i];
        out_buf[pos++] = (uint8_t)(i + 1);
        out_buf[pos++] = (uint8_t)((mv >> 8) & 0xFF);
        out_buf[pos++] = (uint8_t)(mv & 0xFF);
    }

    // Tag 0x80: MOS Temp (int16 BE °C)
    int16_t t_mos_c = (int16_t)(mos_temp_deci_c / 10);
    out_buf[pos++] = 0x80;
    out_buf[pos++] = (uint8_t)((t_mos_c >> 8) & 0xFF);
    out_buf[pos++] = (uint8_t)(t_mos_c & 0xFF);

    // Tag 0x81 / 0x82: Temp T1, T2 (int16 BE °C)
    int16_t t1_c = (int16_t)(pack_temps_deci_c[0] / 10);
    int16_t t2_c = (int16_t)(pack_temps_deci_c[1] / 10);
    out_buf[pos++] = 0x81;
    out_buf[pos++] = (uint8_t)((t1_c >> 8) & 0xFF);
    out_buf[pos++] = (uint8_t)(t1_c & 0xFF);
    out_buf[pos++] = 0x82;
    out_buf[pos++] = (uint8_t)((t2_c >> 8) & 0xFF);
    out_buf[pos++] = (uint8_t)(t2_c & 0xFF);

    // Tag 0x83: Total Voltage (uint16 BE 0.01 V)
    uint16_t v_centi = (uint16_t)(getTotalVoltage() * 100.0f + 0.5f);
    out_buf[pos++] = 0x83;
    out_buf[pos++] = (uint8_t)((v_centi >> 8) & 0xFF);
    out_buf[pos++] = (uint8_t)(v_centi & 0xFF);

    // Tag 0x84: Current (uint16 BE 0.01 A, bit 15 = is_charging)
    uint16_t cur_centi = (uint16_t)(abs(current_ma) / 10);
    if (current_ma > 0) cur_centi |= 0x8000;
    out_buf[pos++] = 0x84;
    out_buf[pos++] = (uint8_t)((cur_centi >> 8) & 0xFF);
    out_buf[pos++] = (uint8_t)(cur_centi & 0xFF);

    // Tag 0x85: SOC (%)
    out_buf[pos++] = 0x85;
    out_buf[pos++] = soc;

    // Tag 0x86: Temp sensor count
    out_buf[pos++] = 0x86;
    out_buf[pos++] = ntc_count;

    // Tag 0x87: Cycle count (uint16 BE)
    uint16_t cyc16 = (cycle_count > 65535) ? 65535 : (uint16_t)cycle_count;
    out_buf[pos++] = 0x87;
    out_buf[pos++] = (uint8_t)((cyc16 >> 8) & 0xFF);
    out_buf[pos++] = (uint8_t)(cyc16 & 0xFF);

    // Tag 0x89: Nominal Capacity (uint32 BE mAh)
    out_buf[pos++] = 0x89;
    out_buf[pos++] = (uint8_t)((nominal_capacity_mah >> 24) & 0xFF);
    out_buf[pos++] = (uint8_t)((nominal_capacity_mah >> 16) & 0xFF);
    out_buf[pos++] = (uint8_t)((nominal_capacity_mah >> 8) & 0xFF);
    out_buf[pos++] = (uint8_t)(nominal_capacity_mah & 0xFF);

    // Tag 0x8A: Total cell count (uint16 BE)
    out_buf[pos++] = 0x8A;
    out_buf[pos++] = 0x00;
    out_buf[pos++] = nCells;

    // Tag 0x8B: Warnings (uint16 BE)
    uint16_t warn16 = (uint16_t)(protection_mask & 0xFFFF);
    out_buf[pos++] = 0x8B;
    out_buf[pos++] = (uint8_t)((warn16 >> 8) & 0xFF);
    out_buf[pos++] = (uint8_t)(warn16 & 0xFF);

    // Tag 0x8C: Status (bit 0 = Charge MOS, bit 1 = Discharge MOS, bit 2 = Balance)
    uint16_t st16 = 0;
    if (isChgMosActive()) st16 |= 0x0001;
    if (isDsgMosActive()) st16 |= 0x0002;
    if (balancer_status != 0 || isBalancerEnabled()) st16 |= 0x0004;
    out_buf[pos++] = 0x8C;
    out_buf[pos++] = (uint8_t)((st16 >> 8) & 0xFF);
    out_buf[pos++] = (uint8_t)(st16 & 0xFF);

    // Fill length field (total_len - 2, including 4-byte checksum at end)
    uint16_t frame_len = (uint16_t)(pos + 4 - 2);
    out_buf[2] = (uint8_t)((frame_len >> 8) & 0xFF);
    out_buf[3] = (uint8_t)(frame_len & 0xFF);

    // 4-byte big-endian additive checksum
    uint32_t sum = 0;
    for (size_t i = 0; i < pos; i++) sum += out_buf[i];
    out_buf[pos++] = (uint8_t)((sum >> 24) & 0xFF);
    out_buf[pos++] = (uint8_t)((sum >> 16) & 0xFF);
    out_buf[pos++] = (uint8_t)((sum >> 8) & 0xFF);
    out_buf[pos++] = (uint8_t)(sum & 0xFF);
    return pos;
}

bool JKBMSSimulator::processInboundCommand(const uint8_t* cmd_data, size_t len, uint8_t* resp_buf, size_t& resp_len, uint8_t& resp_record_type) {
    // Legacy 0x4E 0x57 protocol handling (when legacy mode is active)
    if (len >= 21 && cmd_data[0] == 0x4E && cmd_data[1] == 0x57) {
        if (protocol_version != PROTOCOL_LEGACY_4E57) {
            return false;
        }
        uint32_t calc = 0;
        for (size_t i = 0; i < len - 4; i++) calc += cmd_data[i];
        uint32_t pktSum = ((uint32_t)cmd_data[len - 4] << 24) | ((uint32_t)cmd_data[len - 3] << 16) |
                          ((uint32_t)cmd_data[len - 2] << 8)  | (uint32_t)cmd_data[len - 1];
        if (calc != pktSum) return false;
        statusLed.triggerActivity(0xFFFF00, 150);
        resp_record_type = 0x4E;
        resp_len = buildLegacy4E57Frame(resp_buf, 512);
        return resp_len > 0;
    }

    if (protocol_version == PROTOCOL_LEGACY_4E57) {
        return false;
    }
    if (len < 20) return false;

    // Header check
    if (cmd_data[0] != 0xAA || cmd_data[1] != 0x55 || cmd_data[2] != 0x90 || cmd_data[3] != 0xEB) {
        return false;
    }

    // CRC check
    uint8_t crc = calculateCRC8(cmd_data, 19);
    if (crc != cmd_data[19]) {
if (protocol_log_level == 2) {         Serial.printf("[JK] BLE Response -> Status: 0x80, Payload Len: 0\n");
 }
        return false;
    }

    uint8_t cmd_code = cmd_data[4];
    uint8_t reg_id = cmd_data[5];
    uint8_t seq_num = cmd_data[16]; // Sequence Counter sent by host
    statusLed.triggerActivity(0xFFFF00, 150); // Yellow flash for BLE command activity

    if (cmd_code == 0x97) {
if (protocol_log_level == 2) {         Serial.printf("[JK] BLE Read Request -> Reg: 0x%02X\n", cmd_code);
 }
    } else if (cmd_code == 0x96) {
if (protocol_log_level == 2) {         Serial.printf("[JK] BLE Read Request -> Reg: 0x%02X (Settings)\n", cmd_code);
 }
    } else if (cmd_code == 0xA1) {
if (protocol_log_level == 2) {         Serial.printf("[JK] BLE Read Request -> Reg: 0x%02X (Logbook)\n", cmd_code);
 }
    } else if (cmd_code == 0x93) {
if (protocol_log_level == 2) {         Serial.printf("[JK] BLE Write Request -> Reg: 0x%02X (Auth)\n", cmd_code);
 }
    } else {
if (protocol_log_level == 2) {         Serial.printf("[JK] BLE Write Request -> Reg: 0x%02X, Cmd: 0x%02X\n", reg_id, cmd_code);
 }
    }

    switch (cmd_code) {
        case 0x97: // Device Info request
            resp_record_type = 0x03;
            resp_len = buildDeviceInfoFrame(resp_buf, 512, &cmd_data[6], seq_num);
if (protocol_log_level == 2) {             Serial.printf("[JK] BLE Response -> Status: 0x00, Payload Len: %d\n", resp_len);
 }
            return true;

        case 0x93: // Authentication / Host Password
            // Simple logic: we accept all passwords
            resp_len = 0;
            resp_record_type = 0; // Wait for async C8 auth ack
if (protocol_log_level == 2) {             Serial.printf("[JK] BLE Response -> Status: 0x00, Payload Len: 0 (Auth ACK Pending)\n");
 }
            return true;

        case 0x96: // Settings request & Start Stream
            streaming_active = true;
            resp_record_type = 0x01;
            resp_len = buildSettingsFrame(resp_buf, 512, seq_num);
if (protocol_log_level == 2) {             Serial.printf("[JK] BLE Response -> Status: 0x00, Payload Len: %d\n", resp_len);
 }
            return true;

        case 0xA1: // Logbook Request
            resp_record_type = 0x04;
            resp_len = buildLogbookFrame(resp_buf, 512, seq_num);
if (protocol_log_level == 2) {             Serial.printf("[JK] BLE Response -> Status: 0x00, Payload Len: %d\n", resp_len);
 }
            return true;

        default: {
            // Write register command. cmd_code is the holding register address.
            // reg_id is the length in bytes (usually 4).
            // Value is in cmd_data[6..9] (little endian uint32_t).
            uint32_t val32 = cmd_data[6] | (cmd_data[7] << 8) | (cmd_data[8] << 16) | (cmd_data[9] << 24);
            
            Serial.printf("[JK] App Write Setting -> Reg: 0x%02X, Val: %u (0x%08X)\n", cmd_code, val32, val32);

            // The Write Command Code is exactly (Settings Frame Index + 1).
            uint8_t settings_index = cmd_code - 1;
            if (settings_index < 0x40) {
                setting_modified[settings_index] = true;
                setting_overrides[settings_index] = val32;
            }

            switch (cmd_code) {
                case 0x01: reg_smart_sleep_v_mv = (uint16_t)val32; break;
                case 0x02: reg_cell_uvp_mv = (uint16_t)val32; break;
                case 0x03: reg_cell_uvpr_mv = (uint16_t)val32; break;
                case 0x04: reg_cell_ovp_mv = (uint16_t)val32; break;
                case 0x05: reg_cell_ovpr_mv = (uint16_t)val32; break;
                case 0x06: reg_balance_trigger_v_mv = (uint16_t)val32; break;
                case 0x07: reg_soc_100_v_mv = (uint16_t)val32; break;
                case 0x08: reg_soc_0_v_mv = (uint16_t)val32; break;
                case 0x09: reg_rcv_v_mv = (uint16_t)val32; break;
                case 0x0A: reg_rfv_v_mv = (uint16_t)val32; break;
                case 0x0B: reg_power_off_v_mv = (uint16_t)val32; break;
                case 0x0C: reg_max_chg_current_ma = val32; break;
                case 0x0F: reg_max_dsg_current_ma = val32; break;
                case 0x13: reg_max_balance_current_ma = (uint16_t)val32; break;
                case 0x14: reg_chg_otp_deci_c = (int16_t)val32; break;
                case 0x16: reg_dsg_otp_deci_c = (int16_t)val32; break;
                case 0x18: reg_chg_utp_deci_c = (int16_t)val32; break;
                case 0x1A: reg_mos_otp_deci_c = (int16_t)val32; break;
                case 0x1C: // Cell count
                    if (val32 >= 1 && val32 <= 32) {
                        uint16_t fill_mv = (cell_count > 0) ? cell_voltages_mv[0] : 3950;
                        for (uint8_t i = cell_count; i < (uint8_t)val32; i++) cell_voltages_mv[i] = fill_mv;
                        cell_count = (uint8_t)val32;
                    }
                    break;
                case 0x1D: // Charge MOS Switch
                    charge_mos_enabled = (val32 != 0);
                    break;
                case 0x1E: // Discharge MOS Switch
                    discharge_mos_enabled = (val32 != 0);
                    break;
                case 0x1F: // Balancer Switch
                    setBalancerEnabled(val32 != 0);
                    break;
                case 0x20: // Nominal Capacity (mAh or Ah depending on app version)
                    if (val32 > 0) nominal_capacity_mah = (val32 < 1000) ? (val32 * 1000) : val32;
                    break;
                case 0x22:
                    reg_start_balance_v_mv = (uint16_t)val32;
                    break;
                case 0x40: // Power/Emergency Switch
                    charge_mos_enabled = (val32 != 0);
                    discharge_mos_enabled = (val32 != 0);
                    break;
                case 0x68: // Preset NMC
                    applyChemistryPreset(CHEMISTRY_NMC);
                    break;
                case 0x69: // Preset LFP
                    applyChemistryPreset(CHEMISTRY_LFP);
                    break;
                case 0x6A: // Preset LTO
                    applyChemistryPreset(CHEMISTRY_LTO);
                    break;
                default:
                    break;
            }

            markSettingsDirty();
            // App expects a 20-byte ACK. Echoing the command frame back.
            memcpy(resp_buf, cmd_data, 20);
            resp_record_type = 0x00;
            resp_len = 20;
if (protocol_log_level == 2) {             Serial.printf("[JK] BLE Response -> Status: 0x00, Payload Len: %d\n", resp_len);
 }
            return true;
        }
    }
}

void JKBMSSimulator::loadSettingsFromNVS() {
    Preferences prefs;
    if (!prefs.begin(JK_NVS_NAMESPACE, true)) {
        Serial.println("[JK SIM] No NVS namespace yet. Using factory defaults.");
        return;
    }
    size_t storedLen = prefs.getBytesLength(JK_NVS_KEY);
    if (storedLen != sizeof(JkNvsState)) {
        prefs.end();
        Serial.println("[JK SIM] No saved NVS state found. Using factory defaults.");
        return;
    }
    std::unique_ptr<JkNvsState> st_ptr(new (std::nothrow) JkNvsState());
    if (!st_ptr) {
        prefs.end();
        return;
    }
    JkNvsState& st = *st_ptr;
    size_t readLen = prefs.getBytes(JK_NVS_KEY, &st, sizeof(JkNvsState));
    prefs.end();

    if (readLen != sizeof(st) || st.magic != JK_NVS_MAGIC || st.version != JK_NVS_VERSION) {
        Serial.println("[JK SIM] NVS state version mismatch. Using factory defaults.");
        return;
    }

    active_chem = (st.active_chem <= 2) ? st.active_chem : 0;
    cell_count = (st.cell_count >= 1 && st.cell_count <= 32) ? st.cell_count : 16;
    ntc_count = (st.ntc_count <= 4) ? st.ntc_count : 2;
    soc = (st.soc <= 100) ? st.soc : 85;
    soc_override_active = (st.soc_override_active != 0);
    charge_mos_enabled = (st.charge_mos_enabled != 0);
    discharge_mos_enabled = (st.discharge_mos_enabled != 0);
    balancer_enabled = (st.balancer_enabled != 0);
    bal_force_on = (st.bal_force_on != 0);
    auto_protect_enabled = ((st.reserved & 0x01) == 0);
    uint8_t encProto = (uint8_t)((st.reserved >> 1) & 0x03);
    uint8_t decProto = (uint8_t)(encProto ^ 1); // 00 -> 1 (JK02_24S default, backward-compatible)
    protocol_version = (decProto <= 2) ? (JKProtocolVersion)decProto : PROTOCOL_JK02_24S;
    bal_duration_s = (st.bal_duration_s >= 5 && st.bal_duration_s <= 3600) ? st.bal_duration_s : 45;

    memcpy(cell_voltages_mv, st.cell_voltages_mv, sizeof(cell_voltages_mv));
    current_ma = st.current_ma;
    mos_temp_deci_c = st.mos_temp_deci_c;
    memcpy(pack_temps_deci_c, st.pack_temps_deci_c, sizeof(pack_temps_deci_c));
    nominal_capacity_mah = (st.nominal_capacity_mah > 0) ? st.nominal_capacity_mah : 25000;
    cycle_count = (st.cycle_count <= 65535) ? st.cycle_count : 42;
    memcpy(setting_modified, st.setting_modified, sizeof(setting_modified));
    memcpy(setting_overrides, st.setting_overrides, sizeof(setting_overrides));

    reg_smart_sleep_v_mv = st.reg_smart_sleep_v_mv;
    reg_cell_uvp_mv = st.reg_cell_uvp_mv;
    reg_cell_uvpr_mv = st.reg_cell_uvpr_mv;
    reg_cell_ovp_mv = st.reg_cell_ovp_mv;
    reg_cell_ovpr_mv = st.reg_cell_ovpr_mv;
    reg_balance_trigger_v_mv = st.reg_balance_trigger_v_mv;
    reg_soc_100_v_mv = st.reg_soc_100_v_mv;
    reg_soc_0_v_mv = st.reg_soc_0_v_mv;
    reg_rcv_v_mv = st.reg_rcv_v_mv;
    reg_rfv_v_mv = st.reg_rfv_v_mv;
    reg_power_off_v_mv = st.reg_power_off_v_mv;
    reg_max_chg_current_ma = st.reg_max_chg_current_ma;
    reg_max_dsg_current_ma = st.reg_max_dsg_current_ma;
    reg_max_balance_current_ma = st.reg_max_balance_current_ma;
    reg_chg_otp_deci_c = st.reg_chg_otp_deci_c;
    reg_dsg_otp_deci_c = st.reg_dsg_otp_deci_c;
    reg_chg_utp_deci_c = st.reg_chg_utp_deci_c;
    reg_mos_otp_deci_c = st.reg_mos_otp_deci_c;
    reg_start_balance_v_mv = st.reg_start_balance_v_mv;
    memcpy(password, st.password, sizeof(password));
    password[sizeof(password) - 1] = '\0';

    balsim_active = false;
    balsim_has_backup = false;
    balsim_remaining_s = 0.0f;
    protection_mask = 0;
    setBalancerEnabled(bal_force_on || balancer_enabled);
    nvs_dirty = false;

    Serial.printf("[JK SIM] Loaded settings from NVS (%uS, %.1f Ah)\n",
                  (unsigned)cell_count, nominal_capacity_mah / 1000.0f);
}

void JKBMSSimulator::markSettingsDirty() {
    nvs_dirty = true;
    nvs_dirty_ms = millis();
}

void JKBMSSimulator::saveSettingsToNVS() {
    std::unique_ptr<JkNvsState> st_ptr(new (std::nothrow) JkNvsState());
    if (!st_ptr) return;
    JkNvsState& st = *st_ptr;
    memset(&st, 0, sizeof(JkNvsState));
    st.magic = JK_NVS_MAGIC;
    st.version = JK_NVS_VERSION;
    st.active_chem = active_chem;
    st.cell_count = cell_count;
    st.ntc_count = ntc_count;
    st.soc = soc;
    st.soc_override_active = soc_override_active ? 1 : 0;
    st.charge_mos_enabled = charge_mos_enabled ? 1 : 0;
    st.discharge_mos_enabled = discharge_mos_enabled ? 1 : 0;
    st.balancer_enabled = balancer_enabled ? 1 : 0;
    st.bal_force_on = bal_force_on ? 1 : 0;
    uint8_t encProto = (uint8_t)(((uint8_t)protocol_version) ^ 1) & 0x03;
    st.reserved = (uint8_t)((auto_protect_enabled ? 0 : 1) | (encProto << 1));
    st.bal_duration_s = bal_duration_s;

    const uint16_t* cells_src = balsim_has_backup ? cell_voltages_backup_mv : cell_voltages_mv;
    memcpy(st.cell_voltages_mv, cells_src, sizeof(st.cell_voltages_mv));
    st.current_ma = current_ma;
    st.mos_temp_deci_c = mos_temp_deci_c;
    memcpy(st.pack_temps_deci_c, pack_temps_deci_c, sizeof(st.pack_temps_deci_c));
    st.nominal_capacity_mah = nominal_capacity_mah;
    st.cycle_count = cycle_count;
    memcpy(st.setting_modified, setting_modified, sizeof(st.setting_modified));
    memcpy(st.setting_overrides, setting_overrides, sizeof(st.setting_overrides));

    st.reg_smart_sleep_v_mv = reg_smart_sleep_v_mv;
    st.reg_cell_uvp_mv = reg_cell_uvp_mv;
    st.reg_cell_uvpr_mv = reg_cell_uvpr_mv;
    st.reg_cell_ovp_mv = reg_cell_ovp_mv;
    st.reg_cell_ovpr_mv = reg_cell_ovpr_mv;
    st.reg_balance_trigger_v_mv = reg_balance_trigger_v_mv;
    st.reg_soc_100_v_mv = reg_soc_100_v_mv;
    st.reg_soc_0_v_mv = reg_soc_0_v_mv;
    st.reg_rcv_v_mv = reg_rcv_v_mv;
    st.reg_rfv_v_mv = reg_rfv_v_mv;
    st.reg_power_off_v_mv = reg_power_off_v_mv;
    st.reg_max_chg_current_ma = reg_max_chg_current_ma;
    st.reg_max_dsg_current_ma = reg_max_dsg_current_ma;
    st.reg_max_balance_current_ma = reg_max_balance_current_ma;
    st.reg_chg_otp_deci_c = reg_chg_otp_deci_c;
    st.reg_dsg_otp_deci_c = reg_dsg_otp_deci_c;
    st.reg_chg_utp_deci_c = reg_chg_utp_deci_c;
    st.reg_mos_otp_deci_c = reg_mos_otp_deci_c;
    st.reg_start_balance_v_mv = reg_start_balance_v_mv;
    memcpy(st.password, password, sizeof(st.password));

    Preferences prefs;
    if (prefs.begin(JK_NVS_NAMESPACE, false)) {
        prefs.putBytes(JK_NVS_KEY, &st, sizeof(st));
        prefs.end();
        nvs_dirty = false;
    }
}

void JKBMSSimulator::clearSettingsFromNVS() {
    Preferences prefs;
    if (prefs.begin(JK_NVS_NAMESPACE, false)) {
        prefs.clear();
        prefs.end();
    }
    nvs_dirty = false;
    Serial.println("[JK SIM] NVS cleared (Factory Defaults active).");
}

void JKBMSSimulator::resetToDefaults(JKChemistryPreset chemistry) {
    protocol_version = PROTOCOL_JK02_24S;
    cell_count = 16;
    ntc_count = 2;
    current_ma = 0;
    nominal_capacity_mah = 25000;
    cycle_count = 42;
    total_ah_output_mah = 1050000; // 42 cycles * 25 Ah = 1050 Ah
    mos_temp_deci_c = 200; // 20.0 C
    pack_temps_deci_c[0] = 250; // 25.0 C
    pack_temps_deci_c[1] = 300; // 30.0 C
    pack_temps_deci_c[2] = 240;
    pack_temps_deci_c[3] = 250;
    pack_temps_deci_c[4] = 260;

    charge_mos_enabled = true;
    discharge_mos_enabled = true;
    precharge_mos_enabled = false;
    heating_enabled = false;
    balancer_enabled = false;
    bal_force_on = false;
    balsim_active = false;
    balsim_has_backup = false;
    bal_duration_s = 45;
    balsim_remaining_s = 0.0f;
    bal_status_mask = 0;
    balance_current_ma = 0;
    balancer_status = 0;
    protection_mask = 0;
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    auto_protect_enabled = true;

    reg_balance_trigger_v_mv = 10;
    reg_max_chg_current_ma = 50000;
    reg_max_dsg_current_ma = 100000;
    reg_max_balance_current_ma = 1000;
    reg_chg_otp_deci_c = 550;
    reg_dsg_otp_deci_c = 650;
    reg_chg_utp_deci_c = -50;
    reg_mos_otp_deci_c = 850;
    strncpy(password, "123456", sizeof(password));

    for (int i = 0; i < 0x40; i++) {
        setting_modified[i] = false;
        setting_overrides[i] = 0;
    }

    applyChemistryPreset(chemistry);
}

void JKBMSSimulator::applyChemistryPreset(JKChemistryPreset chemistry) {
    float base_v = 3.950f;
    switch (chemistry) {
        case CHEMISTRY_NMC:
            active_chem = 0;
            base_v = 3.950f;
            reg_smart_sleep_v_mv = 3000;
            reg_cell_uvp_mv = 2900;
            reg_cell_uvpr_mv = 3100;
            reg_cell_ovp_mv = 4200;
            reg_cell_ovpr_mv = 4150;
            reg_soc_100_v_mv = 4150;
            reg_soc_0_v_mv = 3000;
            reg_rcv_v_mv = 4200;
            reg_rfv_v_mv = 4150;
            reg_power_off_v_mv = 2750;
            reg_start_balance_v_mv = 3800;
            break;
        case CHEMISTRY_LFP:
            active_chem = 1;
            base_v = 3.330f;
            reg_smart_sleep_v_mv = 2600;
            reg_cell_uvp_mv = 2500;
            reg_cell_uvpr_mv = 2700;
            reg_cell_ovp_mv = 3650;
            reg_cell_ovpr_mv = 3550;
            reg_soc_100_v_mv = 3500;
            reg_soc_0_v_mv = 2600;
            reg_rcv_v_mv = 3550;
            reg_rfv_v_mv = 3400;
            reg_power_off_v_mv = 2400;
            reg_start_balance_v_mv = 3350;
            break;
        case CHEMISTRY_LTO:
            active_chem = 2;
            base_v = 2.480f;
            reg_smart_sleep_v_mv = 1850;
            reg_cell_uvp_mv = 1800;
            reg_cell_uvpr_mv = 1950;
            reg_cell_ovp_mv = 2800;
            reg_cell_ovpr_mv = 2700;
            reg_soc_100_v_mv = 2700;
            reg_soc_0_v_mv = 1850;
            reg_rcv_v_mv = 2750;
            reg_rfv_v_mv = 2700;
            reg_power_off_v_mv = 1700;
            reg_start_balance_v_mv = 2500;
            break;
    }

    // Clear raw overrides on voltage-dependent registers so Settings frame reflects the new chemistry
    for (int idx = 0; idx <= 10; idx++) setting_modified[idx] = false;
    setting_modified[0x21] = false;

    stopBalancing();
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    uint16_t mv = (uint16_t)roundf(base_v * 1000.0f);
    for (int i = 0; i < 32; i++) cell_voltages_mv[i] = mv;
    soc = 85;
    soc_override_active = true;
    setCellDiffMv(60);
    updateCalculatedFields();
}

void JKBMSSimulator::setCellDiffMv(uint16_t diff_mv) {
    stopBalancing();
    if (cell_count == 0) return;
    float sum = 0.0f;
    for (int i = 0; i < cell_count; i++) sum += cell_voltages_mv[i];
    float avg = sum / cell_count;

    if (diff_mv == 0 || cell_count < 2) {
        uint16_t avg_mv = (uint16_t)roundf(avg);
        for (int i = 0; i < 32; i++) cell_voltages_mv[i] = avg_mv;
        updateCalculatedFields();
        return;
    }

    float v_low = avg - (diff_mv * 0.5f);
    float v_high = v_low + diff_mv;
    if (v_low < 500.0f) {
        v_low = 500.0f;
        v_high = v_low + diff_mv;
    }

    for (int i = 0; i < 32; i++) {
        if (i >= cell_count) {
            cell_voltages_mv[i] = (uint16_t)roundf(avg);
        } else if (i == 0) {
            cell_voltages_mv[i] = (uint16_t)roundf(v_low);
        } else if (i == 1) {
            cell_voltages_mv[i] = (uint16_t)roundf(v_high);
        } else {
            float frac = (float)((i * 37) % 100) / 100.0f;
            cell_voltages_mv[i] = (uint16_t)roundf(v_low + frac * diff_mv);
        }
    }
    updateCalculatedFields();
}

void JKBMSSimulator::triggerUnbalance() {
    if (cell_count < 2) return;
    float sum = 0.0f;
    for (int i = 0; i < cell_count; i++) sum += cell_voltages_mv[i];
    float avg = sum / cell_count;

    float v_min_bound = (reg_cell_uvp_mv > 1000) ? (reg_cell_uvp_mv + 50.0f) : 2000.0f;
    float v_max_bound = (reg_cell_ovp_mv > 1500) ? (reg_cell_ovp_mv - 20.0f) : 4200.0f;

    static uint8_t last_min_idx = 255;
    uint8_t min_idx = (uint8_t)(esp_random() % cell_count);
    if (min_idx == last_min_idx) min_idx = (min_idx + 3) % cell_count;
    last_min_idx = min_idx;

    for (int i = 0; i < 32; i++) {
        if (i >= cell_count) {
            cell_voltages_mv[i] = (uint16_t)roundf(avg);
        } else if (i == min_idx) {
            cell_voltages_mv[i] = (uint16_t)roundf(constrain(avg - 45.0f, v_min_bound, v_max_bound));
        } else {
            float jitter_mv = 8.0f + (float)(esp_random() % 31);
            cell_voltages_mv[i] = (uint16_t)roundf(constrain(avg + jitter_mv, v_min_bound, v_max_bound));
        }
    }
}

void JKBMSSimulator::setBalDuration(uint16_t sec) {
    if (sec < 5) sec = 5;
    if (sec > 3600) sec = 3600;
    bal_duration_s = sec;
    if (balsim_active) balsim_remaining_s = (float)bal_duration_s;
}

void JKBMSSimulator::setBalancerEnabled(bool en) {
    bal_force_on = en;
    balancer_enabled = en;
    if (!en && balsim_active) {
        stopBalancing();
    }
    if (en && !balsim_active) {
        balancer_status = (current_ma >= 0) ? 1 : 2;
        balance_current_ma = reg_max_balance_current_ma;
        bal_status_mask = (cell_count >= 32) ? 0xFFFFFFFFUL : ((1UL << cell_count) - 1UL);
    } else if (!en) {
        balancer_status = 0;
        balance_current_ma = 0;
        bal_status_mask = 0;
    }
    updateCalculatedFields();
}

void JKBMSSimulator::startBalancing(bool createDrift) {
    if (!balsim_has_backup) {
        memcpy(cell_voltages_backup_mv, cell_voltages_mv, sizeof(cell_voltages_mv));
        balsim_has_backup = true;
    }
    if (createDrift) {
        triggerUnbalance();
    }
    uint16_t min_v = 0xFFFF, max_v = 0;
    for (int i = 0; i < 32; i++) {
        bal_cell_float_mv[i] = (float)cell_voltages_mv[i];
        if (i < cell_count) {
            if (cell_voltages_mv[i] < min_v) min_v = cell_voltages_mv[i];
            if (cell_voltages_mv[i] > max_v) max_v = cell_voltages_mv[i];
        }
    }
    uint16_t trigger_mv = (reg_balance_trigger_v_mv >= 5) ? reg_balance_trigger_v_mv : 5;
    if (max_v > min_v + trigger_mv) {
        balsim_active = true;
        balsim_remaining_s = (float)bal_duration_s;
        balancer_status = 1;
        balance_current_ma = reg_max_balance_current_ma;
    } else {
        stopBalancing();
    }
    updateCalculatedFields();
}

void JKBMSSimulator::stopBalancing() {
    bool wasActive = balsim_active || balsim_has_backup;
    balsim_active = false;
    balsim_remaining_s = 0.0f;
    if (balsim_has_backup) {
        memcpy(cell_voltages_mv, cell_voltages_backup_mv, sizeof(cell_voltages_mv));
        balsim_has_backup = false;
    }
    if (bal_force_on) {
        balancer_enabled = true;
        balancer_status = (current_ma >= 0) ? 1 : 2;
        balance_current_ma = reg_max_balance_current_ma;
        bal_status_mask = (cell_count >= 32) ? 0xFFFFFFFFUL : ((1UL << cell_count) - 1UL);
    } else {
        balancer_status = 0;
        balance_current_ma = 0;
        bal_status_mask = 0;
    }
    if (wasActive) updateCalculatedFields();
}

void JKBMSSimulator::setCellVoltage(uint8_t cell_index_1_based, float volts) {
    if (cell_index_1_based >= 1 && cell_index_1_based <= 32) {
        stopBalancing();
        cell_voltages_mv[cell_index_1_based - 1] = (uint16_t)roundf(volts * 1000.0f);
        updateCalculatedFields();
    }
}

void JKBMSSimulator::setAllCellVoltages(float volts) {
    stopBalancing();
    uint16_t cur_diff_mv = 0;
    if (cell_count >= 2) {
        uint16_t min_v = 0xFFFF, max_v = 0;
        for (uint8_t i = 0; i < cell_count && i < 32; i++) {
            if (cell_voltages_mv[i] < min_v) min_v = cell_voltages_mv[i];
            if (cell_voltages_mv[i] > max_v) max_v = cell_voltages_mv[i];
        }
        if (max_v > min_v) cur_diff_mv = max_v - min_v;
    }
    uint16_t mv = (uint16_t)roundf(volts * 1000.0f);
    for (int i = 0; i < 32; i++) {
        cell_voltages_mv[i] = mv;
    }
    soc_override_active = false;
    if (cur_diff_mv > 0 && cell_count >= 2) {
        setCellDiffMv(cur_diff_mv);
    } else {
        updateCalculatedFields();
    }
}

void JKBMSSimulator::setPackCurrent(float amps) {
    current_ma = (int32_t)(amps * 1000.0f);
    updateCalculatedFields();
}

void JKBMSSimulator::setSOC(uint8_t soc_percent) {
    if (soc_percent <= 100) {
        soc = soc_percent;
        soc_override_active = true;
        updateCalculatedFields();
    }
}

void JKBMSSimulator::setMosTemp(float temp_celsius) {
    mos_temp_deci_c = (int16_t)(temp_celsius * 10.0f);
    updateCalculatedFields();
}

void JKBMSSimulator::setPackTemp(uint8_t sensor_index_1_based, float temp_celsius) {
    if (sensor_index_1_based >= 1 && sensor_index_1_based <= 5) {
        pack_temps_deci_c[sensor_index_1_based - 1] = (int16_t)(temp_celsius * 10.0f);
        updateCalculatedFields();
    }
}

void JKBMSSimulator::toggleChargeMOS(bool enable) {
    charge_mos_enabled = enable;
    updateCalculatedFields();
}

void JKBMSSimulator::toggleDischargeMOS(bool enable) {
    discharge_mos_enabled = enable;
    updateCalculatedFields();
}

void JKBMSSimulator::setProtectionFlag(uint32_t flag_bit, bool active) {
    if (active) {
        manual_protection_mask |= flag_bit;
    } else {
        manual_protection_mask &= ~flag_bit;
    }
    updateCalculatedFields();
}

void JKBMSSimulator::clearAllProtections() {
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    updateCalculatedFields();
}

void JKBMSSimulator::setAutoProtectEnabled(bool en) {
    auto_protect_enabled = en;
    if (!en) auto_protection_mask = 0;
    updateCalculatedFields();
}

void JKBMSSimulator::setPassword(const char* new_pass) {
    if (new_pass) strncpy(password, new_pass, sizeof(password));
}

float JKBMSSimulator::getCellVoltage(uint8_t cell_index_1_based) const {
    if (cell_index_1_based >= 1 && cell_index_1_based <= 32) {
        return cell_voltages_mv[cell_index_1_based - 1] / 1000.0f;
    }
    return 0.0f;
}

float JKBMSSimulator::getTotalVoltage() const {
    uint32_t total_mv = 0;
    for (uint8_t i = 0; i < cell_count; i++) {
        total_mv += cell_voltages_mv[i];
    }
    return total_mv / 1000.0f;
}

float JKBMSSimulator::getPackCurrent() const {
    return current_ma / 1000.0f;
}

uint8_t JKBMSSimulator::getSOC() const {
    return soc;
}

float JKBMSSimulator::getMosTemp() const {
    return mos_temp_deci_c / 10.0f;
}

float JKBMSSimulator::getPackTemp(uint8_t sensor_index_1_based) const {
    if (sensor_index_1_based >= 1 && sensor_index_1_based <= 5) {
        return pack_temps_deci_c[sensor_index_1_based - 1] / 10.0f;
    }
    return 0.0f;
}
