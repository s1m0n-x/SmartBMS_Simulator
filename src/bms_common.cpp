#include "bms_common.h"

uint16_t bms_crc16_modbus(const uint8_t* data, size_t len) {
    static const uint16_t lut[16] = {
        0x0000, 0xCC01, 0xD801, 0x1400,
        0xF001, 0x3C00, 0x2800, 0xE401,
        0xA001, 0x6C00, 0x7800, 0xB401,
        0x5000, 0x9C01, 0x8801, 0x4400
    };
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        crc = (crc >> 4) ^ lut[(crc ^ b) & 0x0F];
        crc = (crc >> 4) ^ lut[(crc ^ (b >> 4)) & 0x0F];
    }
    return crc;
}

void bms_print_hex_bytes(const uint8_t* data, size_t length, size_t max_bytes) {
    static const char hex_lut[] = "0123456789ABCDEF";
    char chunk[67]; // 22 bytes * 3 chars + NUL = 67 B stack
    size_t limit = (length > max_bytes) ? max_bytes : length;
    size_t idx = 0;
    while (idx < limit) {
        size_t pos = 0;
        while (idx < limit && pos + 3 < sizeof(chunk)) {
            uint8_t b = data[idx++];
            chunk[pos++] = hex_lut[b >> 4];
            chunk[pos++] = hex_lut[b & 0x0F];
            chunk[pos++] = ' ';
        }
        chunk[pos] = '\0';
        Serial.print(chunk);
    }
    if (length > max_bytes) {
        Serial.print("... ");
    }
}
