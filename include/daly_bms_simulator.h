#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>
#include "led_indicator.h"

// Daly Modbus RTU Protocol Headers
#define DALY_HEADER_D2_REQ  0xD2
#define DALY_HEADER_D2_RESP 0xD2
#define DALY_HEADER_P81_REQ 0x81
#define DALY_HEADER_P81_RESP 0x51

// Daly Classic Protocol (V1)
#define DALY_HEADER_A5 0xA5

enum DalyChemistryPreset {
    DALY_CHEMISTRY_LFP = 0,
    DALY_CHEMISTRY_LION = 1,
    DALY_CHEMISTRY_LTO = 2
};

enum DalyProtocolMode : uint8_t {
    DALY_PROTO_AUTO    = 0,
    DALY_PROTO_MODBUS  = 1,
    DALY_PROTO_CLASSIC = 2
};

class DalyBMSSimulator {
public:
    DalyBMSSimulator();
    ~DalyBMSSimulator();

    void init();
    void update(uint32_t delta_ms);

    // Universal Entry Point (Auto-detects V1 A5 vs V2 Modbus)
    size_t processRequest(const uint8_t* req_buf, size_t req_len, uint8_t* resp_buf, size_t max_resp_len);

    // Process Modbus RTU Request and build Response (V2 Red App)
    size_t processModbusRequest(const uint8_t* req_buf, size_t req_len, uint8_t* resp_buf, size_t max_resp_len);

    // Process Classic A5 Request and build Response (V1 Green App)
    size_t processA5Request(const uint8_t* req_buf, size_t req_len, uint8_t* resp_buf, size_t max_resp_len);

    // NVS Persistence
    void loadSettingsFromNVS();
    void saveSettingsToNVS();
    void markSettingsDirty();
    void clearSettingsFromNVS();
    void resetToFactoryDefaults();

    // Simulator State Modifiers (for CLI)
    void setCellVoltage(uint8_t cell_index_1_based, float volts);
    void setAllCellVoltages(float volts);
    void setCellDiffMv(uint16_t diff_mv);
    void setPackCurrent(float amps);
    void setSOC(uint8_t soc_percent);
    
    float getMosTemp() const;
    float getPackTemp(uint8_t sensor_index_1_based) const;
    
    void setMosTemp(float temp_celsius);
    void setPackTemp(uint8_t sensor_index_1_based, float temp_celsius);
    void toggleChargeMOS(bool enable);
    void toggleDischargeMOS(bool enable);
    void setBalancerEnabled(bool en);
    void startBalancing(bool createDrift);
    void stopBalancing();
    void setBalDuration(uint16_t sec);
    bool isBalancerEnabled() const { return balsim_active; }
    bool isChgMosActive() const;
    bool isDsgMosActive() const;
    void triggerUnbalance();
    
    void setProtectionFlag(uint8_t bit_index, bool active);
    void setProtectionMask(uint64_t mask);
    void clearAllProtections();
    void setAutoProtectEnabled(bool en);
    uint64_t getP81ProtectionMask();
    uint64_t getProtections() const { return protection_mask; }

    void applyChemistryPreset(DalyChemistryPreset chemistry);

    void writeString(uint16_t start_reg, const char* str, uint8_t max_len);
    void writeStringReversed(uint16_t start_reg, const char* str, uint8_t max_len);
    void writeStringSpacePadded(uint16_t start_reg, const char* str, uint8_t max_len);

    // Helpers
    uint8_t getCellCount() const { return cell_count; }
    float getTotalVoltage() const;
    float getPackCurrent() const;

public:
    uint16_t calculateCRC16(const uint8_t* data, size_t len);
    void updateCalculatedFields();
    void writeRegister(uint16_t reg, uint16_t val);
    uint16_t readRegister(uint16_t reg) const;

public:
    // Memory Map for Holding Registers (0x0000 to 0x03FF)
    uint16_t holding_registers[1024];

    uint8_t active_chem = 0; // 0=Li-Ion, 1=LFP, 2=LTO
    uint8_t protocol_mode = DALY_PROTO_AUTO;
    uint8_t cell_count;
    uint8_t ntc_count = 2; // Pack NTC count (0..4)
    int32_t current_ma;
    uint64_t protection_mask;
    uint64_t manual_protection_mask = 0;
    uint64_t auto_protection_mask = 0;
    bool auto_protect_enabled = true;
    
    uint32_t nominal_capacity_mah;
    float soc; // 0.0 to 100.0 %
    bool soc_override_active = true;
    
    // Balancing Simulation
    bool bal_force_on = false;
    bool balsim_active = false;
    bool balsim_has_backup = false;
    uint16_t bal_duration_s = 45;
    float balsim_remaining_s = 0.0f;
    float bal_cell_float[48];
    uint16_t cell_voltages_backup[48];
    uint64_t bal_status = 0;

private:
    bool nvs_dirty = false;
    uint32_t nvs_dirty_ms = 0;
};

extern DalyBMSSimulator* g_dalyBmsSim;
#define dalyBmsSim (*g_dalyBmsSim)

struct DalyNvsState {
    uint32_t magic;
    uint16_t version;
    uint8_t active_chem;
    uint8_t cell_count;
    uint8_t ntc_count;
    uint8_t soc_override_active;
    uint8_t bal_force_on;
    uint8_t reserved;
    uint16_t bal_duration_s;
    int32_t current_ma;
    uint32_t nominal_capacity_mah;
    float soc;
    uint16_t holding_registers[1024];
};
