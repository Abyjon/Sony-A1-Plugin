#!/usr/bin/env python3
"""Offline regression tests for the macOS wrapper (mac/a1_mac.py).

Same spirit as tools/test_repo.py: 100% offline, no camera or USB hardware.
ioreg / mount / diskutil and the clock are stubbed. Run:

    python -B mac/test_a1_mac.py
    python -BO mac/test_a1_mac.py

Importing the wrapper pulls in the project transport, so the mac requirements
(pyusb, libusb-package, pycryptodomex) must be importable to run these.
"""
from __future__ import annotations

import contextlib
import io
import os
import plistlib
import sys
import types
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import a1_mac  # noqa: E402

SONY = 0x054C
GiB = 1024 ** 3
MB = 1024 * 1024
NS = types.SimpleNamespace


class _FakeTime:
    """monotonic advances one "second" per call; sleep is a no-op so tests don't wait."""

    def __init__(self):
        self._t = 0.0

    def monotonic(self):
        self._t += 1.0
        return self._t

    def sleep(self, *_):
        pass


def _media(bsd, size=None):
    m = {"IOObjectClass": "IOMedia", "Whole": True, "BSD Name": bsd}
    if size is not None:
        m["Size"] = size
    return m


def _tree(medias, sony=True):
    nodes = [{"IOObjectClass": "IOUSBHostDevice", "idVendor": 0x05AC}]  # a non-Sony device
    if sony:
        nodes.append({"IOObjectClass": "IOUSBHostDevice", "idVendor": SONY, "idProduct": 0x0D1A,
                      "IORegistryEntryChildren": [
                          {"IOObjectClass": "IOUSBMassStorageDriverNub",
                           "IORegistryEntryChildren": medias}]})
    return nodes


def _fake_run(medias, mounts, sony=True, fail=None):
    mounts = dict(mounts)

    def run(argv, **_):
        tool = argv[0].rsplit("/", 1)[-1]
        if fail == tool:
            raise OSError("simulated failure")
        if tool == "ioreg":
            if fail == "ioreg_rc":
                return NS(returncode=1, stdout=b"")
            return NS(returncode=0, stdout=plistlib.dumps(_tree(medias, sony=sony)))
        if tool == "mount":
            if fail == "mount_rc":
                return NS(returncode=1, stdout="")
            return NS(returncode=0,
                      stdout="".join(f"/dev/{b} on {m} (msdos, local)\n" for b, m in mounts.items()))
        if tool == "diskutil":
            for b, m in list(mounts.items()):
                if m == argv[2]:
                    del mounts[b]
            return NS(returncode=0, stdout="")
        raise AssertionError(argv)
    return run


