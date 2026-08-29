#!/usr/bin/env python3
"""Validate a persistent_screencap_ctl response and extract its packed pixels."""

from __future__ import annotations

import argparse
import json
from pathlib import Path

from psc_response import ACTION_CAPTURE, ACTION_PING, decode, validate_capture, validate_ping


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("response", type=Path, help="Binary PSC1 response")
    parser.add_argument("--output", type=Path, help="Output packed RGBA/RGBX file")
    args = parser.parse_args()

    response = decode(args.response.read_bytes())
    if response.action == ACTION_CAPTURE:
        validate_capture(response)
    elif response.action == ACTION_PING:
        validate_ping(response)
        if args.output:
            parser.error("--output is only valid for capture responses")
    else:
        raise ValueError(f"unsupported response action: {response.action}")
    metadata = {
        "status": response.status,
        "action": response.action,
        "request_id": response.request_id,
        "width": response.width,
        "height": response.height,
        "stride_pixels": response.stride_pixels,
        "pixel_format": response.pixel_format,
        "dataspace": response.dataspace,
        "payload_bytes": len(response.payload),
        "queue_wait_ms": response.queue_wait_ns / 1_000_000,
        "capture_ms": response.capture_ns / 1_000_000,
        "copy_ms": response.copy_ns / 1_000_000,
        "total_ms": response.total_ns / 1_000_000,
    }
    if args.output and response.action == ACTION_CAPTURE:
        args.output.write_bytes(response.payload)
        metadata["output"] = str(args.output)
    print(json.dumps(metadata, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
