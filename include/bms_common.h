#pragma once

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>
#include <strings.h>

// Fast 16-entry nibble-table CRC-16/MODBUS (init 0xFFFF, reflected poly 0xA001)
uint16_t bms_crc16_modbus(const uint8_t* data, size_t len);

// Zero-heap, minimal-stack hex dump printer for BLE protocol logs
void bms_print_hex_bytes(const uint8_t* data, size_t length, size_t max_bytes = 96);

// Shared threshold hysteresis comparators (trigger + release recovery)
inline bool bms_hyst_hi(bool prev, int32_t val, int32_t trig, int32_t rel, bool allow_neg = false) {
    if (!allow_neg && trig <= 0) return false;
    if ((!allow_neg && rel <= 0) || rel > trig) rel = trig;
    return prev ? (val > rel) : (val >= trig);
}

inline bool bms_hyst_lo(bool prev, int32_t val, int32_t trig, int32_t rel, bool allow_neg = false) {
    if (!allow_neg && trig <= 0) return false;
    if ((!allow_neg && rel <= 0) || rel < trig) rel = trig;
    return prev ? (val < rel) : (val <= trig);
}

// Zero-heap case-insensitive CLI boolean parser ("1", "on", "true")
inline bool bms_parse_bool(const char* s) {
    if (!s || !s[0]) return false;
    return (strcmp(s, "1") == 0 || strcasecmp(s, "on") == 0 || strcasecmp(s, "true") == 0);
}
