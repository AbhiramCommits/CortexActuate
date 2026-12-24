#!/usr/bin/env python3
"""Generate the CAN command traces in sil/traces/ (same output every time)."""

import csv
from pathlib import Path

COMMAND_ID = 0x100
SENSOR_OFFSET_ID = 0x7F0
PERIOD_US = 10_000  # 100 Hz


def crc8(data):
    """Polynomial 0x07, initial value 0xFF, as in include/command_frame.hpp."""
    crc = 0xFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07 if crc & 0x80 else crc << 1) & 0xFF
    return crc


def commands(count):
    """A setpoint that rises from 0 to 50 in 30 seconds."""
    rows = []
    for i in range(count):
        setpoint = min(i / 60.0, 50.0)
        body = bytes([0x64, 0x00, int(setpoint * 2), (i + 1) % 256])
        rows.append([i * PERIOD_US, COMMAND_ID, body + bytes([crc8(body), 0, 0, 0])])
    return rows


def corrupt_crc():
    rows = commands(2000)
    payload = bytearray(rows[1000][2])
    payload[4] ^= 0xFF
    rows[1000][2] = bytes(payload)
    return rows


def heartbeat_dropout():
    """No commands from 15 s to 16 s. The later ones must not wake the node up."""
    rows = commands(1600)
    for row in rows[1500:]:
        row[0] += 1_000_000
    return rows


def missing_command():
    rows = commands(2000)
    del rows[1000]
    return rows


def sensor_glitch():
    """The simulated sensor reads 20 units too high from 10.005 s on."""
    rows = commands(2000)
    rows.insert(1001, [10_005_000, SENSOR_OFFSET_ID, (20 * 256).to_bytes(2, "big")])
    return rows


TRACES = {
    "nominal_drive": commands(3000),
    "heartbeat_dropout": heartbeat_dropout(),
    "sensor_glitch": sensor_glitch(),
    "corrupt_crc": corrupt_crc(),
    "missing_command": missing_command(),
}

if __name__ == "__main__":
    folder = Path(__file__).resolve().parent.parent / "sil" / "traces"
    folder.mkdir(parents=True, exist_ok=True)
    for name, rows in TRACES.items():
        with open(folder / f"{name}.csv", "w", newline="") as f:
            writer = csv.writer(f, lineterminator="\n")
            writer.writerow(["timestamp_us", "id", "dlc", "payload_hex"])
            for time_us, can_id, payload in rows:
                writer.writerow([time_us, hex(can_id), len(payload), payload.hex()])
    print(f"wrote {len(TRACES)} traces to {folder}")
