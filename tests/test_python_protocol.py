#!/usr/bin/env python3
"""PSC1 Python decoder regression tests."""

from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from psc_response import HEADER, decode, validate_capture, validate_ping  # noqa: E402


class ProtocolTest(unittest.TestCase):
    def response(self, payload: bytes, *, payload_size: int | None = None) -> bytes:
        encoded = HEADER.pack(
            b"PSC1",
            1,
            0,
            1,
            0,
            42,
            HEADER.size,
            len(payload) if payload_size is None else payload_size,
            2,
            1,
            2,
            1,
            0,
            5,
            10,
            20,
            30,
            0,
            0,
        )
        return encoded + payload

    def test_decode_and_validate_capture(self) -> None:
        response = decode(self.response(bytes(2 * 1 * 4)))
        validate_capture(response)
        self.assertEqual(42, response.request_id)
        self.assertEqual(8, len(response.payload))

    def test_rejects_truncated_payload(self) -> None:
        with self.assertRaisesRegex(ValueError, "truncated"):
            decode(self.response(b"short", payload_size=100))

    def test_rejects_trailing_bytes(self) -> None:
        with self.assertRaisesRegex(ValueError, "trailing"):
            decode(self.response(bytes(8)) + b"extra")

    def test_decode_and_validate_ping(self) -> None:
        encoded = HEADER.pack(
            b"PSC1", 1, 0, 2, 0, 43, HEADER.size, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        )
        response = decode(encoded)
        validate_ping(response)
        self.assertEqual(43, response.request_id)

    def test_capture_validator_rejects_ping_action(self) -> None:
        encoded = bytearray(self.response(bytes(8)))
        struct.pack_into("<H", encoded, 8, 2)
        with self.assertRaisesRegex(ValueError, "capture action"):
            validate_capture(decode(bytes(encoded)))


if __name__ == "__main__":
    unittest.main()
