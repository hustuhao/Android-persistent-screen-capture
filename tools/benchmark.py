#!/usr/bin/env python3
"""Compare the persistent backend with Android's one-shot raw screencap."""

from __future__ import annotations

import argparse
import json
import statistics
import struct
import subprocess
import time
from pathlib import Path
from typing import Sequence

from psc_response import decode, validate_capture


def percentile(values: Sequence[float], fraction: float) -> float:
    ordered = sorted(values)
    index = min(len(ordered) - 1, max(0, int((len(ordered) - 1) * fraction)))
    return ordered[index]


def summary(values: Sequence[float]) -> dict[str, float]:
    return {
        "count": len(values),
        "mean_ms": statistics.fmean(values),
        "p50_ms": percentile(values, 0.50),
        "p95_ms": percentile(values, 0.95),
        "p99_ms": percentile(values, 0.99),
        "max_ms": max(values),
    }


def adb_prefix(adb: str, serial: str | None) -> list[str]:
    command = [adb]
    if serial:
        command.extend(["-s", serial])
    return command


def execute(command: list[str], timeout: float) -> tuple[bytes, float]:
    started = time.perf_counter_ns()
    completed = subprocess.run(command, check=True, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, timeout=timeout)
    elapsed_ms = (time.perf_counter_ns() - started) / 1_000_000
    return completed.stdout, elapsed_ms


def validate_system_raw(data: bytes) -> None:
    if len(data) < 12:
        raise ValueError("system screencap response is shorter than 12 bytes")
    width, height, pixel_format = struct.unpack_from("<III", data)
    header_size = 16 if len(data) == width * height * 4 + 16 else 12
    if pixel_format not in (1, 2, 5):
        raise ValueError(f"unsupported system pixel format: {pixel_format}")
    if len(data) != width * height * 4 + header_size:
        raise ValueError("unexpected system raw payload size")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--serial")
    parser.add_argument("--ctl", default="/data/local/tmp/persistent_screencap_ctl")
    parser.add_argument("--socket", default="/data/local/tmp/persistent_screencap.sock")
    parser.add_argument("--count", type=int, default=50)
    parser.add_argument("--warmup", type=int, default=5)
    parser.add_argument("--timeout", type=float, default=10.0)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    if args.count < 1 or args.warmup < 0:
        parser.error("count must be positive and warmup must be non-negative")

    prefix = adb_prefix(args.adb, args.serial)
    persistent_command = prefix + ["exec-out", args.ctl, "--socket", args.socket]
    system_command = prefix + ["exec-out", "screencap"]

    persistent_host: list[float] = []
    persistent_queue: list[float] = []
    persistent_capture: list[float] = []
    persistent_copy: list[float] = []
    system_host: list[float] = []
    for index in range(args.warmup + args.count):
        encoded, host_ms = execute(persistent_command, args.timeout)
        response = decode(encoded)
        validate_capture(response)
        system_raw, system_ms = execute(system_command, args.timeout)
        validate_system_raw(system_raw)
        if index >= args.warmup:
            persistent_host.append(host_ms)
            persistent_queue.append(response.queue_wait_ns / 1_000_000)
            persistent_capture.append(response.capture_ns / 1_000_000)
            persistent_copy.append(response.copy_ns / 1_000_000)
            system_host.append(system_ms)

    result = {
        "scenario": {
            "serial": args.serial,
            "count": args.count,
            "warmup": args.warmup,
            "persistent_command": persistent_command,
            "system_command": system_command,
        },
        "persistent_host": summary(persistent_host),
        "persistent_queue_wait": summary(persistent_queue),
        "persistent_surface_capture": summary(persistent_capture),
        "persistent_graphicbuffer_copy": summary(persistent_copy),
        "system_screencap_host": summary(system_host),
    }
    rendered = json.dumps(result, ensure_ascii=False, indent=2)
    print(rendered)
    if args.json:
        args.json.write_text(rendered + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
