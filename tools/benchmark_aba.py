#!/usr/bin/env python3
"""Run a same-scene system/persistent/system (A-B-A) latency comparison."""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path

from benchmark import adb_prefix, execute, summary, validate_system_raw
from psc_response import decode, validate_capture


def content_evidence(payload: bytes) -> dict[str, object]:
    sample = payload[::4096]
    if not sample or len(set(sample)) < 2:
        raise ValueError("frame content sample is empty or uniform")
    return {
        "sha256": hashlib.sha256(payload).hexdigest(),
        "sampled_unique_values": len(set(sample)),
    }


def run_system(command: list[str], count: int, warmup: int, timeout: float) -> dict:
    host: list[float] = []
    evidence: dict[str, object] | None = None
    geometry: tuple[int, int, int] | None = None
    for index in range(warmup + count):
        data, host_ms = execute(command, timeout)
        validate_system_raw(data)
        width, height, pixel_format = struct.unpack_from("<III", data)
        header_size = 16 if len(data) == width * height * 4 + 16 else 12
        current_geometry = (width, height, pixel_format)
        if geometry is not None and current_geometry != geometry:
            raise ValueError("system screencap geometry changed during phase")
        geometry = current_geometry
        if index >= warmup:
            host.append(host_ms)
            if evidence is None:
                evidence = content_evidence(data[header_size:])
    return {
        "host": summary(host),
        "geometry": {
            "width": geometry[0],
            "height": geometry[1],
            "pixel_format": geometry[2],
        },
        "first_frame": evidence,
    }


def run_persistent(command: list[str], count: int, warmup: int,
                   timeout: float) -> dict:
    host: list[float] = []
    queue: list[float] = []
    capture: list[float] = []
    copy: list[float] = []
    total: list[float] = []
    evidence: dict[str, object] | None = None
    geometry: tuple[int, int, int] | None = None
    for index in range(warmup + count):
        encoded, host_ms = execute(command, timeout)
        response = decode(encoded)
        validate_capture(response)
        current_geometry = (response.width, response.height, response.pixel_format)
        if geometry is not None and current_geometry != geometry:
            raise ValueError("persistent capture geometry changed during phase")
        geometry = current_geometry
        if index >= warmup:
            host.append(host_ms)
            queue.append(response.queue_wait_ns / 1_000_000)
            capture.append(response.capture_ns / 1_000_000)
            copy.append(response.copy_ns / 1_000_000)
            total.append(response.total_ns / 1_000_000)
            if evidence is None:
                evidence = content_evidence(response.payload)
    return {
        "host": summary(host),
        "queue_wait": summary(queue),
        "surface_capture": summary(capture),
        "hardwarebuffer_copy": summary(copy),
        "service_total": summary(total),
        "geometry": {
            "width": geometry[0],
            "height": geometry[1],
            "pixel_format": geometry[2],
        },
        "first_frame": evidence,
    }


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
    system_command = prefix + ["exec-out", "screencap"]
    persistent_command = prefix + [
        "exec-out", args.ctl, "--socket", args.socket,
    ]
    result = {
        "scenario": {
            "sequence": ["system_a1", "persistent_b", "system_a2"],
            "serial": args.serial,
            "count_per_phase": args.count,
            "warmup_per_phase": args.warmup,
            "system_command": system_command,
            "persistent_command": persistent_command,
        },
        "system_a1": run_system(system_command, args.count, args.warmup, args.timeout),
        "persistent_b": run_persistent(
            persistent_command, args.count, args.warmup, args.timeout),
        "system_a2": run_system(system_command, args.count, args.warmup, args.timeout),
    }
    geometries = {
        (
            result[phase]["geometry"]["width"],
            result[phase]["geometry"]["height"],
            result[phase]["geometry"]["pixel_format"],
        )
        for phase in ("system_a1", "persistent_b", "system_a2")
    }
    if len(geometries) != 1:
        raise ValueError(f"A-B-A geometry mismatch: {geometries}")

    rendered = json.dumps(result, ensure_ascii=False, indent=2)
    print(rendered)
    if args.json:
        args.json.write_text(rendered + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
