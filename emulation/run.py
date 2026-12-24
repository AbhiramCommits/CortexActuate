#!/usr/bin/env python3
"""Run the firmware image in Renode's STM32F407 model and compare it with the SIL.

Every trace is played into the emulated CAN controller. The status frames the
firmware sends are compared with the ones the simulation sends for the same trace.
A last run stops the CPU to see the watchdog reset the chip.
"""

import argparse
import csv
import json
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
START_US = 200_000  # the trace starts this long after power-on
STATES = ["INIT", "SELF_TEST", "ACTIVE", "DEGRADED", "SAFE_STATE"]
CYCLES_PER_US = 168

SETUP = """
mach create
machine LoadPlatformDescription @{root}/emulation/board.repl
include @{root}/emulation/replay.py
macro reset
\"\"\"
    sysbus LoadELF @{elf}
    {after_reset}
\"\"\"
runMacro $reset
usart2 CreateFileBackend @{folder}/uart.txt true
record_can
play_trace "{trace}" {start}
"""
# Renode 1.17.1 does not report the watchdog as the reset cause (RCC_CSR, bit 29).
WATCHDOG_FLAG = 'sysbus SetHookAfterPeripheralRead rcc "value = value | (1 << 29) if offset == 0x74 else value"'


def emulate(args, folder, trace, commands):
    script = Path(folder, "run.resc")
    setup = SETUP.format(root=ROOT, elf=args.elf.resolve(), folder=folder, trace=trace,
                         start=START_US, after_reset="")
    script.write_text(setup + "\n".join(commands) + f'\nsave_can "{folder}/can.csv"\nquit\n')
    done = subprocess.run([args.renode, "--disable-xwt", "--console", "--plain", "-e", f"include @{script}"],
                          capture_output=True, text=True, timeout=600)
    if "error executing command" in done.stdout or not Path(folder, "can.csv").exists():
        sys.exit(f"Renode failed:\n{done.stdout[-3000:]}\n{done.stderr[-2000:]}")
    return read_status(Path(folder, "can.csv")), Path(folder, "uart.txt").read_text()


def read_status(path):
    frames = []
    for row in csv.DictReader(open(path)):
        assert int(row["id"], 16) == 0x180, row
        b = bytes.fromhex(row["payload_hex"])
        frames.append({
            "us": int(row["timestamp_us"]), "state": b[0], "faults": b[1], "setpoint": b[2] / 2,
            "feedback": int.from_bytes(b[4:6], "big", signed=True) / 256,
            "output": int.from_bytes(b[6:8], "big", signed=True) / 256,
        })
    return frames


def changes(frames, offset=0):
    """[milliseconds, state, faults] each time state or faults change."""
    out = []
    for f in frames:
        now = [STATES[f["state"]], f"0x{f['faults']:02x}"]
        if not out or out[-1][1:] != now:
            out.append([round((f["us"] - offset) / 1000), *now])
    return out


def same_changes(sil, target):
    """The same states and faults in the same order, at most one status period (and
    the 1 ms loop) apart. The firmware measures time, so a limit of exactly 100 ms
    can be reached one loop later than in the simulation."""
    return [c[1:] for c in sil] == [c[1:] for c in target] and all(
        abs(s[0] - t[0]) <= 11 for s, t in zip(sil, target))


def last_report(uart):
    lines = [line for line in uart.splitlines() if "report_stack_free=" in line]
    return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", lines[-1])}


def run_trace(args, trace):
    with tempfile.TemporaryDirectory() as folder:
        sil_csv = Path(folder, "sil.csv")
        subprocess.run([args.sil, "--trace", trace, "--status", sil_csv], check=True, capture_output=True)
        sil = read_status(sil_csv)
        seconds = (sil[-1]["us"] + START_US) / 1e6 + 0.02
        target, uart = emulate(args, folder, trace, [f'emulation RunFor "{seconds:.3f}"'])
    # The frames of the two sides are 10 ms apart, so match each to the nearest.
    first = min(range(len(target)), key=lambda i: abs(target[i]["us"] - START_US))
    pairs = list(zip(sil, target[first:]))
    assert len(pairs) == len(sil), "the firmware sent too few status frames"
    report = last_report(uart)
    result = {
        "status_frames_compared": len(pairs),
        "frames_with_another_state_or_fault": sum(
            (s["state"], s["faults"]) != (t["state"], t["faults"]) for s, t in pairs),
        "largest_difference": {
            key: round(max(abs(s[key] - t[key]) for s, t in pairs), 3)
            for key in ("setpoint", "feedback", "output")},
        "sil_changes": changes(sil),
        "target_changes": changes([t for _, t in pairs], START_US),
        "can_frames_dropped": report["can_dropped"],
    }
    return result, report


