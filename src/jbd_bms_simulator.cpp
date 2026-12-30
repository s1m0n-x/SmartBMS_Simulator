#include "jbd_bms_simulator.h"
#include "jbd_ble_server.h"
#include "bms_common.h"
#include "led_indicator.h"
#include <Preferences.h>
#include <memory>
#include <new>
#include <string.h>

static constexpr uint32_t JBD_NVS_MAGIC = 0x4A424432UL; // "JBD2"
static constexpr uint16_t JBD_NVS_VERSION = 1;
static constexpr const char* JBD_NVS_NAMESPACE = "jbd_sim";
static constexpr const char* JBD_NVS_KEY = "state";

JbdBMSSimulator* g_jbdBmsSim = nullptr;

JbdBMSSimulator::JbdBMSSimulator() {
    // Basic defaults before init()
    cell_count = 16;
    ntc_count = 2;
}

void JbdBMSSimulator::applyPreset(const char* presetName) {
    bool isFactoryReset = (!presetName || strcasecmp(presetName, "default") == 0);

    if (isFactoryReset) {
        cell_count = 16;
        ntc_count = 3; // 1 MOS + 2 Pack NTCs
        for (int i = 0; i < JBD_MAX_CELLS; i++) cell_voltages[i] = 3.950f;
        for (int i = 0; i < JBD_MAX_NTC; i++) ntc_temps[i] = 24.0f + (i % 5);
        ntc_temps[0] = 20.0f; // MOS
        ntc_temps[1] = 25.0f; // NTC1
        ntc_temps[2] = 30.0f; // NTC2

        total_voltage_v = 0;
        current_a = 0;
        nominal_capacity_ah = 25.0f;
        remaining_capacity_ah = 21.25f;
        cycles = 42;
        production_date = 0x2A2A;
        bal_status = 0;
        bal_force_on = false;
        balsim_active = false;
        balsim_has_backup = false;
        bal_duration_s = 45;
        balsim_remaining_s = 0.0f;
        protection_mask = 0;
        software_version = 0x20;
        soc = 85;
        soc_override_active = true;
        active_chem = 0;
        chg_mos_enabled = true;
        dsg_mos_enabled = true;
        auto_protect_enabled = true;
        strcpy(hardware_version, "JBD-SP16xxxx-P16S-100A-B-U");
        strcpy(mfg_name, "JBD");
        strcpy(dev_model, "JBD-vBMS");
        strcpy(barcode_str, "V1.0.2");

        memset(error_counts, 0, sizeof(error_counts));

        memset(eeprom_registers, 0, sizeof(eeprom_registers));
        eeprom_registers[0x10] = 2500; // Nominal Capacity (25.00 Ah)
        eeprom_registers[0x11] = 2500; // Cycle Capacity (25.00 Ah)
        eeprom_registers[0x15] = production_date;
        eeprom_registers[0x28] = 5000;            // Charge OCP: 50.0 A (10mA units)
        eeprom_registers[0x29] = (uint16_t)-10000; // Discharge OCP: -100.0 A (10mA units)
        eeprom_registers[0x2C] = 2;
        eeprom_registers[0x2F] = cell_count;
        eeprom_registers[0x16] = 51;
        eeprom_registers[0x17] = 42; // 42 Cycles
        eeprom_registers[0x38] = 0x8303;
        eeprom_registers[0x39] = 10;
        eeprom_registers[0x3A] = (2 << 8) | 2;
        eeprom_registers[0x3B] = (2 << 8) | 2;
        eeprom_registers[0x3C] = (2 << 8) | 2;
        eeprom_registers[0x3D] = (2 << 8) | 2;
        eeprom_registers[0x3E] = (10 << 8) | 30;
        eeprom_registers[0x3F] = (10 << 8) | 30;
        // Unified Temp Limits (0.1 K): Chg OTP 55/50C, Chg UTP -5/0C, Dsg OTP 65/55C, Dsg UTP -15/-10C
        eeprom_registers[0x18] = 3281; eeprom_registers[0x19] = 3231;
        eeprom_registers[0x1A] = 2681; eeprom_registers[0x1B] = 2731;
        eeprom_registers[0x1C] = 3381; eeprom_registers[0x1D] = 3281;
        eeprom_registers[0x1E] = 2581; eeprom_registers[0x1F] = 2631;
        eeprom_registers[0x2A] = 3800;
        eeprom_registers[0x2B] = 10; // 10 mV balance precision
        eeprom_registers[0x2D] = 6;
        eeprom_registers[0x2E] = 7; // 1 MOS + 2 Pack NTCs
    }

    // Apply chemistry-specific voltages, OVP/UVP, HW OVP/UVP (0x36/0x37), and 11-point SoC curve
    if (isFactoryReset || strcasecmp(presetName, "lion") == 0 || strcasecmp(presetName, "nmc") == 0) {
        active_chem = 0;
        for (int i = 0; i < JBD_MAX_CELLS; i++) cell_voltages[i] = 3.950f;
        eeprom_registers[0x24] = 4200; eeprom_registers[0x25] = 4150;
        eeprom_registers[0x26] = 2900; eeprom_registers[0x27] = 3100;
        eeprom_registers[0x36] = 4300; eeprom_registers[0x37] = 2800;
        eeprom_registers[0x2A] = 3800;
        eeprom_registers[0x13] = 3000; eeprom_registers[0x46] = 3300; eeprom_registers[0x35] = 3400;
        eeprom_registers[0x45] = 3500; eeprom_registers[0x34] = 3580; eeprom_registers[0x44] = 3680;
        eeprom_registers[0x33] = 3750; eeprom_registers[0x43] = 3850; eeprom_registers[0x32] = 3930;
        eeprom_registers[0x42] = 4030; eeprom_registers[0x47] = 4150; eeprom_registers[0x12] = 4200;
        soc = 85; soc_override_active = true;
    } else if (strcasecmp(presetName, "lfp") == 0 || strcasecmp(presetName, "lifepo4") == 0) {
        active_chem = 1;
        for (int i = 0; i < JBD_MAX_CELLS; i++) cell_voltages[i] = 3.330f;
        eeprom_registers[0x24] = 3650; eeprom_registers[0x25] = 3550;
        eeprom_registers[0x26] = 2500; eeprom_registers[0x27] = 2700;
        eeprom_registers[0x36] = 3750; eeprom_registers[0x37] = 2300;
        eeprom_registers[0x2A] = 3350;
        eeprom_registers[0x13] = 2600; eeprom_registers[0x46] = 2950; eeprom_registers[0x35] = 3100;
        eeprom_registers[0x45] = 3180; eeprom_registers[0x34] = 3220; eeprom_registers[0x44] = 3260;
        eeprom_registers[0x33] = 3290; eeprom_registers[0x43] = 3310; eeprom_registers[0x32] = 3330;
        eeprom_registers[0x42] = 3360; eeprom_registers[0x47] = 3500; eeprom_registers[0x12] = 3600;
        soc = 85; soc_override_active = true;
    } else if (strcasecmp(presetName, "lto") == 0) {
        active_chem = 2;
        for (int i = 0; i < JBD_MAX_CELLS; i++) cell_voltages[i] = 2.480f;
        eeprom_registers[0x24] = 2800; eeprom_registers[0x25] = 2700;
        eeprom_registers[0x26] = 1800; eeprom_registers[0x27] = 1950;
        eeprom_registers[0x36] = 2900; eeprom_registers[0x37] = 1700;
        eeprom_registers[0x2A] = 2500;
        eeprom_registers[0x13] = 1850; eeprom_registers[0x46] = 2080; eeprom_registers[0x35] = 2160;
        eeprom_registers[0x45] = 2220; eeprom_registers[0x34] = 2270; eeprom_registers[0x44] = 2320;
        eeprom_registers[0x33] = 2370; eeprom_registers[0x43] = 2420; eeprom_registers[0x32] = 2470;
        eeprom_registers[0x42] = 2550; eeprom_registers[0x47] = 2700; eeprom_registers[0x12] = 2750;
        soc = 85; soc_override_active = true;
    } else {
        Serial.printf("[JBD Sim] Preset '%s' not found.\n", presetName);
        return;
    }

    stopBalancing();
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    suppress_counter_inc = true;
    setCellDiffMv(60); // Default 60 mV cell diff
    // Scale pack-level OVP/UVP (10mV units) dynamically with current cell_count
    eeprom_registers[0x20] = (uint16_t)((cell_count * (uint32_t)eeprom_registers[0x24]) / 10);
    eeprom_registers[0x21] = (uint16_t)((cell_count * (uint32_t)eeprom_registers[0x25]) / 10);
    eeprom_registers[0x22] = (uint16_t)((cell_count * (uint32_t)eeprom_registers[0x26]) / 10);
    eeprom_registers[0x23] = (uint16_t)((cell_count * (uint32_t)eeprom_registers[0x27]) / 10);
    updateCalculatedFields();
    suppress_counter_inc = false;
}

