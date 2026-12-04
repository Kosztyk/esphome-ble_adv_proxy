#pragma once
#include <cstddef>
#include <cstdint>

namespace esphome::ble_adv_proxy {

// Validate the full AD structure, RF header, payload marker and CRC before
// applying RW.LIGHT-specific radio settings. Do not classify by name alone.
inline bool rw_opcode(const uint8_t *raw, size_t size, uint8_t &opcode) {
  static constexpr uint8_t header[] = {0xdd, 0xb2, 0xda, 0x6c, 0x9f, 0x01, 0x7a, 0x34};
  static constexpr uint8_t rf_address[] = {0x52, 0x9c, 0x54, 0x6e, 0x55};
  for (size_t offset = 0; offset < size;) {
    size_t len = raw[offset++];
    if (!len || len > size - offset) return false;
    const uint8_t *ad = raw + offset;
    offset += len;
    if (len != 27 || (ad[0] != 0xff && ad[0] != 0x03)) continue;
    bool matches = true;
    for (size_t i = 0; i < sizeof(header); ++i) matches &= ad[i + 1] == header[i];
    if (!matches) continue;
    uint8_t d[18]{};
    uint8_t state = 0x69;
    for (size_t i = 0; i < sizeof(d); ++i) {
      uint8_t mask = 0;
      for (uint8_t bit = 0; bit < 8; ++bit) {
        state <<= 1;
        if (state & 0x80) { state ^= 0x11; mask |= 1U << bit; }
        state &= 0x7f;
      }
      uint8_t v = ad[9 + i] ^ mask;
      for (uint8_t bit = 0; bit < 8; ++bit) d[i] = (d[i] << 1) | ((v >> bit) & 1);
    }
    if (d[8] != 0x4c || d[9] != 0xff || d[10] || d[12] != 1 || d[14] != 2) continue;
    uint16_t crc = 0xffff;
    auto update = [&crc](uint8_t b) {
      crc ^= uint16_t(b) << 8;
      for (int j = 0; j < 8; ++j) crc = uint16_t((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
    };
    for (uint8_t b : rf_address) update(b);
    for (size_t i = 0; i < 16; ++i) update(d[i]);
    if (crc != (uint16_t(d[16]) << 8 | d[17])) continue;
    opcode = d[0] ^ d[11] ^ d[13] ^ d[15];
    return true;
  }
  return false;
}
inline bool rw_pairing_opcode(uint8_t opcode) {
  // Verified group pair/unpair, APK individual pair. Also allow corresponding
  // individual removal family (0xF5/0xF8) to use the longer radio session.
  return opcode == 0x76 || opcode == 0x78 || opcode == 0xf4 || opcode == 0xf5 || opcode == 0xf8;
}
}  // namespace esphome::ble_adv_proxy
