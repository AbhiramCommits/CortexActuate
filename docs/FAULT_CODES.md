# Fault codes

Byte 1 of the status frame (CAN ID 0x180) and `fault_bitmask` in the telemetry hold these bits. They stay set until a power cycle.

| Bit | Name | Raised when | Latest detection |
|---|---|---|---|
| 0x01 | HEARTBEAT_TIMEOUT | no valid command for more than 100 ms | next loop (1 ms) |
| 0x02 | SENSOR_OUT_OF_RANGE | feedback outside -100 to 100 | next loop |
| 0x04 | SENSOR_RATE_EXCEEDED | feedback changes faster than 50 units/s | next loop |
| 0x08 | REDUNDANT_DISAGREEMENT | reserved, never raised | - |
| 0x10 | BAD_CRC | wrong checksum, or a frame too short to have one | when the frame is handled |
| 0x20 | BAD_SEQUENCE | the command counter did not go up by one | when the frame is handled |
| 0x40 | OUTPUT_SATURATED | output at 99% of its limit or more for 10 loops | tenth loop |
| 0x80 | WATCHDOG_FAULT | more than 5 ms between two loops, or the watchdog reset the chip | next loop, or after the restart |

## Reaction

1. Any fault in ACTIVE moves the node to DEGRADED. Commands are ignored from then on.
2. The output ramps linearly to zero over 100 ms.
3. The node enters SAFE_STATE and holds zero output until a power cycle.

After a watchdog reset the node starts in SAFE_STATE directly.

## Command frame (CAN ID 0x100)

| Byte | Content |
|---|---|
| 0 | 0x64 |
| 1 | reserved |
| 2 | setpoint x 2 |
| 3 | counter, one higher in each command, wraps at 255 |
| 4 | CRC-8 of bytes 0 to 3 (polynomial 0x07, initial value 0xFF) |

## Status frame (CAN ID 0x180, every 10 ms)

| Byte | Content |
|---|---|
| 0 | state: 1 SELF_TEST, 2 ACTIVE, 3 DEGRADED, 4 SAFE_STATE |
| 1 | fault bits |
| 2 | setpoint x 2 |
| 3 | counter |
| 4-5 | feedback x 256, signed, high byte first |
| 6-7 | output x 256, signed, high byte first |