JbdBMSSimulator::~JbdBMSSimulator() {}

void JbdBMSSimulator::init() {
    suppress_counter_inc = true;
    applyPreset("default"); // Baseline defaults
    loadSettingsFromNVS();                // Overwrite with saved values if any
    updateCalculatedFields();
    suppress_counter_inc = false;
    Serial.println("[JBD] Simulator initialized");
}

void JbdBMSSimulator::loadSettingsFromNVS() {
    Preferences prefs;
    if (!prefs.begin(JBD_NVS_NAMESPACE, true)) {
        Serial.println("[JBD SIM] No NVS namespace yet. Using factory defaults.");
        return;
    }
    size_t storedLen = prefs.getBytesLength(JBD_NVS_KEY);
    if (storedLen != sizeof(JbdNvsState)) {
        prefs.end();
        Serial.println("[JBD SIM] No saved NVS state found. Using factory defaults.");
        return;
    }
    std::unique_ptr<JbdNvsState> st(new (std::nothrow) JbdNvsState());
    if (!st) {
        prefs.end();
        Serial.println("[JBD SIM] ERROR: Out of memory loading NVS state.");
        return;
    }
    size_t readLen = prefs.getBytes(JBD_NVS_KEY, st.get(), sizeof(JbdNvsState));
    prefs.end();

    if (readLen != sizeof(JbdNvsState) || st->magic != JBD_NVS_MAGIC || st->version != JBD_NVS_VERSION) {
        Serial.println("[JBD SIM] NVS state version mismatch. Using factory defaults.");
        return;
    }

    active_chem = (st->active_chem <= 2) ? st->active_chem : 0;
    cell_count = (st->cell_count >= 1 && st->cell_count <= JBD_MAX_CELLS) ? st->cell_count : 16;
    ntc_count = (st->ntc_count >= 1 && st->ntc_count <= JBD_MAX_NTC) ? st->ntc_count : 3;
    soc = (st->soc <= 100) ? st->soc : 85;
    soc_override_active = (st->soc_override_active != 0);
    chg_mos_enabled = (st->chg_mos_enabled != 0);
    dsg_mos_enabled = (st->dsg_mos_enabled != 0);
    bal_force_on = (st->bal_force_on != 0);
    auto_protect_enabled = (st->reserved == 0);
    bal_duration_s = (st->bal_duration_s >= 5 && st->bal_duration_s <= 3600) ? st->bal_duration_s : 45;
    production_date = st->production_date;
    software_version = st->software_version;
    nominal_capacity_ah = (st->nominal_capacity_ah > 0.0f) ? st->nominal_capacity_ah : 25.0f;
    remaining_capacity_ah = (st->remaining_capacity_ah >= 0.0f) ? st->remaining_capacity_ah : 21.25f;
    current_a = st->current_a;

    memcpy(cell_voltages, st->cell_voltages, sizeof(cell_voltages));
    memcpy(ntc_temps, st->ntc_temps, sizeof(ntc_temps));
    memcpy(hardware_version, st->hardware_version, sizeof(hardware_version));
    hardware_version[sizeof(hardware_version) - 1] = '\0';
    memcpy(mfg_name, st->mfg_name, sizeof(mfg_name));
    mfg_name[sizeof(mfg_name) - 1] = '\0';
    memcpy(dev_model, st->dev_model, sizeof(dev_model));
    dev_model[sizeof(dev_model) - 1] = '\0';
    memcpy(barcode_str, st->barcode_str, sizeof(barcode_str));
    barcode_str[sizeof(barcode_str) - 1] = '\0';
    memcpy(error_counts, st->error_counts, sizeof(error_counts));
    memcpy(eeprom_registers, st->eeprom_registers, sizeof(eeprom_registers));

    balsim_active = false;
    balsim_has_backup = false;
    balsim_remaining_s = 0.0f;
    bal_status = bal_force_on ? ((cell_count >= 32) ? 0xFFFFFFFFU : ((1U << cell_count) - 1U)) : 0;
    protection_mask = 0;
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    nvs_dirty = false;

    Serial.printf("[JBD SIM] Loaded settings from NVS (%uS, %.1f Ah, HW OVP=%u mV, HW UVP=%u mV)\n",
                  (unsigned)cell_count, nominal_capacity_ah,
                  (unsigned)eeprom_registers[0x36], (unsigned)eeprom_registers[0x37]);
}

