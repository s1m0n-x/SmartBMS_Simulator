#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>
#include "led_indicator.h"

// Max supported by ANT
#define ANT_MAX_CELLS 32
#define ANT_MAX_NTC 6

class AntBMSSimulator {
public:
    AntBMSSimulator();
    ~AntBMSSimulator();

    void init();
    void update(uint32_t delta_ms);

    // Process incoming BLE request (Modern Protocol 0x7E 0xA1)
    // Returns the length of the response frame, or 0 if ignored/invalid
    size_t processBleRequest(const uint8_t* req_buf, size_t req_len, uint8_t* resp_buf, size_t max_resp_len);

    // NVS Persistence
    void loadSettingsFromNVS();
    void saveSettingsToNVS();
    void markSettingsDirty();
    void clearSettingsFromNVS();
    void applyPreset(const char* preset_name);

    // Simulator State Modifiers (for CLI)
    void resetAuth();
    void setCellVoltage(uint8_t cell_index_1_based, float volts);
    void setAllCellVoltages(float volts);
    void setCellDiffMv(uint16_t diff_mv);
    void setPackCurrent(float amps);
    void setSOC(uint8_t soc_percent);
    void setCapacityAh(float ah);
    float getCapacityAh() const;
    void setCycles(uint16_t cyc);
    uint16_t getCycles() const { return history_counts[14]; }
    void setPackTemp(uint8_t sensor_index_1_based, float temp_celsius);
    
    void setBatteryStatusOverride(uint8_t status);
    void setChgMosStatus(uint8_t status);
    void setDsgMosStatus(uint8_t status);
    void setBalancingStatus(uint8_t status);
    
    void setBalancerEnabled(bool en);
    void startBalancing(bool createDrift);
    void stopBalancing();
    void setBalDuration(uint16_t sec);
    bool isBalancerEnabled() const { return balsim_active; }
    
    // Alarm & Warning CLI testing standard
    void setProtectionFlag(uint8_t bit_index, bool active);
    void setProtectionMask(uint64_t mask);
    void clearAllProtections();
    void setAutoProtectEnabled(bool en);
    uint64_t getProtections() const { return protection_mask; }
    
    void setWarningFlag(uint8_t bit_index, bool active);
    void clearAllWarnings();
    uint64_t getWarnings() const { return warning_mask; }
    
    uint8_t getBatteryStatusOverride() const { return battery_status_override; }
    uint8_t getEffectiveBatteryStatus() const;
    uint8_t getChgMosStatus() const { return chg_mos_status; }
    uint8_t getDsgMosStatus() const { return dsg_mos_status; }
    uint8_t getBalancingStatus() const { return bal_status; }

    // Helpers
    uint8_t getCellCount() const { return cell_count; }
    void triggerUnbalance();
    float getTotalVoltage() const;
    float getPackCurrent() const;

    uint16_t calculateCRC16(const uint8_t* data, size_t len);
    void syncPackVoltageLimits();
    void updateCalculatedFields();

    // Protocol Handlers
    size_t handleStatusRequest(uint8_t* resp_buf, size_t max_resp_len);
    size_t handleDeviceInfo(uint16_t addr, uint8_t req_L, uint8_t* resp_buf, size_t max_resp_len);
    size_t handleReadSettings(uint16_t addr, uint8_t req_L, uint8_t* resp_buf, size_t max_resp_len);
    size_t handleWriteSetting(uint16_t addr, const uint8_t* payload, uint8_t payload_len, uint8_t* resp_buf, size_t max_resp_len);
    size_t handlePasswordAuth(const uint8_t* payload, uint8_t payload_len, uint8_t* resp_buf, size_t max_resp_len);

    // State

    uint8_t cell_count = 16;
    uint8_t ntc_count = 4;
    
    float cell_voltages[ANT_MAX_CELLS];
    float ntc_temps[ANT_MAX_NTC];
    float mos_temp;
    float bal_temp;
    float current_a;
    float soc;
    uint32_t uptime_s;
    
    uint64_t protection_mask;
    uint64_t warning_mask;
    uint64_t manual_protection_mask = 0;
    uint64_t auto_protection_mask = 0;
    uint64_t manual_warning_mask = 0;
    uint64_t auto_warning_mask = 0;
    bool chg_mos_manual_on = true;
    bool dsg_mos_manual_on = true;
    bool auto_protect_enabled = true;
    bool suppress_counter_inc = false;
    
    uint8_t battery_status_override;
    uint8_t chg_mos_status;
    uint8_t dsg_mos_status;
    uint8_t bal_status;
    
    // 58 Configuration Registers (Byte addressed, max address 0x017E and factory params up to 0x02CC)
    // We'll use a 1024 byte array to hold the settings map.
    uint8_t settings_map[1024];
    
    // Telemetry Buffer (Dynamic size)
    uint8_t telemetry_buf[512];
    size_t telemetry_len;
    
    // Security
    bool authenticated;
    
    // Chemistry, SoC & Balancing Simulation
    uint8_t active_chem = 0; // 0=Li-Ion, 1=LFP, 2=LTO
    bool soc_override_active = true;
    bool bal_force_on = false;
    bool balsim_active = false;
    bool balsim_has_backup = false;
    uint16_t bal_duration_s = 45;
    float balsim_remaining_s = 0.0f;
    float cell_voltages_backup[ANT_MAX_CELLS];
    uint32_t bal_status_mask = 0; // ANT usually packs 32 cells into a 32-bit mask
    uint16_t history_counts[15];  // 0..12: Protection history, 13: Charge Count, 14: Cycle Count

private:
    bool nvs_dirty = false;
    uint32_t nvs_dirty_ms = 0;
};

extern AntBMSSimulator* g_antBmsSim;
#define antBmsSim (*g_antBmsSim)

struct AntNvsState {
    uint32_t magic;
    uint16_t version;
    uint8_t active_chem;
    uint8_t cell_count;
    uint8_t ntc_count;
    uint8_t soc_override_active;
    uint8_t chg_mos_status;
    uint8_t dsg_mos_status;
    uint8_t bal_force_on;
    uint8_t battery_status_override;
    uint16_t bal_duration_s;
    float cell_voltages[ANT_MAX_CELLS];
    float ntc_temps[ANT_MAX_NTC];
    float mos_temp;
    float bal_temp;
    float current_a;
    float soc;
    uint16_t history_counts[15];
    uint8_t settings_map[1024];
};