class MacWrapperTests(unittest.TestCase):
    def setUp(self):
        self._saved_run = a1_mac.subprocess.run
        self._saved_time = a1_mac.time
        a1_mac.time = _FakeTime()

    def tearDown(self):
        a1_mac.subprocess.run = self._saved_run
        a1_mac.time = self._saved_time

    def _use(self, medias, mounts, sony=True, fail=None):
        a1_mac.subprocess.run = _fake_run(medias, mounts, sony=sony, fail=fail)

    def _close_outcome(self):
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                a1_mac.close_camera_volumes()
            return "PROCEED"
        except RuntimeError as exc:
            s = str(exc)
            if "Couldn't check" in s or "would not close" in s:
                return "SAFE-STOP"
            if "memory card" in s:
                return "CARD"
            return "OTHER"

    # ---- card / PMHOME detection -----------------------------------------
    def test_pmhome_only_proceeds(self):
        self._use([_media("d7", 50 * MB)], {"d7": "/Volumes/PMHOME"})
        self.assertEqual(self._close_outcome(), "PROCEED")

    def test_real_card_blocks(self):
        self._use([_media("d7", 50 * MB), _media("d8", 64 * GiB)],
                  {"d7": "/Volumes/PMHOME", "d8": "/Volumes/Untitled"})
        self.assertEqual(self._close_outcome(), "CARD")

    def test_unmounted_card_blocks(self):
        self._use([_media("d7", 50 * MB), _media("d8", 64 * GiB)], {"d7": "/Volumes/PMHOME"})
        self.assertEqual(self._close_outcome(), "CARD")

    def test_card_named_pmhome_but_large_blocks(self):
        self._use([_media("d8", 64 * GiB)], {"d8": "/Volumes/PMHOME"})
        self.assertEqual(self._close_outcome(), "CARD")

    def test_small_256mb_card_blocks(self):
        self._use([_media("d8", 256 * MB)], {"d8": "/Volumes/PMHOME"})
        self.assertEqual(self._close_outcome(), "CARD")

    def test_no_media_proceeds(self):
        self._use([], {})
        self.assertEqual(self._close_outcome(), "PROCEED")

    def test_small_unmounted_internal_proceeds(self):
        self._use([_media("d7", 50 * MB)], {})
        self.assertEqual(self._close_outcome(), "PROCEED")

    def test_missing_size_blocks(self):
        self._use([_media("d8")], {"d8": "/Volumes/Weird"})
        self.assertEqual(self._close_outcome(), "CARD")

    def test_pmhome_dedupe_proceeds(self):
        self._use([_media("d7", 40 * MB), _media("d9", 40 * MB)],
                  {"d7": "/Volumes/PMHOME", "d9": "/Volumes/PMHOME 1"})
        self.assertEqual(self._close_outcome(), "PROCEED")

    # ---- fail safe on enumeration failure --------------------------------
    def test_ioreg_process_failure_stops(self):
        self._use([_media("d7", 50 * MB)], {"d7": "/Volumes/PMHOME"}, fail="ioreg")
        self.assertEqual(self._close_outcome(), "SAFE-STOP")

    def test_ioreg_error_code_stops(self):
        self._use([_media("d7", 50 * MB)], {"d7": "/Volumes/PMHOME"}, fail="ioreg_rc")
        self.assertEqual(self._close_outcome(), "SAFE-STOP")

    def test_mount_failure_stops(self):
        self._use([_media("d7", 50 * MB)], {"d7": "/Volumes/PMHOME"}, fail="mount")
        self.assertEqual(self._close_outcome(), "SAFE-STOP")

    def test_camera_not_visible_stops(self):
        self._use([_media("d7", 50 * MB)], {"d7": "/Volumes/PMHOME"}, sony=False)
        self.assertEqual(self._close_outcome(), "SAFE-STOP")

    # ---- settle: enumeration confidence ----------------------------------
    def test_settle_stable_returns(self):
        self._use([_media("d7", 50 * MB)], {"d7": "/Volumes/PMHOME"})
        a1_mac.settle_camera_storage(limit=5)  # must not raise

    def test_settle_camera_not_visible_raises(self):
        self._use([], {}, sony=False)
        with self.assertRaises(a1_mac.EnumerationError):
            a1_mac.settle_camera_storage(limit=3)

    def test_settle_waits_for_enumeration(self):
        seq = [[], [_media("d7", 50 * MB)],
               [_media("d7", 50 * MB), _media("d8", 64 * GiB)],
               [_media("d7", 50 * MB), _media("d8", 64 * GiB)],
               [_media("d7", 50 * MB), _media("d8", 64 * GiB)]]
        box = {"i": 0}

        def run(argv, **_):
            if argv[0].endswith("ioreg"):
                ms = seq[min(box["i"], len(seq) - 1)]
                box["i"] += 1
                return NS(returncode=0, stdout=plistlib.dumps(_tree(ms)))
            return NS(returncode=0, stdout="")
        a1_mac.subprocess.run = run
        a1_mac.settle_camera_storage(limit=30)  # settles rather than raising

    def test_settle_never_stable_raises(self):
        box = {"i": 0}

        def run(argv, **_):
            if argv[0].endswith("ioreg"):
                box["i"] += 1
                return NS(returncode=0, stdout=plistlib.dumps(_tree([_media(f"d{box['i']}", 64 * GiB)])))
            return NS(returncode=0, stdout="")
        a1_mac.subprocess.run = run
        with self.assertRaises(a1_mac.EnumerationError):
            a1_mac.settle_camera_storage(limit=6)

    # ---- backup verification guard ---------------------------------------
    def test_backup_match_returns_zero(self):
        saved = a1_mac._original_fetch_nor_backup
        try:
            a1_mac._original_fetch_nor_backup = lambda *a, **k: (print("  S1 (MATCH)"), 0)[1]
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(a1_mac._fetch_nor_backup_checked(), 0)
        finally:
            a1_mac._original_fetch_nor_backup = saved

    def test_backup_unexpected_hard_stops(self):
        saved = a1_mac._original_fetch_nor_backup
        try:
            a1_mac._original_fetch_nor_backup = lambda *a, **k: (print("  S2 (UNEXPECTED)"), 0)[1]
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = a1_mac._fetch_nor_backup_checked()
            self.assertEqual(rc, 3)
            self.assertIn("STOP", buf.getvalue())
        finally:
            a1_mac._original_fetch_nor_backup = saved


if __name__ == "__main__":
    unittest.main(verbosity=2)