void JbdBMSSimulator::markSettingsDirty() {
    nvs_dirty = true;
    nvs_dirty_ms = millis();
}

void JbdBMSSimulator::saveSettingsToNVS() {
    std::unique_ptr<JbdNvsState> st(new (std::nothrow) JbdNvsState());
    if (!st) {
        Serial.println("[JBD SIM] ERROR: Out of memory saving NVS state!");
        return;
    }
    memset(st.get(), 0, sizeof(JbdNvsState));
    st->magic = JBD_NVS_MAGIC;
    st->version = JBD_NVS_VERSION;
    st->active_chem = active_chem;
    st->cell_count = cell_count;
    st->ntc_count = ntc_count;
    st->soc = soc;
    st->soc_override_active = soc_override_active ? 1 : 0;
    st->chg_mos_enabled = chg_mos_enabled ? 1 : 0;
    st->dsg_mos_enabled = dsg_mos_enabled ? 1 : 0;
    st->bal_force_on = bal_force_on ? 1 : 0;
    st->reserved = auto_protect_enabled ? 0 : 1;
    st->bal_duration_s = bal_duration_s;
    st->production_date = production_date;
    st->software_version = software_version;
    st->nominal_capacity_ah = nominal_capacity_ah;
    st->remaining_capacity_ah = remaining_capacity_ah;
    st->current_a = current_a;

    // Persist stable baseline voltages if balancing drift animation is currently active
    const float* cells_src = balsim_has_backup ? cell_voltages_backup : cell_voltages;
    memcpy(st->cell_voltages, cells_src, sizeof(st->cell_voltages));
    memcpy(st->ntc_temps, ntc_temps, sizeof(st->ntc_temps));
    memcpy(st->hardware_version, hardware_version, sizeof(st->hardware_version));
    memcpy(st->mfg_name, mfg_name, sizeof(st->mfg_name));
    memcpy(st->dev_model, dev_model, sizeof(st->dev_model));
    memcpy(st->barcode_str, barcode_str, sizeof(st->barcode_str));
    memcpy(st->error_counts, error_counts, sizeof(st->error_counts));
    memcpy(st->eeprom_registers, eeprom_registers, sizeof(st->eeprom_registers));

    Preferences prefs;
    if (prefs.begin(JBD_NVS_NAMESPACE, false)) {
        prefs.putBytes(JBD_NVS_KEY, st.get(), sizeof(JbdNvsState));
        prefs.end();
        nvs_dirty = false;
    } else {
        Serial.println("[JBD SIM] ERROR: Failed to open NVS for saving!");
    }
}

void JbdBMSSimulator::clearSettingsFromNVS() {
    Preferences prefs;
    if (prefs.begin(JBD_NVS_NAMESPACE, false)) {
        prefs.clear();
        prefs.end();
    }
    nvs_dirty = false;
    Serial.println("[JBD SIM] NVS cleared (Factory Defaults active).");
}

void JbdBMSSimulator::setAllCellVoltages(float volts) {
    stopBalancing();
    uint16_t cur_diff_mv = 0;
    if (cell_count >= 2) {
        float min_v = 100.0f, max_v = 0.0f;
        for (int i = 0; i < cell_count; i++) {
            if (cell_voltages[i] < min_v) min_v = cell_voltages[i];
            if (cell_voltages[i] > max_v) max_v = cell_voltages[i];
        }
        if (max_v > min_v) cur_diff_mv = (uint16_t)roundf((max_v - min_v) * 1000.0f);
    }
    for (int i = 0; i < JBD_MAX_CELLS; i++) cell_voltages[i] = volts;
    soc_override_active = false;
    if (cur_diff_mv > 0 && cell_count >= 2) {
        setCellDiffMv(cur_diff_mv);
    } else {
        updateCalculatedFields();
    }
}

void JbdBMSSimulator::setManualProtectionBit(uint8_t bit_idx, bool active) {
    if (bit_idx >= 16) return;
    if (active) manual_protection_mask |= (1U << bit_idx);
    else manual_protection_mask &= ~(1U << bit_idx);
    updateCalculatedFields();
}

void JbdBMSSimulator::clearManualProtections() {
    manual_protection_mask = 0;
    auto_protection_mask = 0;
    updateCalculatedFields();
}

void JbdBMSSimulator::setAutoProtectEnabled(bool en) {
    auto_protect_enabled = en;
    if (!en) auto_protection_mask = 0;
    suppress_counter_inc = true;
    updateCalculatedFields();
    suppress_counter_inc = false;
}

