/* Tests of the whole node: frames in, time passing, output and faults out. */
#include "../sil/trace.hpp"

#include <gtest/gtest.h>

namespace {

constexpr uint32_t bit(FaultCode code) { return static_cast<uint32_t>(code); }

std::array<uint8_t, 5> command(float setpoint, uint8_t seq) {
  std::array<uint8_t, 5> data{COMMAND_TYPE, 0,
                              static_cast<uint8_t>(setpoint * 2), seq, 0};
  data[4] = crc8(data.data(), 4);
  return data;
}

class NodeTest : public ::testing::Test {
protected:
  ControlNode node;
  uint64_t now = 0;
  uint8_t seq = 0;

  void SetUp() override { node.start(0); }

  bool send(float setpoint) {
    const auto data = command(setpoint, seq++);
    return node.on_command(data.data(), data.size(), now);
  }
  void run_ms(int ms, float feedback = 0.0f) {
    for (int i = 0; i < ms; ++i)
      node.step(feedback, now += 1000);
  }
  // Commands every 10 ms
  void drive_ms(int ms, float setpoint) {
    for (int t = 0; t < ms; t += 10) {
      ASSERT_TRUE(send(setpoint));
      run_ms(10);
    }
  }
};

} // namespace

TEST(Crc8, CheckValue) {
  const uint8_t text[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  EXPECT_EQ(crc8(text, sizeof text), 0xFB);
}

TEST_F(NodeTest, WaitsForTheFirstCommand) {
  run_ms(1000);
  EXPECT_EQ(node.state(), NodeState::SELF_TEST);
  EXPECT_EQ(node.output(), 0.0f);
  EXPECT_TRUE(send(10));
  EXPECT_EQ(node.state(), NodeState::ACTIVE);
}

TEST_F(NodeTest, SilenceTripsTheTimeoutWithoutAnyFrame) {
  drive_ms(500, 20);
  EXPECT_EQ(node.state(), NodeState::ACTIVE);
  run_ms(90); // 100 ms since the last command
  EXPECT_EQ(node.state(), NodeState::ACTIVE);
  run_ms(1);
  EXPECT_EQ(node.state(), NodeState::DEGRADED);
  EXPECT_EQ(node.faults(), bit(FaultCode::HEARTBEAT_TIMEOUT));
}

TEST_F(NodeTest, OutputRampsToZeroAndStaysThere) {
  drive_ms(500, 20);
  const float before = node.output();
  ASSERT_GT(before, 1.0f);
  run_ms(91);
  float last = node.output();
  for (int i = 0; i < 99; ++i) {
    run_ms(1);
    EXPECT_LT(node.output(), last);
    last = node.output();
  }
  EXPECT_NEAR(last, before * 0.01f, before * 0.005f);
  run_ms(1);
  EXPECT_EQ(node.state(), NodeState::SAFE_STATE);
  EXPECT_EQ(node.output(), 0.0f);
  EXPECT_FALSE(send(20)); // latched
  run_ms(100);
  EXPECT_EQ(node.state(), NodeState::SAFE_STATE);
  EXPECT_EQ(node.output(), 0.0f);
}

TEST_F(NodeTest, WrongChecksumIsReportedAsBadCrc) {
  drive_ms(100, 20);
  auto data = command(20, seq);
  data[4] ^= 0x01;
  EXPECT_FALSE(node.on_command(data.data(), data.size(), now));
  EXPECT_EQ(node.faults(), bit(FaultCode::BAD_CRC));
  EXPECT_EQ(node.faults(), 0x10u);
}

// A 4-byte frame has no checksum. The old code read one past the end.
TEST_F(NodeTest, ShortFrameIsRejectedWithoutReadingPastItsEnd) {
  drive_ms(100, 20);
  const auto data = command(20, seq);
  const std::vector<uint8_t> four(data.begin(), data.begin() + 4);
  EXPECT_FALSE(node.on_command(four.data(), four.size(), now));
  EXPECT_EQ(node.faults(), bit(FaultCode::BAD_CRC));
}

TEST_F(NodeTest, MissingCommandIsASequenceFault) {
  drive_ms(100, 20);
  ++seq;
  EXPECT_FALSE(send(20));
  EXPECT_EQ(node.faults(), bit(FaultCode::BAD_SEQUENCE));
}

TEST_F(NodeTest, SequenceWrapsAround) {
  drive_ms(3000, 0);
  EXPECT_EQ(node.state(), NodeState::ACTIVE);
}

TEST_F(NodeTest, SensorJumpIsARateFault) {
  drive_ms(100, 0);
  run_ms(1, 20.0f);
  EXPECT_EQ(node.faults(), bit(FaultCode::SENSOR_RATE_EXCEEDED));
}

TEST_F(NodeTest, LateLoopIsAWatchdogFault) {
  drive_ms(100, 20);
  now += 6000;
  node.step(0.0f, now);
  EXPECT_EQ(node.faults(), bit(FaultCode::WATCHDOG_FAULT));
}

TEST(Node, StaysSafeAfterAWatchdogReset) {
  ControlNode node;
  node.start(0, true);
  const auto data = command(20, 0);
  EXPECT_FALSE(node.on_command(data.data(), data.size(), 1000));
  node.step(0.0f, 1000);
  EXPECT_EQ(node.state(), NodeState::SAFE_STATE);
  EXPECT_EQ(node.faults(), bit(FaultCode::WATCHDOG_FAULT));
}

TEST(Trace, RoundTrip) {
  const auto frame = parse_trace_line("20000,0x100,8,6400000398000000");
  EXPECT_EQ(frame.timestamp_us, 20000u);
  EXPECT_EQ(frame.id, 0x100u);
  EXPECT_EQ(frame.dlc, 8);
  EXPECT_EQ(unpack(frame)[0], 0x64);
  EXPECT_EQ(unpack(frame)[4], 0x98);
  EXPECT_THROW(parse_trace_line("0,0x100,8,64000003"), std::runtime_error);
}
