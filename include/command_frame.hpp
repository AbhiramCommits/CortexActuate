/* CAN protocol shared by the firmware, the simulation and the tests.
 *
 * Command (ID 0x100): type 0x64, reserved, setpoint * 2, sequence, CRC-8 of the
 * first four bytes. Status (ID 0x180): see pack_status(). */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

constexpr uint32_t COMMAND_ID = 0x100;
constexpr uint32_t STATUS_ID = 0x180;
constexpr uint8_t COMMAND_TYPE = 0x64;
constexpr size_t COMMAND_BYTES = 5;

// CRC-8, polynomial 0x07, initial value 0xFF.
constexpr uint8_t crc8(const uint8_t *data, size_t len) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < len; ++i) {
    crc = static_cast<uint8_t>(crc ^ data[i]);
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<uint8_t>((crc & 0x80) ? (crc << 1) ^ 0x07 : crc << 1);
    }
  }
  return crc;
}

struct NodeStatus {
  uint8_t state;
  uint8_t faults;
  float setpoint;
  float feedback;
  float output;
  uint8_t counter;
};

inline std::array<uint8_t, 8> pack_status(const NodeStatus &s) {
  const auto fixed = [](float v) {
    return static_cast<uint16_t>(static_cast<int16_t>(v * 256.0f));
  };
  const uint16_t feedback = fixed(s.feedback);
  const uint16_t output = fixed(s.output);
  return {s.state,
          s.faults,
          static_cast<uint8_t>(s.setpoint * 2.0f),
          s.counter,
          static_cast<uint8_t>(feedback >> 8),
          static_cast<uint8_t>(feedback),
          static_cast<uint8_t>(output >> 8),
          static_cast<uint8_t>(output)};
}
