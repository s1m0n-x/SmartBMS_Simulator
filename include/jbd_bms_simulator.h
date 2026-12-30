#ifndef JBD_BMS_SIMULATOR_H
#define JBD_BMS_SIMULATOR_H

#include <Arduino.h>

#define JBD_MAX_CELLS 32
#define JBD_MAX_NTC 9

class JbdBMSSimulator {
public:
    JbdBMSSimulator();
    ~JbdBMSSimulator();

    void init();
    void update(uint32_t delta_ms);

    // Protocol handling
    static uint16_t calculateChecksum(const uint8_t* data, size_t len);
    
    // Request routing
    size_t handleReadRequest(uint8_t reg, uint8_t* out_buffer);
    size_t handleWriteRequest(uint8_t reg, const uint8_t* payload, size_t len, uint8_t* out_buffer);

    // Profile & Balancing handling
    void applyPreset(const char* presetName);
    void setAllCellVoltages(float volts);
    void setCellDiffMv(uint16_t diff_mv);
    void setManualProtectionBit(uint8_t bit_idx, bool active);
    void clearManualProtections();
    void setAutoProtectEnabled(bool en);
    bool isChgMosActive() const;
    bool isDsgMosActive() const;
    void updateCalculatedFields();
    void triggerUnbalance();
    void setBalancerEnabled(bool en);
    void startBalancing(bool createDrift);
    void stopBalancing();
    void setBalDuration(uint16_t sec);

    // NVS Persistence
    void loadSettingsFromNVS();
    void saveSettingsToNVS();
    void markSettingsDirty();
    void clearSettingsFromNVS();

    // State
    uint8_t cell_count;
    uint8_t ntc_count;
    
    float cell_voltages[JBD_MAX_CELLS];
    float ntc_temps[JBD_MAX_NTC];
    
    float total_voltage_v;
    float current_a;
    float remaining_capacity_ah;
    float nominal_capacity_ah;
    
    uint16_t cycles;
    uint16_t production_date;
    
    uint32_t bal_status = 0;
    uint16_t protection_mask;
    uint16_t manual_protection_mask = 0;
    uint16_t auto_protection_mask = 0;
    bool auto_protect_enabled = true;
    bool suppress_counter_inc = false;
    
    // Balsim & SoC state
    bool bal_force_on = false;
    bool balsim_active = false;
    bool balsim_has_backup = false;
    uint16_t bal_duration_s = 45;
    float balsim_remaining_s = 0.0f;
    float cell_voltages_backup[JBD_MAX_CELLS];
    bool soc_override_active = false;
    uint8_t active_chem = 0; // 0=Li-Ion, 1=LFP, 2=LTO

    char mfg_name[32];
    char dev_model[32];
    char barcode_str[32];
    
    uint8_t software_version;
    uint8_t soc;
    
    bool chg_mos_enabled;
    bool dsg_mos_enabled;
    
    char hardware_version[32];
    
    // Error counts (11 x uint16_t)
    uint16_t error_counts[11];
    
    // EEPROM Map for Settings
    uint16_t eeprom_registers[256];

private:
    bool nvs_dirty = false;
    uint32_t nvs_dirty_ms = 0;
    size_t buildResponse(uint8_t action, uint8_t reg_status, const uint8_t* payload, size_t payload_len, uint8_t* out_buffer);
};

extern JbdBMSSimulator* g_jbdBmsSim;
#define jbdBmsSim (*g_jbdBmsSim)

struct JbdNvsState {
    uint32_t magic;
    uint16_t version;
    uint8_t active_chem;
    uint8_t cell_count;
    uint8_t ntc_count;
    uint8_t soc;
    uint8_t soc_override_active;
    uint8_t chg_mos_enabled;
    uint8_t dsg_mos_enabled;
    uint8_t bal_force_on;
    uint16_t bal_duration_s;
    uint16_t production_date;
    uint8_t software_version;
    uint8_t reserved;
    float nominal_capacity_ah;
    float remaining_capacity_ah;
    float current_a;
    float cell_voltages[JBD_MAX_CELLS];
    float ntc_temps[JBD_MAX_NTC];
    char hardware_version[32];
    char mfg_name[32];
    char dev_model[32];
    char barcode_str[32];
    uint16_t error_counts[11];
    uint16_t eeprom_registers[256];
};

#endif // JBD_BMS_SIMULATOR_H
