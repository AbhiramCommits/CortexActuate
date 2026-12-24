/* Software-in-the-loop: replays a CAN trace through the firmware's application
 * code in simulated time, one step per millisecond. */
#include "trace.hpp"

#include <hal/sim.hpp>
#include <iomanip>
#include <iostream>
#include <telemetry_format.hpp>

namespace {

constexpr uint64_t LOOP_US = 1000;

int16_t fixed(float value) { return static_cast<int16_t>(value * 256.0f); }

int run(int argc, char *argv[]) {
  std::string trace_file = "sil/traces/nominal_drive.csv";
  std::string telemetry_file, status_file;
  int expect_state = -1;
  long expect_faults = -1;
  for (int i = 1; i < argc; i += 2) {
    const std::string arg = argv[i];
    if (i + 1 == argc)
      throw std::runtime_error("missing value for " + arg);
    const std::string value = argv[i + 1];
    if (arg == "--trace")
      trace_file = value;
    else if (arg == "--telemetry")
      telemetry_file = value;
    else if (arg == "--status")
      status_file = value;
    else if (arg == "--expect-state")
      expect_state = std::stoi(value);
    else if (arg == "--expect-faults")
      expect_faults = std::stol(value, nullptr, 0);
    else
      throw std::runtime_error("unknown option " + arg);
  }

  const auto frames = load_trace(trace_file);
  if (frames.empty())
    throw std::runtime_error("no frames in " + trace_file);

  hal::SimClock clock;
  hal::SimCanBus can;
  NodeApp app;
  std::vector<TelemetryRecord> telemetry;
  app.start(clock.micros());

  size_t next = 0;
  const uint64_t end_us = frames.back().timestamp_us;
  NodeState state = app.node().state();
  for (; clock.micros() <= end_us; clock.advance_us(LOOP_US)) {
    const uint64_t now = clock.micros();
    while (next < frames.size() && frames[next].timestamp_us <= now)
      can.inject_frame(frames[next++]);
    hal::CanFrame frame;
    while (can.receive(frame))
      app.on_frame(frame, now);
    if (app.step(now))
      can.send(app.status_frame(now));

    TelemetryRecord rec{};
    rec.loop_count = app.loops();
    rec.timestamp_us = now;
    rec.setpoint_fixed = fixed(app.node().setpoint());
    rec.feedback_fixed = fixed(app.feedback());
    rec.output_fixed = fixed(app.node().output());
    rec.state = static_cast<uint8_t>(app.node().state());
    rec.fault_bitmask = app.node().faults();
    telemetry.push_back(rec);
    if (app.node().state() != state) {
      state = app.node().state();
      std::cout << "t=" << now / 1000 << " ms: state "
                << static_cast<int>(state) << ", faults 0x" << std::hex
                << app.node().faults() << std::dec << "\n";
    }
  }

  if (!telemetry_file.empty()) {
    std::ofstream out(telemetry_file, std::ios::binary);
    for (const auto &rec : telemetry)
      out.write(reinterpret_cast<const char *>(&rec), sizeof(rec));
  }
  if (!status_file.empty()) {
    std::ofstream out(status_file);
    out << "timestamp_us,id,dlc,payload_hex\n" << std::setfill('0');
    for (const auto &sent : can.tx_log()) {
      out << std::dec << sent.timestamp_us << ",0x" << std::hex << sent.id
          << ",8,";
      for (const uint8_t byte : unpack(sent))
        out << std::setw(2) << static_cast<int>(byte);
      out << "\n";
    }
  }

  std::cout << trace_file << ": " << frames.size() << " frames, " << app.loops()
            << " loops, final state " << static_cast<int>(state)
            << ", faults 0x" << std::hex << app.node().faults() << std::dec
            << "\n";
  if ((expect_state >= 0 && expect_state != static_cast<int>(state)) ||
      (expect_faults >= 0 &&
       static_cast<uint32_t>(expect_faults) != app.node().faults())) {
    std::cerr << "expected state " << expect_state << ", faults 0x" << std::hex
              << expect_faults << "\n";
    return 1;
  }
  return 0;
}

} // namespace

int main(int argc, char *argv[]) {
  try {
    return run(argc, argv);
  } catch (const std::exception &e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;
  }
}
