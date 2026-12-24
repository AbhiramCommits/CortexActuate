# CortexActuate

Firmware for an actuator control node on a CAN bus, for the STM32F407 (Cortex-M4). It receives setpoints, runs a 1 kHz PID loop under FreeRTOS, and ramps its output to zero when something goes wrong.
The same application code runs in a software-in-the-loop (SIL) simulation, where recorded CAN traces are replayed in simulated time.
The drivers are written against the registers, without a vendor library, and nothing is allocated at run time.

Environment: Renode 1.17.1's STM32F407 model, GCC and newlib from Ubuntu 24.04, FreeRTOS 11.3.3. The firmware has not run on a real board.

## How it works

```
CAN frames -> interrupt -> queue -> control task, 1 kHz -> status frame, 100 Hz
                                      |  NodeApp (shared with the SIL)
                                      |    ControlNode: PID, state machine, fault checks
                                      |    SimPlant: simulated actuator and sensor
                                    report task, 10 Hz -> UART line, LED
```

| State | Output | Leaves when |
|---|---|---|
| SELF_TEST | 0 | the first valid command arrives |
| ACTIVE | PID | any fault is raised |
| DEGRADED | ramps to 0 over 100 ms | the ramp ends |
| SAFE_STATE | 0 | power cycle |

[docs/FAULT_CODES.md](docs/FAULT_CODES.md) lists the faults. The hardware watchdog resets the chip if the control loop stops for about 20 ms, and the node then starts in SAFE_STATE.

## Results: simulation

`ctest` runs 42 unit tests and replays each trace, checking its final state and faults.

| Trace | What happens | Fault | DEGRADED at | SAFE_STATE at |
|---|---|---|---|---|
| `nominal_drive` | 30 s of commands, setpoint 0 to 50 | none | - | - |
| `heartbeat_dropout` | no commands from 15 to 16 s | 0x01 heartbeat | 15.091 s | 15.191 s |
| `sensor_glitch` | sensor jumps by 20 units at 10.005 s | 0x04 rate | 10.005 s | 10.105 s |
| `corrupt_crc` | wrong checksum at 10 s | 0x10 CRC | 10.000 s | 10.100 s |
| `missing_command` | command at 10 s is missing | 0x20 sequence | 10.010 s | 10.110 s |

## Results: firmware in the emulator

The compiled image runs in Renode. Each trace goes into the emulated CAN controller, and the status frames that come back are compared with the simulation's ([results/emulated_target.json](results/emulated_target.json)).

| Check | Result |
|---|---|
| Order of states and faults | same as the simulation in all 5 traces |
| Status frames with a different state | 2 of 10,700 (SAFE_STATE seen one frame later in two traces) |
| Largest difference in output / feedback | 0.102 / 0.004 units |
| CAN frames dropped | 0 |
| CPU stopped while ACTIVE | watchdog reset, then SAFE_STATE with zero output |

| Figure | Value |
|---|---|
| Flash / RAM | 10,300 / 4,288 bytes |
| Stack never used | control task 1,148 of 1,536 bytes, report task 864 of 1,024 |
| Loop period, emulated | 998.62 to 1001.25 µs |
| Longest loop, emulated | 7.38 µs |

Renode executes a fixed number of instructions per second. It does not model flash wait states or instructions that take several cycles, so the last two rows are not timing measurements of the chip.

## Validated and not validated

- Validated in the emulator: startup and clock setup, both FreeRTOS tasks, CAN receive and transmit registers, UART, the watchdog reset, and fault latching.
- Not validated: anything electrical, the CAN bit timing on a real bus, real loop timing and jitter, and the accuracy of the watchdog's oscillator.
- Renode does not report the watchdog as the cause of a reset. The test script sets that bit, so reading it is untested on hardware.

## How to run

All tools are in one container image:

```bash
docker build -t cortexactuate emulation
docker run --rm -v "$PWD:/src" -w /src cortexactuate make check
```

`make check` builds both targets, runs the tests and traces, runs the firmware in Renode, and checks the limits in `budgets.toml`. `make help` lists the single steps.

On an STM32F407 Discovery board (not tried yet), flash `build-arm/cortexactuate.bin` at 0x08000000. CAN is on PD0/PD1 and needs a transceiver, the UART is on PA2 at 115200 baud, LED PD12 blinks, and PD13 is high while the control loop runs.

## Limitations

- There is no sensor or actuator driver. The firmware controls the same simulated actuator as the SIL.
- The redundant-sensor fault (0x08) is defined but never raised.
- The PID gains are chosen for the simulated actuator.
- This is not a certified safety design.

## License

MIT
