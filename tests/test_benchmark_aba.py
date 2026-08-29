#!/usr/bin/env python3
"""A-B-A benchmark content gate tests."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from benchmark_aba import content_evidence  # noqa: E402


class ContentEvidenceTest(unittest.TestCase):
    def test_accepts_non_uniform_content(self) -> None:
        payload = bytes(4096) + bytes([1]) * 4096
        evidence = content_evidence(payload)
        self.assertEqual(64, len(evidence["sha256"]))

    def test_rejects_uniform_content(self) -> None:
        with self.assertRaisesRegex(ValueError, "uniform"):
            content_evidence(bytes(8192))


if __name__ == "__main__":
    unittest.main()
