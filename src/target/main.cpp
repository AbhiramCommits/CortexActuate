/* Firmware: the 1 kHz control task and a low-priority report task. */
#include "drivers.hpp"

#include <FreeRTOS.h>
#include <node_app.hpp>
#include <task.h>

namespace {

constexpr uint32_t CYCLES_PER_US = configCPU_CLOCK_HZ / 1'000'000;
constexpr uint32_t WATCHDOG_MS = 20;
constexpr uint32_t REPORT_MS = 100;
constexpr uint32_t WARMUP_LOOPS = 10; // not counted in the timing figures

target::Can can;
target::Uart uart;
target::Watchdog watchdog;
NodeApp app;

struct Report {
  uint32_t loops, state, faults;
  uint32_t period_min, period_max, busy_max; // CPU cycles
};
Report report{0, 0, 0, UINT32_MAX, 0, 0};

StaticTask_t control_tcb, report_tcb;
StackType_t control_stack[384], report_stack[256];
TaskHandle_t control_task, report_task;

void run_control(void *) {
  uint64_t time_cycles = 0;
  uint32_t last = target::cycles();
  TickType_t wake = xTaskGetTickCount();
  watchdog.enable(WATCHDOG_MS);
  for (;;) {
    xTaskDelayUntil(&wake, 1);
    const uint32_t begin = target::cycles();
    target::set_pin(target::Pin::LoopActive, true);
    const uint32_t period = begin - last;
    last = begin;
    time_cycles += period;
    const uint64_t now_us = time_cycles / CYCLES_PER_US;

    hal::CanFrame frame;
    while (can.receive(frame))
      app.on_frame(frame, now_us);
    if (app.step(now_us))
      can.send(app.status_frame(now_us));
    watchdog.kick();

    target::set_pin(target::Pin::LoopActive, false);
    const uint32_t busy = target::cycles() - begin;
    taskENTER_CRITICAL();
    report.loops = app.loops();
    report.state = static_cast<uint32_t>(app.node().state());
    report.faults = app.node().faults();
    if (app.loops() > WARMUP_LOOPS) {
      if (period < report.period_min)
        report.period_min = period;
      if (period > report.period_max)
        report.period_max = period;
      if (busy > report.busy_max)
        report.busy_max = busy;
    }
    taskEXIT_CRITICAL();
  }
}

void print(const char *text) {
  size_t len = 0;
  while (text[len])
    ++len;
  uart.write(reinterpret_cast<const uint8_t *>(text), len);
}

// printf() would bring in malloc().
void print(const char *name, uint32_t value) {
  char digits[11];
  char *p = digits + sizeof digits - 1;
  *p = '\0';
  do {
    *--p = static_cast<char>('0' + value % 10);
    value /= 10;
  } while (value);
  print(name);
  print(p);
}

void run_report(void *) {
  TickType_t wake = xTaskGetTickCount();
  bool led = false;
  for (;;) {
    xTaskDelayUntil(&wake, REPORT_MS);
    target::set_pin(target::Pin::HeartbeatLed, led = !led);
    taskENTER_CRITICAL();
    const Report r = report;
    taskEXIT_CRITICAL();
    print("loops=", r.loops);
    print(" state=", r.state);
    print(" faults=", r.faults);
    print(" period_min=", r.period_min);
    print(" period_max=", r.period_max);
    print(" busy_max=", r.busy_max);
    print(" can_dropped=", can.dropped());
    // Bytes never used so far
    print(" control_stack_free=",
          uxTaskGetStackHighWaterMark(control_task) * sizeof(StackType_t));
    print(" report_stack_free=",
          uxTaskGetStackHighWaterMark(report_task) * sizeof(StackType_t));
    print("\r\n");
  }
}

} // namespace

int main() {
  const bool after_watchdog_reset = target::take_watchdog_reset_flag();
  target::init_pins();
  target::start_cycle_counter();
  uart.init();
  can.init();
  print(after_watchdog_reset ? "\r\nCortexActuate: watchdog reset\r\n"
                             : "\r\nCortexActuate: start\r\n");
  app.start(0, after_watchdog_reset);
  control_task =
      xTaskCreateStatic(run_control, "control", std::size(control_stack),
                        nullptr, 3, control_stack, &control_tcb);
  report_task = xTaskCreateStatic(run_report, "report", std::size(report_stack),
                                  nullptr, 1, report_stack, &report_tcb);
  vTaskStartScheduler();
  fatal_error();
}

// Interrupts off and no more watchdog kicks: the watchdog resets the chip, and
// the node then starts in SAFE_STATE.
extern "C" void fatal_error(void) {
  taskDISABLE_INTERRUPTS();
  for (;;) {
  }
}

extern "C" void vApplicationStackOverflowHook(TaskHandle_t, char *) {
  fatal_error();
}

// The HAL classes have virtual destructors, whose deleting versions refer to
// operator delete. Nothing is ever allocated, so this keeps free() out.
void operator delete(void *) noexcept { fatal_error(); }
void operator delete(void *, size_t) noexcept { fatal_error(); }
