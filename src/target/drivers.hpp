/* Register-level drivers for the STM32F407 Discovery board. */
#pragma once

#include <hal/interfaces.hpp>

namespace target {

// CAN1 on PD0 (RX) / PD1 (TX), 500 kbit/s. Received frames go through a queue
// filled by the interrupt handler.
class Can final : public hal::ICanBus {
public:
  void init();
  bool send(const hal::CanFrame &frame) override; // false: no free mailbox
  bool receive(hal::CanFrame &frame) override;    // false: nothing waiting
  uint32_t dropped() const;                       // queue or hardware FIFO full
};

// USART2 on PA2 (TX), 115200 baud, transmit only.
class Uart final : public hal::IUart {
public:
  void init();
  size_t write(const uint8_t *data, size_t len) override;
  size_t read(uint8_t *, size_t) override { return 0; }
};

class Watchdog final : public hal::IWatchdog {
  bool enabled_ = false;

public:
  void enable(uint32_t timeout_ms) override;
  void kick() override;
  bool is_enabled() const override { return enabled_; }
};

enum class Pin : uint8_t { HeartbeatLed = 12, LoopActive = 13 }; // port D
void init_pins();
void set_pin(Pin pin, bool on);

bool take_watchdog_reset_flag(); // true if the watchdog caused the last reset

void start_cycle_counter();
uint32_t cycles();

} // namespace target
