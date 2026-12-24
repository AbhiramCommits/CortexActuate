/* The control node: everything the firmware and the simulation share.
 *
 * SELF_TEST waits for the first valid command. Any fault in ACTIVE moves to
 * DEGRADED, where the output ramps to zero over 100 ms and commands are
 * ignored. Then SAFE_STATE holds zero output until a power cycle. */
#pragma once

#include "command_frame.hpp"
#include "node_state_machine.hpp"
#include "pid_controller.hpp"
#include "safety_monitor.hpp"

class ControlNode {
public:
  static constexpr float OUTPUT_LIMIT = 50.0f;
  static constexpr uint64_t RAMP_US = 100'000;
  static constexpr uint64_t LOOP_DEADLINE_US = 5'000;

private:
  PidController pid_{1.0f, 0.1f, 0.05f, 100.0f, OUTPUT_LIMIT, 100.0f};
  NodeStateMachine fsm_;
  SafetyMonitor monitor_;
  float setpoint_ = 0.0f;
  float output_ = 0.0f;
  float ramp_from_ = 0.0f;
  uint64_t degraded_since_us_ = 0;
  uint64_t last_step_us_ = 0;
  bool ramping_ = false;
  bool stepped_ = false;

public:
  // After a watchdog reset the node must not start driving again by itself.
  void start(uint64_t now_us, bool after_watchdog_reset = false) {
    fsm_.enter_self_test();
    if (after_watchdog_reset) {
      fsm_.raise_fault(FaultCode::WATCHDOG_FAULT, now_us);
      fsm_.enter_safe_state(now_us);
    }
  }

  bool on_command(const uint8_t *data, size_t len, uint64_t now_us) {
    if (fsm_.state() != NodeState::SELF_TEST && !fsm_.is_active())
      return false;
    if (len < COMMAND_BYTES) { // no room for a checksum
      fsm_.raise_fault(FaultCode::BAD_CRC, now_us);
      return false;
    }
    if (!monitor_.check_crc(data, COMMAND_BYTES - 1, data[COMMAND_BYTES - 1],
                            now_us, fsm_) ||
        data[0] != COMMAND_TYPE ||
        !monitor_.check_sequence(data[3], now_us, fsm_)) {
      return false;
    }
    fsm_.enter_active(); // only has an effect in SELF_TEST
    monitor_.update_heartbeat(now_us);
    setpoint_ = data[2] / 2.0f;
    return true;
  }

  // One control period. Must run even when no frame arrived.
  float step(float feedback, uint64_t now_us) {
    if (fsm_.is_active()) {
      if (stepped_ && now_us - last_step_us_ > LOOP_DEADLINE_US)
        fsm_.raise_fault(FaultCode::WATCHDOG_FAULT, now_us);
      monitor_.check_heartbeat_timeout(now_us, fsm_);
      monitor_.check_sensor_range(feedback, now_us, fsm_);
      monitor_.check_sensor_rate_of_change(feedback, now_us, fsm_);
      if (fsm_.is_active()) {
        output_ = pid_.update(setpoint_, feedback, now_us);
        monitor_.check_output_saturation(output_, OUTPUT_LIMIT, now_us, fsm_);
      }
    }
    if (fsm_.state() == NodeState::DEGRADED) {
      if (!ramping_) {
        ramping_ = true;
        ramp_from_ = output_;
        degraded_since_us_ = now_us;
      }
      const uint64_t elapsed = now_us - degraded_since_us_;
      if (elapsed >= RAMP_US) {
        fsm_.enter_safe_state(now_us);
      } else {
        output_ = ramp_from_ * (1.0f - static_cast<float>(elapsed) /
                                           static_cast<float>(RAMP_US));
      }
    }
    if (fsm_.is_safe_state())
      output_ = 0.0f;
    last_step_us_ = now_us;
    stepped_ = true;
    return output_;
  }

  NodeState state() const { return fsm_.state(); }
  uint32_t faults() const { return fsm_.fault_bitmask(); }
  float setpoint() const { return setpoint_; }
  float output() const { return output_; }
};
