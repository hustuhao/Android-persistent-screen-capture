#!/usr/bin/env python3
"""Decode PSC1 responses using only the Python standard library."""

from __future__ import annotations

import dataclasses
import struct


HEADER = struct.Struct("<4sHHHHIIQIIIIIQQQQII")
MAGIC = b"PSC1"
VERSION = 1
STATUS_OK = 0
ACTION_CAPTURE = 1
ACTION_PING = 2
MAX_ERROR_SIZE = 4096
MAX_PAYLOAD_SIZE = 256 * 1024 * 1024


@dataclasses.dataclass(frozen=True)
class Response:
    status: int
    action: int
    request_id: int
    width: int
    height: int
    stride_pixels: int
    pixel_format: int
    dataspace: int
    queue_wait_ns: int
    capture_ns: int
    copy_ns: int
    total_ns: int
    error: str
    payload: bytes


def decode(data: bytes) -> Response:
    if len(data) < HEADER.size:
        raise ValueError(f"response is shorter than {HEADER.size} bytes")
    (
        magic,
        version,
        status,
        action,
        _reserved,
        request_id,
        header_size,
        payload_size,
        width,
        height,
        stride_pixels,
        pixel_format,
        dataspace,
        queue_wait_ns,
        capture_ns,
        copy_ns,
        total_ns,
        error_size,
        _reserved2,
    ) = HEADER.unpack_from(data)
    if magic != MAGIC:
        raise ValueError(f"unexpected magic: {magic!r}")
    if version != VERSION:
        raise ValueError(f"unsupported version: {version}")
    if header_size < HEADER.size or header_size > len(data):
        raise ValueError(f"invalid header size: {header_size}")
    if error_size > MAX_ERROR_SIZE or payload_size > MAX_PAYLOAD_SIZE:
        raise ValueError("response exceeds PSC1 limits")
    body_size = error_size + payload_size
    if body_size > len(data) - header_size:
        raise ValueError("truncated response body")
    if header_size + body_size != len(data):
        raise ValueError("response contains trailing bytes")
    error_start = header_size
    payload_start = error_start + error_size
    error = data[error_start:payload_start].decode("utf-8", errors="replace")
    payload = data[payload_start:]
    return Response(
        status=status,
        action=action,
        request_id=request_id,
        width=width,
        height=height,
        stride_pixels=stride_pixels,
        pixel_format=pixel_format,
        dataspace=dataspace,
        queue_wait_ns=queue_wait_ns,
        capture_ns=capture_ns,
        copy_ns=copy_ns,
        total_ns=total_ns,
        error=error,
        payload=payload,
    )


def bytes_per_pixel(pixel_format: int) -> int:
    # Android PixelFormat constants used by screencap/GraphicBuffer.
    return {1: 4, 2: 4, 3: 3, 4: 2, 5: 4}.get(pixel_format, 0)


def validate_capture(response: Response) -> None:
    if response.status != STATUS_OK:
        raise ValueError(f"capture failed with status={response.status}: {response.error}")
    if response.action != ACTION_CAPTURE:
        raise ValueError(f"expected capture action, got {response.action}")
    if response.width <= 0 or response.height <= 0:
        raise ValueError("capture dimensions must be positive")
    bpp = bytes_per_pixel(response.pixel_format)
    if bpp != 4:
        raise ValueError(f"expected a 4-byte pixel format, got {response.pixel_format}")
    expected = response.width * response.height * bpp
    if len(response.payload) != expected:
        raise ValueError(f"payload size {len(response.payload)} != expected {expected}")
    if response.stride_pixels != response.width:
        raise ValueError("wire payload must not contain GraphicBuffer stride padding")


def validate_ping(response: Response) -> None:
    if response.status != STATUS_OK:
        raise ValueError(f"ping failed with status={response.status}: {response.error}")
    if response.action != ACTION_PING:
        raise ValueError(f"expected ping action, got {response.action}")
    if response.payload or response.error:
        raise ValueError("successful ping must not contain a response body")
