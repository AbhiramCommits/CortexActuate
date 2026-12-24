/* Frames in, frames out: the part of the application above the HAL. The
 * firmware and the simulation both call on_frame() for each received frame,
 * then step() once per millisecond. */
#pragma once

#include "control_node.hpp"
#include "hal/interfaces.hpp"
#include "sim_plant.hpp"

// Byte 0 of a CAN payload is the lowest byte of CanFrame::data, as in the bxCAN
// data registers.
inline std::array<uint8_t, 8> unpack(const hal::CanFrame &frame) {
  std::array<uint8_t, 8> bytes{};
  for (size_t i = 0; i < bytes.size(); ++i)
    bytes[i] = static_cast<uint8_t>(frame.data >> (8 * i));
  return bytes;
}

template <typename Bytes>
hal::CanFrame make_frame(uint32_t id, const Bytes &bytes, uint64_t now_us) {
  hal::CanFrame frame{id, 0, 0, false, now_us};
  for (const uint8_t byte : bytes) {
    if (frame.dlc == 8)
      break;
    frame.data |= static_cast<uint64_t>(byte) << (8 * frame.dlc++);
  }
  return frame;
}

class NodeApp {
public:
  static constexpr uint32_t STATUS_EVERY_LOOPS = 10;

private:
  ControlNode node_;
  SimPlant plant_;
  uint64_t last_us_ = 0;
  uint32_t loops_ = 0;
  uint8_t status_counter_ = 0;

public:
  void start(uint64_t now_us, bool after_watchdog_reset = false) {
    last_us_ = now_us;
    node_.start(now_us, after_watchdog_reset);
  }

  void on_frame(const hal::CanFrame &frame, uint64_t now_us) {
    const auto bytes = unpack(frame);
    const size_t len = frame.dlc < 8 ? frame.dlc : 8;
    if (frame.id == COMMAND_ID)
      node_.on_command(bytes.data(), len, now_us);
    else if (frame.id == SENSOR_OFFSET_ID)
      plant_.on_offset_frame(bytes.data(), len);
  }

  // Returns true when a status frame is due.
  bool step(uint64_t now_us) {
    const float output = node_.step(plant_.sensor(), now_us);
    plant_.update(output, static_cast<float>(now_us - last_us_) / 1e6f);
    last_us_ = now_us;
    return loops_++ % STATUS_EVERY_LOOPS == 0;
  }

  hal::CanFrame status_frame(uint64_t now_us) {
    return make_frame(
        STATUS_ID,
        pack_status({static_cast<uint8_t>(node_.state()),
                     static_cast<uint8_t>(node_.faults()), node_.setpoint(),
                     plant_.sensor(), node_.output(), status_counter_++}),
        now_us);
  }

  const ControlNode &node() const { return node_; }
  float feedback() const { return plant_.sensor(); }
  uint32_t loops() const { return loops_; }
};