def run_watchdog(args):
    """Stop the CPU two seconds in, then let it run again after the reset."""
    with tempfile.TemporaryDirectory() as folder:
        trace = ROOT / "sil/traces/nominal_drive.csv"
        frames, uart = emulate(args, folder, trace, [
            'emulation RunFor "2"',
            f"macro reset\n\"\"\"\n    sysbus LoadELF @{args.elf.resolve()}\n    {WATCHDOG_FLAG}\n\"\"\"",
            "cpu IsHalted true", 'emulation RunFor "0.1"', "cpu IsHalted false",
            'emulation RunFor "1"'])
    before = [f for f in frames if f["us"] < 2_000_000]
    after = [f for f in frames if f["us"] >= 2_000_000]
    return {
        "cpu_stopped_at_ms": 2000,
        "state_before": STATES[before[-1]["state"]],
        "restarted_by_watchdog": uart.count("watchdog reset") == 1,
        "first_status_after_ms": round(after[0]["us"] / 1000) if after else None,
        "states_after": sorted({STATES[f["state"]] for f in after}),
        "largest_output_after": max((abs(f["output"]) for f in after), default=None),
    }


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", type=Path, default=ROOT / "build-arm/cortexactuate.elf")
    p.add_argument("--sil", type=Path, default=ROOT / "build-host/cortexactuate_sil")
    p.add_argument("--renode", default="renode")
    p.add_argument("--jobs", type=int, default=2)
    p.add_argument("--out", type=Path, default=ROOT / "results/emulated_target.json")
    args = p.parse_args()

    traces = sorted((ROOT / "sil/traces").glob("*.csv"))
    with ThreadPoolExecutor(args.jobs) as pool:
        watchdog = pool.submit(run_watchdog, args)
        runs = dict(zip([t.stem for t in traces], pool.map(lambda t: run_trace(args, t), traces)))
        watchdog = watchdog.result()

    size = subprocess.run(["arm-none-eabi-size", args.elf], check=True, capture_output=True, text=True)
    text, data, bss = map(int, size.stdout.splitlines()[1].split()[:3])
    reports = [report for _, report in runs.values()]
    result = {
        "environment": "Renode 1.17.1, STM32F407 model at 168 million instructions per second. Not a real board.",
        "size_bytes": {"flash": text + data, "ram": data + bss},
        "traces": {name: r for name, (r, _) in runs.items()},
        "watchdog": watchdog,
        "loop_timing_emulated_us": {
            "loops": sum(r["loops"] for r in reports),
            "period_min": round(min(r["period_min"] for r in reports) / CYCLES_PER_US, 2),
            "period_max": round(max(r["period_max"] for r in reports) / CYCLES_PER_US, 2),
            "busy_max": round(max(r["busy_max"] for r in reports) / CYCLES_PER_US, 2),
        },
        "stack_bytes_never_used": {
            "control": min(r["control_stack_free"] for r in reports),
            "report": min(r["report_stack_free"] for r in reports),
        },
    }
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))

    ok = all(same_changes(r["sil_changes"], r["target_changes"]) and r["can_frames_dropped"] == 0
             for r, _ in runs.values())
    ok &= watchdog["restarted_by_watchdog"] and watchdog["states_after"] == ["SAFE_STATE"]
    ok &= watchdog["largest_output_after"] == 0
    sys.exit(0 if ok else "the emulated target does not match the simulation")


if __name__ == "__main__":
    main()
