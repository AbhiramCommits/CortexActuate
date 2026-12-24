/* Simulated actuator: first-order response, output 1 settles at feedback 2.
 *
 * There is no sensor driver yet, so the firmware uses this model as well.
 * Frames with ID 0x7F0 add an offset to the sensor reading to provoke sensor
 * faults. */
#pragma once

#include <cstddef>
#include <cstdint>

constexpr uint32_t SENSOR_OFFSET_ID = 0x7F0;

class SimPlant {
private:
  static constexpr float GAIN = 2.0f;
  static constexpr float TIME_CONSTANT_S = 0.5f;
  float position_ = 0.0f;
  float sensor_offset_ = 0.0f;

public:
  void update(float output, float dt_s) {
    position_ += (GAIN * output - position_) * dt_s / TIME_CONSTANT_S;
  }
  float sensor() const { return position_ + sensor_offset_; }

  // Payload: offset * 256 as a big-endian int16.
  void on_offset_frame(const uint8_t *data, size_t len) {
    if (len >= 2) {
      sensor_offset_ =
          static_cast<int16_t>(static_cast<uint16_t>(data[0] << 8 | data[1])) /
          256.0f;
    }
  }
};
