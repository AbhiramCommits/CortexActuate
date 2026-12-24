#include "drivers.hpp"

#include <FreeRTOS.h>
#include <queue.h>
#include <stm32f407_regs.hpp>

using namespace stm32f407;

namespace {

constexpr uintptr_t MODER = 0x00, AFRL = 0x20, BSRR = 0x18;

void set_mode(uintptr_t port, unsigned pin, uint32_t mode) {
  volatile uint32_t &moder = reg32(port + MODER);
  moder = (moder & ~(3u << (2 * pin))) | (mode << (2 * pin));
}

// Pins 0 to 7 only.
void set_alternate(uintptr_t port, unsigned pin, uint32_t function) {
  volatile uint32_t &afr = reg32(port + AFRL);
  afr = (afr & ~(0xFu << (4 * pin))) | (function << (4 * pin));
  set_mode(port, pin, 2);
}

constexpr uintptr_t CAN1 = CAN::CAN1_BASE;
constexpr uintptr_t TSR = 0x08, RF0R = 0x0C, IER = 0x14, BTR = 0x1C;
constexpr uintptr_t TX_MAILBOX = 0x180, RX_FIFO0 = 0x1B0;
constexpr uintptr_t FMR = 0x200, FM1R = 0x204, FS1R = 0x20C, FFA1R = 0x214,
                    FA1R = 0x21C, FILTER0 = 0x240;
constexpr uint32_t CAN1_RX0_IRQ = 20;

constexpr size_t RX_QUEUE_LENGTH = 16;
uint8_t rx_storage[RX_QUEUE_LENGTH * sizeof(hal::CanFrame)];
StaticQueue_t rx_queue_state;
QueueHandle_t rx_queue;
volatile uint32_t rx_dropped;

} // namespace

extern "C" void CAN1_RX0_IRQHandler(void) {
  BaseType_t woken = pdFALSE;
  while (reg32(CAN1 + RF0R) & 3u) { // messages pending
    const uint32_t id = reg32(CAN1 + RX_FIFO0);
    hal::CanFrame frame{};
    frame.id = id >> 21;
    frame.dlc = static_cast<uint8_t>(reg32(CAN1 + RX_FIFO0 + 4) & 0xFu);
    frame.data = reg32(CAN1 + RX_FIFO0 + 8) |
                 static_cast<uint64_t>(reg32(CAN1 + RX_FIFO0 + 12)) << 32;
    if (reg32(CAN1 + RF0R) & (1u << 4)) { // FIFO overrun, cleared by writing 1
      reg32(CAN1 + RF0R) = 1u << 4;
      rx_dropped = rx_dropped + 1;
    }
    reg32(CAN1 + RF0R) = 1u << 5; // release this message
    while (reg32(CAN1 + RF0R) & (1u << 5)) {
    }
    if (xQueueSendFromISR(rx_queue, &frame, &woken) != pdTRUE)
      rx_dropped = rx_dropped + 1;
  }
  portYIELD_FROM_ISR(woken);
}

