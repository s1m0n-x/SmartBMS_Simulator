#ifndef JK_BMS_SIMULATOR_H
#define JK_BMS_SIMULATOR_H

#include <Arduino.h>

enum JKProtocolVersion {
    PROTOCOL_JK02_32S    = 0,
    PROTOCOL_JK02_24S    = 1,
    PROTOCOL_LEGACY_4E57 = 2
};

enum JKChemistryPreset {
    CHEMISTRY_LFP = 0, // LiFePO4
    CHEMISTRY_NMC = 1, // Li-Ion / Ternary
    CHEMISTRY_LTO = 2  // Lithium Titanate
};

// Protection Bitmask Flags (32-bit LE)
#define JK_PROT_WIRE_RES        (1UL << 0)
#define JK_PROT_MOS_OTP         (1UL << 1)
#define JK_PROT_CELL_COUNT_ERR  (1UL << 2)
#define JK_PROT_FULL_CHARGED    (1UL << 4)
#define JK_PROT_PACK_OVP        (1UL << 5)
#define JK_PROT_CHG_OCP         (1UL << 6)
#define JK_PROT_CHG_SHORT       (1UL << 7)
#define JK_PROT_CHG_OTP         (1UL << 8)
#define JK_PROT_CHG_UTP         (1UL << 9)
#define JK_PROT_COPROC_ERR      (1UL << 10)
#define JK_PROT_CELL_UVP        (1UL << 11)
#define JK_PROT_PACK_UVP        (1UL << 12)
#define JK_PROT_DSG_OCP         (1UL << 13)
#define JK_PROT_DSG_SHORT       (1UL << 14)
#define JK_PROT_DSG_OTP         (1UL << 15)
#define JK_PROT_CHG_MOS_ERR     (1UL << 16)
#define JK_PROT_DSG_MOS_ERR     (1UL << 17)
#define JK_PROT_BATT_OTP        (1UL << 21)
#define JK_PROT_TEMP_SENSOR_ERR (1UL << 22)
#define JK_PROT_DSG_UTP         (1UL << 27)

class JKBMSSimulator {
public:
    JKBMSSimulator();
    ~JKBMSSimulator();

    void init();
    void resetFrameCounter() { frame_counter = 0; }
    void update(uint32_t delta_ms);

    // Frame construction methods
    size_t buildDeviceInfoFrame(uint8_t* out_buf, size_t max_len, const uint8_t* payload_10b = nullptr, uint8_t seq_num = 0);
    size_t buildSettingsFrame(uint8_t* out_buf, size_t max_len, uint8_t seq_num = 0);
    size_t buildCellInfoFrame(uint8_t* out_buf, size_t max_len, uint8_t seq_num = 0);
    size_t buildLegacy4E57Frame(uint8_t* out_buf, size_t max_len);
    size_t buildLogbookFrame(uint8_t* out_buf, size_t max_len, uint8_t seq_num = 0);

    // Inbound Command Handler (20-byte host commands)
    bool processInboundCommand(const uint8_t* cmd_data, size_t len, uint8_t* resp_buf, size_t& resp_len, uint8_t& resp_record_type);

    // Checksum calculation
    static uint8_t calculateCRC8(const uint8_t* data, size_t len);

    // NVS Persistence
    void loadSettingsFromNVS();
    void saveSettingsToNVS();
    void markSettingsDirty();
    void clearSettingsFromNVS();
    void resetToDefaults(JKChemistryPreset chemistry = CHEMISTRY_NMC);

    // Simulator State Setters
    void setCellVoltage(uint8_t cell_index_1_based, float volts);
    void setAllCellVoltages(float volts);
    void setCellDiffMv(uint16_t diff_mv);
    void triggerUnbalance();
    void setPackCurrent(float amps);
    void setSOC(uint8_t soc_percent);
    void setMosTemp(float temp_celsius);
    void setPackTemp(uint8_t sensor_index_1_based, float temp_celsius);
    void toggleChargeMOS(bool enable);
    void toggleDischargeMOS(bool enable);
    void setBalancerEnabled(bool en);
    void startBalancing(bool createDrift);
    void stopBalancing();
    void setBalDuration(uint16_t sec);
    void setProtectionFlag(uint32_t flag_bit, bool active);
    void clearAllProtections();
    void setAutoProtectEnabled(bool en);
    void setPassword(const char* new_pass);
    void applyChemistryPreset(JKChemistryPreset chemistry);

    // Simulator State Getters
    float getCellVoltage(uint8_t cell_index_1_based) const;
    float getTotalVoltage() const;
    float getPackCurrent() const;
    uint8_t getSOC() const;
    float getMosTemp() const;
    float getPackTemp(uint8_t sensor_index_1_based) const;
    bool isChargeMOSEnabled() const { return charge_mos_enabled; }
    bool isDischargeMOSEnabled() const { return discharge_mos_enabled; }
    bool isChgMosActive() const;
    bool isDsgMosActive() const;
    bool isBalancerEnabled() const { return balancer_enabled; }
    uint32_t getProtections() const { return protection_mask; }
    uint8_t getCellCount() const { return cell_count; }
    const char* getPassword() const { return password; }
    bool isStreamingActive() const { return streaming_active; }
    void setStreamingActive(bool active) { streaming_active = active; }

public:
    // Parameter overrides
    bool setting_modified[0x40];
    uint32_t setting_overrides[0x40];