bool JbdBMSSimulator::isChgMosActive() const {
    static constexpr uint16_t CHG_FAULT_MASK =
        (1U << 0) | (1U << 2) | (1U << 4) | (1U << 5) | (1U << 8) | (1U << 10) | (1U << 11);
    return chg_mos_enabled && ((protection_mask & CHG_FAULT_MASK) == 0);
}

bool JbdBMSSimulator::isDsgMosActive() const {
    static constexpr uint16_t DSG_FAULT_MASK =
        (1U << 1) | (1U << 3) | (1U << 6) | (1U << 7) | (1U << 9) | (1U << 10) | (1U << 11);
    return dsg_mos_enabled && ((protection_mask & DSG_FAULT_MASK) == 0);
}

void JbdBMSSimulator::setCellDiffMv(uint16_t diff_mv) {
    stopBalancing();
    if (cell_count == 0) return;
    float sum = 0.0f;
    for (int i = 0; i < cell_count; i++) sum += cell_voltages[i];
    float avg = sum / cell_count;

    if (diff_mv == 0 || cell_count < 2) {
        for (int i = 0; i < JBD_MAX_CELLS; i++) cell_voltages[i] = avg;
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

    for (int i = 0; i < JBD_MAX_CELLS; i++) {
        if (i >= cell_count) {
            cell_voltages[i] = avg;
        } else if (i == 0) {
            cell_voltages[i] = v_low;
        } else if (i == 1) {
            cell_voltages[i] = v_high;
        } else {
            // Deterministic realistic distribution strictly within [v_low, v_high]
            float frac = (float)((i * 37) % 100) / 100.0f;
            cell_voltages[i] = v_low + frac * diff_v;
        }
    }
    updateCalculatedFields();
}

void JbdBMSSimulator::triggerUnbalance() {
    if (cell_count < 2) return;
    float avg = 3.950f;
    float sum = 0.0f;
    for (int i = 0; i < cell_count; i++) sum += cell_voltages[i];
    avg = sum / cell_count;

    float v_min_bound = (eeprom_registers[0x26] > 1000) ? (eeprom_registers[0x26] / 1000.0f + 0.05f) : 2.0f;
    float v_max_bound = (eeprom_registers[0x24] > 1500) ? (eeprom_registers[0x24] / 1000.0f - 0.02f) : 4.2f;

    // Pick a different low cell on each trigger (never stuck on Block 1)
    static uint8_t last_min_idx = 255;
    uint8_t min_idx = (uint8_t)(esp_random() % cell_count);
    if (min_idx == last_min_idx) min_idx = (min_idx + 3) % cell_count;
    last_min_idx = min_idx;

    // Spread staggered voltages (+8..+38 mV above avg, low cell -45 mV) across ALL blocks
    // so >4 cells compete at the top and both [B] and the Max block highlight rotate across the pack
    for (int i = 0; i < JBD_MAX_CELLS; i++) {
        if (i >= cell_count) {
            cell_voltages[i] = avg;
        } else if (i == min_idx) {
            cell_voltages[i] = constrain(avg - 0.045f, v_min_bound, v_max_bound);
        } else {
            float jitter_mv = 8.0f + (float)((esp_random() % 31)); // +8 .. +38 mV
            cell_voltages[i] = constrain(avg + (jitter_mv / 1000.0f), v_min_bound, v_max_bound);
        }
    }
}

void JbdBMSSimulator::setBalDuration(uint16_t sec) {
    if (sec < 5) sec = 5;
    if (sec > 3600) sec = 3600;
    bal_duration_s = sec;
    if (balsim_active) {
        balsim_remaining_s = (float)bal_duration_s;
    }
}

void JbdBMSSimulator::setBalancerEnabled(bool en) {
    bal_force_on = en;
    if (!en && balsim_active) {
        stopBalancing();
    }
    if (en && !balsim_active) {
        bal_status = (cell_count >= 32) ? 0xFFFFFFFFU : ((1U << cell_count) - 1U);
    } else if (!en) {
        bal_status = 0;
    }
    updateCalculatedFields();
}

void JbdBMSSimulator::startBalancing(bool createDrift) {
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
    float accuracy_v = (eeprom_registers[0x2B] > 0) ? (eeprom_registers[0x2B] / 1000.0f) : 0.005f;
    if ((max_v - min_v) > accuracy_v) {
        balsim_active = true;
        balsim_remaining_s = (float)bal_duration_s;
    } else {
        stopBalancing();
    }
    updateCalculatedFields();
}

void JbdBMSSimulator::stopBalancing() {
    bool wasActive = balsim_active || balsim_has_backup;
    balsim_active = false;
    balsim_remaining_s = 0.0f;
    bal_status = bal_force_on ? ((cell_count >= 32) ? 0xFFFFFFFFU : ((1U << cell_count) - 1U)) : 0;
    if (balsim_has_backup) {
        memcpy(cell_voltages, cell_voltages_backup, sizeof(cell_voltages));
        balsim_has_backup = false;
    }
    if (wasActive) updateCalculatedFields();
}

void JbdBMSSimulator::update(uint32_t delta_ms) {
    if (delta_ms > 200) delta_ms = 200; // Prevent massive jumps from blocking calls
    if (balsim_active) {
        float accuracy_v = eeprom_registers[0x2B] / 1000.0f; // Balancer Diff config
        if (accuracy_v <= 0.0f) accuracy_v = 0.005f;
        
        float min_v = 10.0f;
        float max_v = 0.0f;
        for (int i = 0; i < cell_count; i++) {
            if (cell_voltages[i] < min_v) min_v = cell_voltages[i];
            if (cell_voltages[i] > max_v) max_v = cell_voltages[i];
        }
        
        bool all_balanced = ((max_v - min_v) <= accuracy_v);
        float dt = delta_ms / 1000.0f;
        
        if (all_balanced || balsim_remaining_s <= dt) {
            balsim_active = false;
            balsim_remaining_s = 0.0f;
            bal_status = bal_force_on ? ((cell_count >= 32) ? 0xFFFFFFFFU : ((1U << cell_count) - 1U)) : 0;
            if (balsim_has_backup) {
                memcpy(cell_voltages, cell_voltages_backup, sizeof(cell_voltages));
                balsim_has_backup = false;
            }
            Serial.println("[JBD SIM] Balancing completed. Previous cell values restored.");
        } else {
            int balance_candidates[JBD_MAX_CELLS];
            int candidate_count = 0;
            float excess_sum = 0.0f;
            
            for (int i = 0; i < cell_count; i++) {
                if (cell_voltages[i] > min_v + accuracy_v) {
                    balance_candidates[candidate_count++] = i;
                    excess_sum += (cell_voltages[i] - (min_v + accuracy_v));
                }
            }
            
            // Sort candidates by voltage descending
            for (int i = 0; i < candidate_count; i++) {
                for (int j = i + 1; j < candidate_count; j++) {
                    if (cell_voltages[balance_candidates[j]] > cell_voltages[balance_candidates[i]]) {
                        int temp = balance_candidates[i];
                        balance_candidates[i] = balance_candidates[j];
                        balance_candidates[j] = temp;
                    }
                }
            }
            
            // Max 4 cells balancing simultaneously; scale discharge rate so full pack finishes in balsim_remaining_s
            int max_balance = (candidate_count > 4) ? 4 : candidate_count;
            float step_per_cell = 0.0f;
            if (max_balance > 0 && balsim_remaining_s > 0.05f) {
                float by_sum = (excess_sum * (dt / balsim_remaining_s)) / (float)max_balance;
                float by_max = ((max_v - (min_v + accuracy_v)) * (dt / balsim_remaining_s));
                step_per_cell = (by_sum > by_max) ? by_sum : by_max;
            }
            balsim_remaining_s -= dt;
            
            bal_status = 0;
            for (int i = 0; i < max_balance; i++) {
                int cell_idx = balance_candidates[i];
                cell_voltages[cell_idx] -= step_per_cell;
                if (cell_voltages[cell_idx] < min_v + accuracy_v) cell_voltages[cell_idx] = min_v + accuracy_v;
                bal_status |= (1U << cell_idx);
            }
        }
    } else if (bal_force_on) {
        bal_status = (cell_count >= 32) ? 0xFFFFFFFFU : ((1U << cell_count) - 1U);
    } else {
        bal_status = 0;
    }
    
    updateCalculatedFields();

    if (nvs_dirty && (millis() - nvs_dirty_ms >= 400)) {
        saveSettingsToNVS();
    }

    if (protection_mask != 0) {
        statusLed.setState(LED_STATE_ALARM);
    } else {
        if (jbdBleServer.authState >= JbdAuthState::APP_KEY_RECEIVED) {
            statusLed.setState(LED_STATE_CONNECTED);
        } else {
            statusLed.setState(LED_STATE_ADV);
        }
    }
}

void JbdBMSSimulator::updateCalculatedFields() {
    // Dynamically sync cell_count from EEPROM
    if (eeprom_registers[0x2F] > 0 && eeprom_registers[0x2F] <= JBD_MAX_CELLS) {
        cell_count = eeprom_registers[0x2F];
    }
    
    // Dynamically calculate ntc_count (TOTAL active sensors = 1 MOS + external Pack NTCs) from EEPROM 0x2E Bitmask
    uint16_t temp_mask = eeprom_registers[0x2E] & 0x01FF;
    int count = 0;
    for (int i = 0; i < JBD_MAX_NTC; i++) {
        if (temp_mask & (1U << i)) count++;
    }
    if (count < 1) count = 1; // Always keep at least MOS temp sensor active
    ntc_count = count;

    // Sync cycles from EEPROM
    cycles = eeprom_registers[0x17];

    float sum = 0;
    for(int i = 0; i < cell_count; i++) sum += cell_voltages[i];
    total_voltage_v = sum;
    
    // Dynamic SOC Calculation using EEPROM voltage curve (only when not locked by explicit preset/slider SoC)
    if (!soc_override_active) {
        float avg_cell_mv = (cell_count > 0) ? (sum / cell_count) * 1000.0f : 0;
        
        uint16_t soc_curve[11];
        soc_curve[0] = eeprom_registers[0x13]; // 0% (EndOfVoltage)
        soc_curve[1] = eeprom_registers[0x46]; // 10%
        soc_curve[2] = eeprom_registers[0x35]; // 20%
        soc_curve[3] = eeprom_registers[0x45]; // 30%
        soc_curve[4] = eeprom_registers[0x34]; // 40%
        soc_curve[5] = eeprom_registers[0x44]; // 50%
        soc_curve[6] = eeprom_registers[0x33]; // 60%
        soc_curve[7] = eeprom_registers[0x43]; // 70%
        soc_curve[8] = eeprom_registers[0x32]; // 80%
        soc_curve[9] = eeprom_registers[0x42]; // 90%
        soc_curve[10] = eeprom_registers[0x47]; // 100%
        
        if (avg_cell_mv <= soc_curve[0]) {
            soc = 0;
        } else if (avg_cell_mv >= soc_curve[10]) {
            soc = 100;
        } else {
            for (int i = 0; i < 10; i++) {
                if (avg_cell_mv >= soc_curve[i] && avg_cell_mv <= soc_curve[i+1]) {
                    float range = (float)(soc_curve[i+1] - soc_curve[i]);
                    if (range > 0) {
                        float fraction = (avg_cell_mv - soc_curve[i]) / range;
                        soc = (uint8_t)roundf(i * 10 + (fraction * 10.0f));
                    } else {
                        soc = i * 10;
                    }
                    break;
                }
            }
        }
    }
    
    if (nominal_capacity_ah > 0) {
        remaining_capacity_ah = (soc / 100.0f) * nominal_capacity_ah;
    }
    
    // Real-time threshold protection comparator against EEPROM / NVS settings
    extern bool jbd_alarm_test_mode;
    if (!jbd_alarm_test_mode) {
        int32_t min_cell_mv = 99999, max_cell_mv = 0;
        for (int i = 0; i < cell_count; i++) {
            int32_t mv = (int32_t)roundf(cell_voltages[i] * 1000.0f);
            if (mv < min_cell_mv) min_cell_mv = mv;
            if (mv > max_cell_mv) max_cell_mv = mv;
        }
        if (cell_count == 0) { min_cell_mv = 0; max_cell_mv = 0; }
        int32_t pack_10mv = (int32_t)roundf(total_voltage_v * 100.0f);

        int32_t min_temp_01k = 99999, max_temp_01k = 0;
        for (int i = 0; i < ntc_count; i++) {
            int32_t tk = (int32_t)roundf((ntc_temps[i] + 273.15f) * 10.0f);
            if (tk < min_temp_01k) min_temp_01k = tk;
            if (tk > max_temp_01k) max_temp_01k = tk;
        }

        uint16_t prev_auto = auto_protection_mask;
        uint16_t next_auto = 0;

        if (auto_protect_enabled) {
            int32_t covp_t = eeprom_registers[0x24], covp_r = eeprom_registers[0x25];
            if (eeprom_registers[0x36] >= 1500 && (covp_t == 0 || eeprom_registers[0x36] < covp_t)) {
                covp_t = eeprom_registers[0x36];
            }
            int32_t cuvp_t = eeprom_registers[0x26], cuvp_r = eeprom_registers[0x27];
            if (eeprom_registers[0x37] >= 800 && (cuvp_t == 0 || eeprom_registers[0x37] > cuvp_t)) {
                cuvp_t = eeprom_registers[0x37];
            }

            if (bms_hyst_hi((prev_auto & (1U << 0)) != 0, max_cell_mv, covp_t, covp_r)) next_auto |= (1U << 0);
            if (bms_hyst_lo((prev_auto & (1U << 1)) != 0, min_cell_mv, cuvp_t, cuvp_r)) next_auto |= (1U << 1);
            if (bms_hyst_hi((prev_auto & (1U << 2)) != 0, pack_10mv, eeprom_registers[0x20], eeprom_registers[0x21])) next_auto |= (1U << 2);
            if (bms_hyst_lo((prev_auto & (1U << 3)) != 0, pack_10mv, eeprom_registers[0x22], eeprom_registers[0x23])) next_auto |= (1U << 3);

            if (current_a >= -0.05f) {
                if (bms_hyst_hi((prev_auto & (1U << 4)) != 0, max_temp_01k, eeprom_registers[0x18], eeprom_registers[0x19])) next_auto |= (1U << 4);
                if (bms_hyst_lo((prev_auto & (1U << 5)) != 0, min_temp_01k, eeprom_registers[0x1A], eeprom_registers[0x1B])) next_auto |= (1U << 5);
            }
            if (current_a <= 0.05f) {
                if (bms_hyst_hi((prev_auto & (1U << 6)) != 0, max_temp_01k, eeprom_registers[0x1C], eeprom_registers[0x1D])) next_auto |= (1U << 6);
                if (bms_hyst_lo((prev_auto & (1U << 7)) != 0, min_temp_01k, eeprom_registers[0x1E], eeprom_registers[0x1F])) next_auto |= (1U << 7);
            }

            int32_t curr_10ma = (int32_t)roundf(current_a * 100.0f);
            int32_t chg_ocp = abs((int16_t)eeprom_registers[0x28]);
            int32_t dsg_ocp = abs((int16_t)eeprom_registers[0x29]);
            if (chg_ocp > 0 && bms_hyst_hi((prev_auto & (1U << 8)) != 0, curr_10ma, chg_ocp, (chg_ocp * 95) / 100)) {
                next_auto |= (1U << 8);
            }
            if (dsg_ocp > 0 && bms_hyst_hi((prev_auto & (1U << 9)) != 0, -curr_10ma, dsg_ocp, (dsg_ocp * 95) / 100)) {
                next_auto |= (1U << 9);
            }
        }

        if (!chg_mos_enabled || !dsg_mos_enabled) {
            next_auto |= 0x1000U; // Bit 12: MOS SoftwareLock
        }

        uint16_t rising = (uint16_t)(next_auto & ~prev_auto);
        if (auto_protect_enabled && rising && !suppress_counter_inc) {
            // Map JBD protection bits -> error_counts[0..10]
            static const uint8_t bit_to_cnt[11] = {10, 8, 9, 0, 1, 4, 5, 6, 7, 2, 3};
            for (int k = 0; k < 11; k++) {
                if ((rising & (1U << bit_to_cnt[k])) && error_counts[k] < 65535) {
                    error_counts[k]++;
                }
            }
        }

        auto_protection_mask = next_auto;
        protection_mask = manual_protection_mask | auto_protection_mask;
    }
}

uint16_t JbdBMSSimulator::calculateChecksum(const uint8_t* data, size_t len) {
    uint16_t checksum = 0;
    for (size_t i = 0; i < len; i++) {
        checksum += data[i];
    }
    return (0x10000 - checksum) & 0xFFFF;
}

size_t JbdBMSSimulator::buildResponse(uint8_t action, uint8_t reg_status, const uint8_t* payload, size_t payload_len, uint8_t* out_buffer) {
    out_buffer[0] = 0xDD;
    out_buffer[1] = action; // Usually Reg-ID for response
    out_buffer[2] = reg_status; // 0x00 for Success
    out_buffer[3] = payload_len & 0xFF;
    
    if (payload_len > 0 && payload != nullptr && payload != &out_buffer[4]) {
        memcpy(&out_buffer[4], payload, payload_len);
    }
    
    // Checksum starts from byte 2 up to payload end
    uint16_t chk = calculateChecksum(&out_buffer[2], payload_len + 2);
    
    out_buffer[4 + payload_len] = (chk >> 8) & 0xFF;
    out_buffer[5 + payload_len] = chk & 0xFF;
    out_buffer[6 + payload_len] = 0x77;
    
    return payload_len + 7;
}

size_t JbdBMSSimulator::handleReadRequest(uint8_t reg, uint8_t* out_buffer) {
    // Write directly into out_buffer[4..] to save 256 B NimBLE stack and avoid memcpy
    uint8_t* payload = &out_buffer[4];
    size_t len = 0;
    
    if (reg == 0x03) { // Hardware Info
        // 0..1: Total Voltage (0.01V)
        uint16_t v_tot = (uint16_t)(total_voltage_v * 100.0f);
        payload[0] = v_tot >> 8; payload[1] = v_tot & 0xFF;
        
        // 2..3: Current (0.01A)
        int16_t curr = (int16_t)(current_a * 100.0f);
        payload[2] = curr >> 8; payload[3] = curr & 0xFF;
        
        // 4..5: Remaining Cap (0.01Ah)
        uint16_t rem_c = (uint16_t)(remaining_capacity_ah * 100.0f);
        payload[4] = rem_c >> 8; payload[5] = rem_c & 0xFF;
        
        // 6..7: Nominal Cap (0.01Ah)
        uint16_t nom_c = (uint16_t)(nominal_capacity_ah * 100.0f);
        payload[6] = nom_c >> 8; payload[7] = nom_c & 0xFF;
        
        // 8..9: Cycles
        payload[8] = cycles >> 8; payload[9] = cycles & 0xFF;
        
        // 10..11: Prod Date
        payload[10] = production_date >> 8; payload[11] = production_date & 0xFF;
        
        // 12..15: Balancer Status Bitmask
        // Byte 13 (Cells 1-8), Byte 12 (Cells 9-16), Byte 15 (Cells 17-24), Byte 14 (Cells 25-32)
        payload[13] = bal_status & 0xFF;
        payload[12] = (bal_status >> 8) & 0xFF;
        payload[15] = (bal_status >> 16) & 0xFF;
        payload[14] = (bal_status >> 24) & 0xFF;
        
        // 16..17: Protection Mask
        payload[16] = protection_mask >> 8; payload[17] = protection_mask & 0xFF;
        
        // 18: Software version
        payload[18] = software_version;
        
        // 19: SOC
        payload[19] = soc;
        
        // 20: MOSFET Status (reflects automatic protection cutoff + manual switch)
        uint8_t mos_status = 0;
        if (isChgMosActive()) mos_status |= 0x01;
        if (isDsgMosActive()) mos_status |= 0x02;
        payload[20] = mos_status;
        
        // 21: Cell Count
        payload[21] = cell_count;
        
        // 22: Total NTC Sensor Count T (1 internal MOS + external Pack NTCs)
        uint8_t total_ntc = (ntc_count > JBD_MAX_NTC) ? JBD_MAX_NTC : ntc_count;
        payload[22] = total_ntc;
        
        // 23..23+2T-1: Exactly T temperatures (ntc_temps[0]=MOS, ntc_temps[1..T-1]=Pack NTCs)
        len = 23;
        for (int i = 0; i < total_ntc; i++) {
            uint16_t t = (uint16_t)((ntc_temps[i] * 10.0f) + 2731.0f);
            payload[len++] = t >> 8;
            payload[len++] = t & 0xFF;
        }
        
    } else if (reg == 0x04) { // Cell Voltages
        len = 0;
        for (int i = 0; i < cell_count; i++) {
            uint16_t cv = (uint16_t)(cell_voltages[i] * 1000.0f); // 1mV precision
            payload[len++] = cv >> 8;
            payload[len++] = cv & 0xFF;
        }
    } else if (reg == 0x05) { // Hardware Version String
        len = strlen(hardware_version);
        memcpy(payload, hardware_version, len);
    } else if (reg == 0xAA) { // Error counts
        len = 0;
        for (int i = 0; i < 11; i++) {
            payload[len++] = error_counts[i] >> 8;
            payload[len++] = error_counts[i] & 0xFF;
        }
    } else if (reg == 0x15) { // Production Date (16-bit encoded)
        payload[0] = production_date >> 8;
        payload[1] = production_date & 0xFF;
        len = 2;
    } else if (reg == 0xA0) { // Manufacturer Name
        len = strlen(mfg_name);
        memcpy(payload, mfg_name, len);
    } else if (reg == 0xA1) { // Device Model
        len = strlen(dev_model);
        memcpy(payload, dev_model, len);
    } else if (reg == 0xA2) { // Barcode
        len = strlen(barcode_str);
        memcpy(payload, barcode_str, len);
    } else if (reg == 0x10) { // Nominal Capacity (10mAh units)
        uint16_t cap = (uint16_t)(nominal_capacity_ah * 100);
        payload[0] = cap >> 8;
        payload[1] = cap & 0xFF;
        len = 2;
    } else if (reg == 0x11) { // Cycle Capacity (10mAh units)
        uint16_t cap = eeprom_registers[0x11];
        payload[0] = cap >> 8;
        payload[1] = cap & 0xFF;
        len = 2;
    } else if (reg == 0x2F) { // Cell Number / Config
        payload[0] = 0x00;
        payload[1] = cell_count;
        len = 2;
    } else if (reg >= 0x10) { 
        payload[0] = eeprom_registers[reg] >> 8;
        payload[1] = eeprom_registers[reg] & 0xFF;
        len = 2;
    } else {
        // Unknown register
        return buildResponse(reg, 0x80, nullptr, 0, out_buffer); // 0x80 Error
    }
    
    return buildResponse(reg, 0x00, payload, len, out_buffer);
}

size_t JbdBMSSimulator::handleWriteRequest(uint8_t reg, const uint8_t* payload, size_t len, uint8_t* out_buffer) {
    if (reg == 0x00) { // Enter Factory Mode (0x56 0x78)
        // Acknowledge factory mode entry
    } else if (reg == 0x01) { // Exit Factory Mode (0x28 0x28 = Save EEPROM, 0x00 0x00 = Exit)
        if (len >= 2 && payload[0] == 0x28 && payload[1] == 0x28) {
            saveSettingsToNVS();
            Serial.println("[JBD] EEPROM Saved to NVS (0x2828)");
        } else if (nvs_dirty) {
            saveSettingsToNVS();
        }
    } else if (reg == 0xE1) { // MOSFET Control
        if (len >= 2) {
            uint16_t mask = (payload[0] << 8) | payload[1];
            // 0 means ON, 1 means OFF in this command (inverted)
            // Bit 0 = Charge, Bit 1 = Discharge
            chg_mos_enabled = ((mask & 0x01) == 0);
            dsg_mos_enabled = ((mask & 0x02) == 0);
            updateCalculatedFields(); // Update MOS_SoftwareLock in protection_mask
            markSettingsDirty();
            Serial.printf("[JBD] MOSFET Set: CHG=%d, DSG=%d\n", chg_mos_enabled, dsg_mos_enabled);
        }
    } else if (reg == 0xE0) { // Set Capacity
        if (len >= 2) {
            uint16_t rem = (payload[0] << 8) | payload[1];
            remaining_capacity_ah = rem / 100.0f;
            updateCalculatedFields();
            markSettingsDirty();
        }
    } else if (reg == 0x10) { // Nominal Capacity
        if (len >= 2) {
            uint16_t val = (payload[0] << 8) | payload[1];
            eeprom_registers[0x10] = val;
            nominal_capacity_ah = val / 100.0f;
            updateCalculatedFields();
            markSettingsDirty();
            Serial.printf("[JBD] Config: Nominal Capacity changed to %.2f Ah\n", nominal_capacity_ah);
        }
    } else if (reg == 0x11) { // Cycle Capacity
        if (len >= 2) {
            uint16_t val = (payload[0] << 8) | payload[1];
            eeprom_registers[0x11] = val;
            markSettingsDirty();
            Serial.printf("[JBD] Config: Cycle Capacity changed to %.2f Ah\n", val / 100.0f);
        }
    } else if (reg == 0x15) { // Production Date
        if (len >= 2) {
            production_date = (payload[0] << 8) | payload[1];
            eeprom_registers[0x15] = production_date;
            markSettingsDirty();
            Serial.printf("[JBD] Config: Production Date changed to 0x%04X\n", production_date);
        }
    } else if (reg == 0xA0 || reg == 0xA1 || reg == 0xA2 || reg == 0x05) {
        // JBD string write (either [sublen][ascii...] or raw ascii)
        char* dst = (reg == 0xA0) ? mfg_name : (reg == 0xA1) ? dev_model : (reg == 0xA2) ? barcode_str : hardware_version;
        size_t start = (len > 1 && payload[0] == (len - 1)) ? 1 : 0;
        size_t slen = len - start;
        if (slen >= 31) slen = 31;
        memcpy(dst, &payload[start], slen);
        dst[slen] = '\0';
        markSettingsDirty();
        Serial.printf("[JBD] Config: String Reg 0x%02X changed to '%s'\n", reg, dst);
    } else if (reg == 0x2F) { // Cell Count
        if (len >= 2) {
            uint16_t val = (payload[0] << 8) | payload[1];
            if (val > 0 && val <= 32) {
                eeprom_registers[0x2F] = val;
                updateCalculatedFields();
                for (int i = 0; i < cell_count; i++) {
                    if (cell_voltages[i] < 1.0f) cell_voltages[i] = 4.00f;
                }
                markSettingsDirty();
                Serial.printf("[JBD] Config: Cell Count changed to %d\n", cell_count);
            }
        }
    } else if (reg == 0x5A) {
        if (len >= 2) {
            eeprom_registers[reg] = (payload[0] << 8) | payload[1];
            Serial.printf("[JBD SIM] Client wrote EEPROM 0x%02X -> 0x%04X\n", reg, eeprom_registers[reg]);
            markSettingsDirty();
        }
    } else if (reg == 0xAA) { // Clear or write Error Counts (11 x uint16_t BE)
        if (len >= 22) {
            for (int i = 0; i < 11; i++) {
                error_counts[i] = (payload[i * 2] << 8) | payload[i * 2 + 1];
            }
        } else {
            memset(error_counts, 0, sizeof(error_counts));
        }
        markSettingsDirty();
        Serial.println("[JBD] Error counters updated via BLE (0xAA)");
    } else if (reg == 0xE2) { // Balancer Control
        if (len >= 2) {
            uint16_t val = (payload[0] << 8) | payload[1];
            setBalancerEnabled(val != 0);
            markSettingsDirty();
            Serial.printf("[JBD] Balancer Status set via BLE: %s\n", bal_force_on ? "ON" : "OFF");
        }
    } else if (reg >= 0x10) {
        if (len >= 2) {
            eeprom_registers[reg] = (payload[0] << 8) | payload[1];
            updateCalculatedFields(); // Sync dynamically calculated variables like ntc_count
            Serial.printf("[JBD] Config: Reg 0x%02X changed to %d\n", reg, eeprom_registers[reg]);
            markSettingsDirty();
        }
    } else if (reg == 0x0A) {
        if (len >= 2 && payload[0] == 0x01 && payload[1] == 0x00) {
            remaining_capacity_ah = nominal_capacity_ah;
            updateCalculatedFields();
            markSettingsDirty();
            Serial.println("[JBD] SOC Reset to 100%");
        } else if (len >= 2 && payload[0] == 0x04 && payload[1] == 0x00) {
            protection_mask = 0;
            Serial.println("[JBD] Alarms Cleared");
        }
    }
    
    // For writes, JBD usually replies with an empty payload success
    return buildResponse(reg, 0x00, nullptr, 0, out_buffer);
}