namespace target {

void Can::init() {
  rx_queue = xQueueCreateStatic(RX_QUEUE_LENGTH, sizeof(hal::CanFrame),
                                rx_storage, &rx_queue_state);
  // Pull-up on RX, so that an unconnected transceiver reads as an idle bus.
  reg32(GPIO::GPIOD_BASE + 0x0C) |= 1u;
  set_alternate(GPIO::GPIOD_BASE, 0, 9);
  set_alternate(GPIO::GPIOD_BASE, 1, 9);

  reg32(CAN1) = CAN::MCR_INRQ | CAN::MCR_ABOM; // also leaves sleep mode
  while (!(reg32(CAN1 + 4) & CAN::MSR_INAK)) {
  }
  reg32(CAN1 + BTR) = CAN::BTR_500K;

  // Filter 0: exactly these two standard IDs, into FIFO 0.
  reg32(CAN1 + FMR) |= 1u;
  reg32(CAN1 + FA1R) &= ~1u;
  reg32(CAN1 + FM1R) |= 1u; // identifier list
  reg32(CAN1 + FS1R) |= 1u; // 32 bit
  reg32(CAN1 + FFA1R) &= ~1u;
  reg32(CAN1 + FILTER0) = 0x100u << 21;
  reg32(CAN1 + FILTER0 + 4) = 0x7F0u << 21;
  reg32(CAN1 + FA1R) |= 1u;
  reg32(CAN1 + FMR) &= ~1u;

  reg32(CAN1 + IER) = 1u << 1; // FIFO 0 message pending
  reg8(0xE000E400 + CAN1_RX0_IRQ) = configMAX_SYSCALL_INTERRUPT_PRIORITY + 0x10;
  reg32(0xE000E100) = 1u << CAN1_RX0_IRQ;
  // No wait for the end of init mode: on a dead bus it would never come, and
  // the control loop has to run (and time out) all the same.
  reg32(CAN1) &= ~CAN::MCR_INRQ;
}

bool Can::send(const hal::CanFrame &frame) {
  const uint32_t tsr = reg32(CAN1 + TSR);
  if (!(tsr & (7u << 26))) // all three mailboxes full
    return false;
  const uintptr_t box = CAN1 + TX_MAILBOX + 0x10 * ((tsr >> 24) & 3u);
  reg32(box + 4) = frame.dlc;
  reg32(box + 8) = static_cast<uint32_t>(frame.data);
  reg32(box + 12) = static_cast<uint32_t>(frame.data >> 32);
  reg32(box) = (frame.id << 21) | 1u; // request transmission
  return true;
}

bool Can::receive(hal::CanFrame &frame) {
  return xQueueReceive(rx_queue, &frame, 0) == pdTRUE;
}

uint32_t Can::dropped() const { return rx_dropped; }

void Uart::init() {
  set_alternate(GPIO::GPIOA_BASE, 2, 7);
  reg32(USART::USART2_BASE + 0x08) = 365; // 42 MHz / 115200, 16x oversampling
  reg32(USART::USART2_BASE + 0x0C) = USART::CR1_UE | USART::CR1_TE;
}

size_t Uart::write(const uint8_t *data, size_t len) {
  for (size_t i = 0; i < len; ++i) {
    while (!(reg32(USART::USART2_BASE) & USART::SR_TXE)) {
    }
    reg32(USART::USART2_BASE + 4) = data[i];
  }
  return len;
}

// The watchdog runs from its own 32 kHz oscillator; divided by 32, a count is
// one millisecond. That oscillator is only accurate to about +-50%.
void Watchdog::enable(uint32_t timeout_ms) {
  reg32(IWDG::BASE) = IWDG::KR_START;
  reg32(IWDG::BASE) = IWDG::KR_UNLOCK;
  reg32(IWDG::BASE + 4) = IWDG::PR_DIV32;
  reg32(IWDG::BASE + 8) = timeout_ms - 1;
  while (reg32(IWDG::BASE + 12)) { // new values not taken over yet
  }
  enabled_ = true;
  kick();
}

void Watchdog::kick() { reg32(IWDG::BASE) = IWDG::KR_RELOAD; }

void init_pins() {
  set_mode(GPIO::GPIOD_BASE, static_cast<unsigned>(Pin::HeartbeatLed), 1);
  set_mode(GPIO::GPIOD_BASE, static_cast<unsigned>(Pin::LoopActive), 1);
}

void set_pin(Pin pin, bool on) {
  reg32(GPIO::GPIOD_BASE + BSRR) =
      1u << (static_cast<unsigned>(pin) + (on ? 0 : 16));
}

bool take_watchdog_reset_flag() {
  volatile uint32_t &csr = reg32(RCC::BASE + 0x74);
  const bool watchdog = csr & RCC::CSR_IWDGRSTF;
  csr |= RCC::CSR_RMVF;
  return watchdog;
}

void start_cycle_counter() {
  reg32(0xE000EDFC) |= 1u << 24; // enable the trace unit
  reg32(0xE0001004) = 0;
  reg32(0xE0001000) |= 1u;
}

uint32_t cycles() { return reg32(0xE0001004); }

} // namespace target