    // Protocol State
    JKProtocolVersion protocol_version;
    bool streaming_active;
    uint8_t frame_counter;
    uint32_t boot_time_ms;

    // Battery Telemetry State
    uint8_t active_chem = 0; // 0=Li-Ion/NMC, 1=LFP, 2=LTO
    uint8_t cell_count;
    uint8_t ntc_count = 2; // External pack NTC sensors shown in telemetry/WebUI (0..4)
    bool soc_override_active = true;
    uint16_t cell_voltages_mv[32];
    uint16_t cell_resistances_mohm[32];
    
    // Balancing Simulation
    bool bal_force_on = false;
    bool balsim_active = false;
    bool balsim_has_backup = false;
    uint16_t bal_duration_s = 45;
    float balsim_remaining_s = 0.0f;
    float bal_cell_float_mv[32];
    uint32_t bal_status_mask = 0;
    uint16_t cell_voltages_backup_mv[32];
    
    uint32_t active_cells_mask;
    int32_t current_ma;
    uint8_t soc;
    uint8_t soh;
    uint32_t nominal_capacity_mah;
    uint32_t remaining_capacity_mah;
    uint32_t cycle_count;
    uint32_t total_ah_output_mah;
    uint32_t uptime_seconds;
    int16_t mos_temp_deci_c;
    int16_t pack_temps_deci_c[5];
    int16_t balance_current_ma;
    uint8_t balancer_status; // 0=Off, 1=Chg, 2=Dsg
    uint32_t protection_mask;
    uint32_t manual_protection_mask = 0;
    uint32_t auto_protection_mask = 0;
    bool auto_protect_enabled = true;

    // Control Switches
    bool charge_mos_enabled;
    bool discharge_mos_enabled;
    bool precharge_mos_enabled;
    bool heating_enabled;
    bool balancer_enabled;

    // Configuration Registers (matching JK Register Map)
    uint16_t reg_smart_sleep_v_mv;     // 0x01
    uint16_t reg_cell_uvp_mv;          // 0x02
    uint16_t reg_cell_uvpr_mv;         // 0x03
    uint16_t reg_cell_ovp_mv;          // 0x04
    uint16_t reg_cell_ovpr_mv;         // 0x05
    uint16_t reg_balance_trigger_v_mv; // 0x06
    uint16_t reg_soc_100_v_mv;         // 0x07
    uint16_t reg_soc_0_v_mv;           // 0x08
    uint16_t reg_rcv_v_mv;             // 0x09
    uint16_t reg_rfv_v_mv;             // 0x0A
    uint16_t reg_power_off_v_mv;       // 0x0B
    uint32_t reg_max_chg_current_ma;   // 0x0C
    uint32_t reg_max_dsg_current_ma;   // 0x0F
    uint16_t reg_max_balance_current_ma;// 0x13
    int16_t  reg_chg_otp_deci_c;       // 0x14
    int16_t  reg_dsg_otp_deci_c;       // 0x16
    int16_t  reg_chg_utp_deci_c;       // 0x18
    int16_t  reg_mos_otp_deci_c;       // 0x1A
    uint16_t reg_start_balance_v_mv;   // 0x22

    // Device Metadata
    char device_name[32];
    char serial_number[32];
    char hardware_ver[16];
    char software_ver[16];
    char password[16];

    void updateCalculatedFields();

private:
    bool nvs_dirty = false;
    uint32_t nvs_dirty_ms = 0;
};

extern JKBMSSimulator* g_bmsSim;
#define bmsSim (*g_bmsSim)

struct JkNvsState {
    uint32_t magic;
    uint16_t version;
    uint8_t active_chem;
    uint8_t cell_count;
    uint8_t ntc_count;
    uint8_t soc;
    uint8_t soc_override_active;
    uint8_t charge_mos_enabled;
    uint8_t discharge_mos_enabled;
    uint8_t balancer_enabled;
    uint8_t bal_force_on;
    uint8_t reserved;
    uint16_t bal_duration_s;
    uint16_t cell_voltages_mv[32];
    int32_t current_ma;
    int16_t mos_temp_deci_c;
    int16_t pack_temps_deci_c[5];
    uint32_t nominal_capacity_mah;
    uint32_t cycle_count;
    bool setting_modified[0x40];
    uint32_t setting_overrides[0x40];
    
    uint16_t reg_smart_sleep_v_mv;
    uint16_t reg_cell_uvp_mv;
    uint16_t reg_cell_uvpr_mv;
    uint16_t reg_cell_ovp_mv;
    uint16_t reg_cell_ovpr_mv;
    uint16_t reg_balance_trigger_v_mv;
    uint16_t reg_soc_100_v_mv;
    uint16_t reg_soc_0_v_mv;
    uint16_t reg_rcv_v_mv;
    uint16_t reg_rfv_v_mv;
    uint16_t reg_power_off_v_mv;
    uint32_t reg_max_chg_current_ma;
    uint32_t reg_max_dsg_current_ma;
    uint16_t reg_max_balance_current_ma;
    int16_t  reg_chg_otp_deci_c;
    int16_t  reg_dsg_otp_deci_c;
    int16_t  reg_chg_utp_deci_c;
    int16_t  reg_mos_otp_deci_c;
    uint16_t reg_start_balance_v_mv;
    char password[16];
};

#endif // JK_BMS_SIMULATOR_H
