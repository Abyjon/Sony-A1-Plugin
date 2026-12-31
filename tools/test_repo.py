#!/usr/bin/env python3
"""
Comprehensive offline self-test suite for Sony-A1-Plugin.
100% offline: ZERO camera / USB hardware access. Safe under both `python -B` and `python -BO`.
"""
from __future__ import annotations

import contextlib
import hashlib
import io
import json
import py_compile
import re
import shutil
import struct
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

TOOLS_DIR = Path(__file__).resolve().parent
ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import a1_manager
import a1_transport
import decode_precap
import verify


class RepoIntegrityTests(unittest.TestCase):
    def test_01_manifest_all_artifacts_match(self):
        count = verify.check_manifest()
        self.assertEqual(count, 34)

    def test_02_card_files_and_release_zip(self):
        verify.check_card(ROOT / "card-files", require_models=True)
        manifest = verify.load_manifest()
        model_names = sorted(manifest["ai_models"].keys())
        self.assertEqual(len(model_names), 19)

        full_zip = ROOT / "release" / "Sony-A1-Plugin-v2.60-full.zip"
        only_zip = ROOT / "release" / "Sony-A1-Plugin-v2.60-plugin-only.zip"
        studio_zip = ROOT / "release" / "A1-Click-Studio-v4.zip"
        self.assertTrue(full_zip.is_file())
        self.assertTrue(only_zip.is_file())
        self.assertTrue(studio_zip.is_file())

        with zipfile.ZipFile(full_zip) as zf:
            self.assertIsNone(zf.testzip())
            expected_names = sorted(["A1PLUGIN.SHA", "A1PLUGIN.SO", "使用说明.txt", *(f"A1MODELS/{n}" for n in model_names)])
            self.assertEqual(sorted(zf.namelist()), expected_names)
            for name in ("A1PLUGIN.SO", "A1PLUGIN.SHA"):
                self.assertEqual(zf.read(name), (ROOT / "card-files" / name).read_bytes())
            for name in model_names:
                self.assertEqual(zf.read(f"A1MODELS/{name}"), (ROOT / "card-files" / "A1MODELS" / name).read_bytes())
            self.assertIn("V2.60", zf.read("使用说明.txt").decode("utf-8"))

        with zipfile.ZipFile(only_zip) as zf:
            self.assertIsNone(zf.testzip())
            self.assertEqual(sorted(zf.namelist()), ["A1PLUGIN.SHA", "A1PLUGIN.SO", "使用说明.txt"])
            for name in ("A1PLUGIN.SO", "A1PLUGIN.SHA"):
                self.assertEqual(zf.read(name), (ROOT / "card-files" / name).read_bytes())
            self.assertIn("V2.60", zf.read("使用说明.txt").decode("utf-8"))

        with zipfile.ZipFile(studio_zip) as zf:
            self.assertIsNone(zf.testzip())
            studio_names = sorted(zf.namelist())
            self.assertEqual(
                studio_names,
                sorted(["A1Click.html", "使用说明.txt", "WAV/A1CLICK.WAV", "WAV/A1CLICK2.WAV", "WAV/A1CLICK3.WAV", "WAV/A1CLICK4.WAV"]),
            )
            studio_dir = ROOT / "tools" / "click-studio"
            for name in studio_names:
                self.assertEqual(zf.read(name), (studio_dir / name).read_bytes())

        sha_lines = (ROOT / "release" / "SHA256SUMS.txt").read_text(encoding="ascii").strip().splitlines()
        expected_lines = [
            hashlib.sha256(full_zip.read_bytes()).hexdigest() + "  " + full_zip.name,
            hashlib.sha256(only_zip.read_bytes()).hexdigest() + "  " + only_zip.name,
            hashlib.sha256(studio_zip.read_bytes()).hexdigest() + "  " + studio_zip.name,
        ]
        self.assertEqual(sha_lines, expected_lines)

    def test_03_card_install_verify_toggle_and_corrupt_detection(self):
        with tempfile.TemporaryDirectory() as tmp:
            drv = Path(tmp)
            # Full install (plugin + 19 AI models)
            self.assertEqual(a1_manager.cmd_install_card(str(drv)), 0)
            self.assertEqual(a1_manager.cmd_verify_card(str(drv), require_models=True), 0)

            # Corrupt 1 byte in an AI model -> must fail
            m_p = drv / "A1MODELS" / "A1YOLO2.BIN"
            mb = bytearray(m_p.read_bytes())
            mb[64] ^= 0x01
            m_p.write_bytes(mb)
            with self.assertRaises(ValueError):
                verify.check_card(drv, require_models=True)
            # Re-install restores corrupted model cleanly
            self.assertEqual(a1_manager.cmd_install_card(str(drv)), 0)
            verify.check_card(drv, require_models=True)

            # Toggle disable -> verify must fail -> re-enable -> verify must pass
            self.assertEqual(a1_manager.cmd_toggle_card_off(str(drv), disable=True), 0)
            self.assertTrue((drv / "A1PLUGIN.OFF").is_file())
            self.assertEqual((drv / "A1PLUGIN.OFF").stat().st_size, 0)
            with self.assertRaises(ValueError):
                verify.check_card(drv)

            self.assertEqual(a1_manager.cmd_toggle_card_off(str(drv), disable=False), 0)
            self.assertFalse((drv / "A1PLUGIN.OFF").exists())
            verify.check_card(drv, require_models=True)

            # Flip 1 bit in SO -> must fail
            so_p = drv / "A1PLUGIN.SO"
            b = bytearray(so_p.read_bytes())
            b[128] ^= 0x01
            so_p.write_bytes(b)
            with self.assertRaises(ValueError):
                verify.check_card(drv)

        # Plugin-only install (no A1MODELS/) passes default verify, fails require_models=True
        with tempfile.TemporaryDirectory() as tmp2:
            drv2 = Path(tmp2)
            self.assertEqual(a1_manager.cmd_install_card(str(drv2), plugin_only=True), 0)
            verify.check_card(drv2, require_models=False)
            with self.assertRaises(ValueError):
                verify.check_card(drv2, require_models=True)

    def test_04_py_compile_all_python_files(self):
        py_files = [p for p in (ROOT / "tools").rglob("*.py")]
        self.assertGreaterEqual(len(py_files), 20)
        for p in py_files:
            py_compile.compile(str(p), doraise=True)

    def test_05_all_markdown_links_and_cleanliness(self):
        md_files = list(ROOT.rglob("*.md"))
        self.assertGreaterEqual(len(md_files), 10)
        internal_leak = re.compile(r"\b7\.(4\d\d|5\d\d|6\d\d|7\d\d|8\d\d|9\d\d)\b")
        for doc in md_files:
            text = doc.read_text(encoding="utf-8")
            self.assertIsNone(internal_leak.search(text), f"Internal session ref leaked in {doc}")
            for link in re.findall(r"\]\(([^)]+)\)", text):
                if link.startswith(("http://", "https://", "mailto:")):
                    continue
                target, _, _anchor = link.partition("#")
                dest = (doc.parent / target).resolve() if target else doc
                self.assertTrue(
                    dest.is_relative_to(ROOT) and dest.exists(),
                    f"Broken link in {doc.relative_to(ROOT)}: {link}",
                )

    def test_06_no_proprietary_dumps_or_private_sessions(self):
        forbidden = [
            "cpapp-b.bin",
            "nor_full_64m.bin",
            "nor_full_18m.bin",
            "sector_blobs.h",
            "BODYDATA.DAT",
        ]
        all_names = {p.name for p in ROOT.rglob("*") if p.is_file()}
        for bad in forbidden:
            self.assertNotIn(bad, all_names, f"Forbidden file present in repo: {bad}")
        self.assertFalse((ROOT / "hardware-sessions").exists())

    def test_07_transport_preflight_and_allowlist_enforcement(self):
        class FakeCam:
            def __init__(self, device_info: bytes):
                self.files = {a1_transport.DEVICE_INFO: device_info}
                self.selected = None

            def _sendAdjustControlPacket(self, _a, code, data):
                if code == 0x400F:
                    self.selected = data[1:]
                    return (0).to_bytes(4, "little")
                if code == 0x4011:
                    if self.selected not in self.files:
                        return a1_transport.NO_FILE.to_bytes(4, "little")
                    return (0).to_bytes(4, "little") + self.files[self.selected]
                return (0).to_bytes(4, "little")

        # Non-4.00 DeviceInfo must be rejected
        bad_cam = FakeCam(b"<DeviceInfo>ILCE-1M2</DeviceInfo>")
        cf = a1_transport.CameraFiles(bad_cam, readable=set(), deletable=set())
        with self.assertRaises(RuntimeError):
            cf.preflight_ilce1_400()

        # Path outside allowlist must be rejected
        with self.assertRaises(ValueError):
            cf.select(b"../../etc/shadow")

    def test_07b_lazy_jiritsu_mount_fallback_and_guards(self):
        class MountFakeCam:
            def __init__(self, device_info: bytes, *, pre_mounted: bool, mount_rc: int = 0, unmount_rc: int = 0):
                self.files = {a1_transport.DEVICE_INFO: device_info}
                self.mounted = pre_mounted
                self.mount_rc = mount_rc
                self.unmount_rc = unmount_rc
                self.selected = None
                self.mount_calls = []
                self._cleanup_callbacks = []

            def _sendAdjustControlPacket(self, _a, code, data):
                if code == a1_transport.JIRITSU_MOUNT:
                    self.mount_calls.append(data)
                    if data == a1_transport.MOUNT_SERVICE_PAYLOAD:
                        if self.mount_rc == 0:
                            self.mounted = True
                        return self.mount_rc.to_bytes(4, "little")
                    if data == a1_transport.UNMOUNT_SERVICE_PAYLOAD:
                        if self.unmount_rc == 0:
                            self.mounted = False
                        return self.unmount_rc.to_bytes(4, "little")
                    return (0x10000201).to_bytes(4, "little")
                if code == 0x400F:
                    self.selected = data[1:]
                    return (0).to_bytes(4, "little")
                if code == 0x4011:
                    if not self.mounted:
                        return a1_transport.MOUNT_ERROR.to_bytes(4, "little")
                    if self.selected not in self.files:
                        return a1_transport.NO_FILE.to_bytes(4, "little")
                    return (0).to_bytes(4, "little") + self.files[self.selected]
                return (0).to_bytes(4, "little")

        valid_di = b"X" * a1_transport.DEVICE_INFO_LEN
        valid_sha = a1_transport.sha256(valid_di)

        with mock.patch.object(a1_transport, "DEVICE_INFO_SHA256", valid_sha):
            # 1. Pre-mounted camera: zero 0x4002 packets sent
            cam_ok = MountFakeCam(valid_di, pre_mounted=True)
            cf_ok = a1_transport.CameraFiles(cam_ok, readable=set(), deletable=set())
            cf_ok.preflight_ilce1_400()
            self.assertTrue(cf_ok.verified)
            self.assertEqual(cam_ok.mount_calls, [])
            self.assertEqual(cam_ok._cleanup_callbacks, [])

            # 2. Unmounted camera (0x10000004): mounts via 00 00, passes preflight, unmounts via 00 01 on exit
            cam_lazy = MountFakeCam(valid_di, pre_mounted=False)
            cf_lazy = a1_transport.CameraFiles(cam_lazy, readable=set(), deletable=set())
            cf_lazy.preflight_ilce1_400()
            self.assertTrue(cf_lazy.verified)
            self.assertEqual(cam_lazy.mount_calls, [b"\x00\x00"])
            self.assertEqual(len(cam_lazy._cleanup_callbacks), 1)
            for cb in cam_lazy._cleanup_callbacks:
                self.assertEqual(cb(), 0)
            self.assertEqual(cam_lazy.mount_calls, [b"\x00\x00", b"\x00\x01"])
            self.assertFalse(cam_lazy.mounted)

            # 3. Unmounted camera with wrong DeviceInfo: still blocked AND cleanup still unmounts
            cam_bad = MountFakeCam(b"<DeviceInfo>ILCE-1M2</DeviceInfo>", pre_mounted=False)
            cf_bad = a1_transport.CameraFiles(cam_bad, readable=set(), deletable=set())
            with self.assertRaises(RuntimeError):
                cf_bad.preflight_ilce1_400()
            self.assertFalse(cf_bad.verified)
            self.assertEqual(cam_bad.mount_calls, [b"\x00\x00"])
            for cb in cam_bad._cleanup_callbacks:
                cb()
            self.assertEqual(cam_bad.mount_calls, [b"\x00\x00", b"\x00\x01"])

            # 4. Mount failure (0x1000000D): stops cleanly without registering unmount
            cam_fail = MountFakeCam(valid_di, pre_mounted=False, mount_rc=a1_transport.MKDIR_ERROR)
            cf_fail = a1_transport.CameraFiles(cam_fail, readable=set(), deletable=set())
            with self.assertRaises(RuntimeError) as ctx:
                cf_fail.preflight_ilce1_400()
            self.assertIn("0x1000000d", str(ctx.exception))
            self.assertEqual(cam_fail.mount_calls, [b"\x00\x00"])
            self.assertEqual(cam_fail._cleanup_callbacks, [])

            # 5. Guard refusals: card mount, bad lengths, unpermitted mount/unmount
            for bad_payload in (b"\x01\x00", b"", b"\x00", b"\x00\x00\x00"):
                with self.assertRaises(ValueError):
                    cf_ok.command(a1_transport.JIRITSU_MOUNT, bad_payload)
            with self.assertRaises(ValueError):
                cf_ok.command(a1_transport.JIRITSU_MOUNT, a1_transport.MOUNT_SERVICE_PAYLOAD)
            with self.assertRaises(ValueError):
                cf_ok.command(a1_transport.JIRITSU_MOUNT, a1_transport.UNMOUNT_SERVICE_PAYLOAD)

    def test_08_manager_cli_parser_and_mock_status(self):
        ap = a1_manager.build_parser()
        for argv in (
            ["usb-check"],
            ["status"],
            ["backup-nor"],
            ["fetch-nor-backup"],
            ["install-stage1", "--yes-i-accept-flash-risk"],
            ["verify-stage1"],
            ["install-loader", "--yes-i-accept-flash-risk"],
            ["enable-loader", "--yes-i-accept-flash-risk"],
            ["install-card", "E:"],
            ["install-card", "E:", "--plugin-only"],
            ["verify-card", "E:/"],
            ["verify-card", "E:/", "--require-models"],
            ["disable-card", "E:"],
            ["enable-card", "E:"],
            ["fetch-log"],
            ["uninstall-loader", "--yes-i-accept-flash-risk"],
            ["restore-stage1", "--yes-i-accept-flash-risk"],
            ["cleanup"],
        ):
            parsed = ap.parse_args(argv)
            self.assertEqual(parsed.cmd, argv[0])

    def test_09_decode_precap_synthetic_ap_log(self):
        # Record kind=1 (BEGIN) + kind=7 (ROUND_END commit)
        begin_body = struct.pack("<4I", decode_precap.LOG_MAGIC, 167, 500, 0)
        r1 = struct.pack("<IIQ", 1, len(begin_body), 1_000_000) + begin_body
        end_body = struct.pack("<10I", 1, 1, 20, 5, 15, 15, 5, 15, 0, 0)
        r2 = struct.pack("<IIQ", 7, len(end_body), 2_000_000) + end_body
        dec = decode_precap.decode_ap_log_bytes(r1 + r2)
        self.assertEqual(len(dec["records"]), 2)
        self.assertTrue(dec["records"][0]["magic_ok"])
        self.assertEqual(dec["records"][1]["cp_committed"], 15)

    def test_10_html_guide_integrity(self):
        html = (ROOT / "新手指南.html").read_text(encoding="utf-8")
        manifest = verify.load_manifest()
        self.assertIn(manifest["artifacts"]["card_plugin_so"]["sha256"], html)
        for dom_id in ("bodyState", "advice", "install", "card", "files", "result", "menuPreview", "durSelect", "toggleC", "reset", "meaning"):
            self.assertIn(f'id="{dom_id}"', html)
        for img in ("menu-group-zh.png", "menu-extension-zh.png", "menu-duration-zh.png", "menu-subject-zh.png", "menu-extension-en.png"):
            self.assertTrue((ROOT / "images" / img).is_file())

    def test_11_uninstall_ebusy_and_verify_stage1_wbi2_nonzero(self):
        # Verify uninstall-loader handles expected REMOUNT_RO_RC=-16 when im.elf still maps libefence.so
        class FakeCF:
            def __init__(self, responses):
                self.responses = list(responses)

            def preflight_ilce1_400(self):
                pass

            def read(self, _path):
                return None

            def run_module_once(self, *_a, **_kw):
                return self.responses.pop(0)

        ebusy_report = (
            b"MODE=UNINSTALL\nUNLINK_DMODE_RC=0\nUNLINK_PRELOAD_RC=0\nMODE_DIR_FSYNC_RC=0\n"
            b"HAD_EFENCE=1\nHAD_TMP=0\nREMOUNT_RW_RC=0\nUNLINK_EFENCE_RC=0\nUNLINK_TMP_RC=-2\n"
            b"EFENCE_DIR_FSYNC_RC=0\nREMOUNT_RO_RC=-16\nVERDICT=ERR_REMOUNT_RO_FAILED\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.object(a1_manager, "SESSIONS_DIR", Path(tmp)), \
                 mock.patch.object(a1_manager.transport, "live_camera"), \
                 mock.patch.object(a1_manager.transport, "CameraFiles", return_value=FakeCF([ebusy_report])):
                self.assertEqual(a1_manager.cmd_uninstall_loader(auto_confirm=True), 0)

            ro_nonzero = b"VERDICT=STAGE1_BASE_LOADED_RO_WBI2_NONZERO\nSTATUS=WARN_WBI2_NONZERO elapsed_us=1000\n"
            uipc_ok = b"VERDICT=STAGE1_UIPC_V4_LIVE_OK\nSTATUS=OK elapsed_us=2000\n"
            with mock.patch.object(a1_manager, "SESSIONS_DIR", Path(tmp)), \
                 mock.patch.object(a1_manager.transport, "live_camera"), \
                 mock.patch.object(a1_manager.transport, "CameraFiles", return_value=FakeCF([ro_nonzero, uipc_ok])):
                self.assertEqual(a1_manager.cmd_verify_stage1(), 0)

    def test_12_windows_bat_syntax_and_help(self):
        bat = ROOT / "A1-Tool.bat"
        self.assertTrue(bat.is_file())
        txt = bat.read_text(encoding="utf-8")
        # Ensure zero block parentheses that could be prematurely closed by echo text
        self.assertNotIn("if errorlevel 1 (", txt)
        if sys.platform == "win32":
            import subprocess
            # Pass offline-deps via PYTHONPATH only if system python lacks pyusb so --help doesn't trigger pip
            res = subprocess.run(
                ["cmd", "/c", str(bat), "--help"],
                cwd=str(ROOT),
                capture_output=True,
                text=True,
                timeout=30,
            )
            # Either exits 0 cleanly (deps installed) or prints clean pip message — never batch syntax error
            self.assertNotIn("was unexpected at this time", res.stdout + res.stderr)


class NorBackupTests(unittest.TestCase):
    """Exercise the CLI, on-disk backup and menu without opening a USB device."""

    def setUp(self):
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        self.dest = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        self.manifest = a1_manager.load_manifest()
        for sector in self.manifest["stage1_sectors"].values():
            sector["stock_md5"] = a1_manager.md5(b"S" * 4096)
            sector["patched_md5"] = a1_manager.md5(b"P" * 4096)
        stack.enter_context(mock.patch.object(a1_manager, "BACKUPS_DIR", self.dest))
        stack.enter_context(mock.patch.object(a1_manager, "load_manifest", return_value=self.manifest))
        self.live = stack.enter_context(mock.patch.object(a1_transport, "live_camera"))
        self.cf = stack.enter_context(mock.patch.object(a1_transport, "CameraFiles", autospec=True)).return_value
        self.remote = {}
        self.cf.read.side_effect = self.remote.get
        self.cf.delete_exact.return_value = True
        self.log_path = a1_manager.NOR_BKP_FILES["backup.log"]

    def prepare(self, sectors=b"SSS"):
        # Sector positions are independent of the implementation under test.
        parts = {name: bytes(0x100000) for name in a1_manager.NOR_BKP_PARTS}
        for address, value in zip((0x200000, 0x517000, 0x1039000), sectors):
            idx, offset = divmod(address, 0x100000)
            name = f"nor_p{idx:02d}.bin"
            part = bytearray(parts[name])
            part[offset:offset + 4096] = bytes([value]) * 4096
            parts[name] = bytes(part)
        lines = []
        for name, data in parts.items():
            self.remote[a1_manager.NOR_BKP_FILES[name]] = data
            lines.append(f"{a1_manager.md5(data)}  /log/a1_nor_backup/{name}\n")
        self.remote[self.log_path] = ("".join(lines) + "STATUS=BACKUP_COMPLETE\n").encode()

    def run_tool(self, *args):
        messages = io.StringIO()
        with contextlib.redirect_stdout(messages), contextlib.redirect_stderr(messages):
            code = a1_manager.main(list(args))
        return code, messages.getvalue()

    def test_verified_stock_and_patched(self):
        for sectors in (b"SSS", b"PPP"):
            with self.subTest(sectors=sectors):
                self.prepare(sectors)
                rc, output = self.run_tool("fetch-nor-backup")
                self.assertEqual(rc, 0, output)
                self.assertEqual(output.count("MATCH"), 3)
                self.assertIn("clean-nor-backup --verified-dir", output)
        self.assertEqual(len(list(self.dest.glob("*/nor_full_18m.bin"))), 2)

    def test_unexpected_or_mixed_sectors_keep_image_but_fail(self):
        for sectors in (b"XSS", b"SXS", b"SSX", b"XXX", b"SSP"):
            with self.subTest(sectors=sectors):
                self.prepare(sectors)
                rc, output = self.run_tool("fetch-nor-backup")
                self.assertNotEqual(rc, 0)
                self.assertIn("UNEXPECTED" if b"X" in sectors else "Mixed", output)
                self.assertNotIn("[OK]", output)
                self.assertNotIn("clean-nor-backup", output)
        self.assertEqual(len(list(self.dest.glob("*/nor_full_18m.bin"))), 5)
        self.cf.delete_exact.assert_not_called()

    def test_missing_or_corrupt_parts_and_failed_log(self):
        part = a1_manager.NOR_BKP_FILES["nor_p07.bin"]
        for issue in ("missing", "short", "corrupt", "no_log", "failed", "duplicate", "missing_hash"):
            with self.subTest(issue=issue):
                self.prepare()
                log = self.remote[self.log_path]
                if issue == "missing":
                    del self.remote[part]
                elif issue == "short":
                    self.remote[part] = b"short"
                elif issue == "corrupt":
                    self.remote[part] = b"!" + self.remote[part][1:]
                elif issue == "no_log":
                    del self.remote[self.log_path]
                elif issue == "failed":
                    self.remote[self.log_path] = log.replace(b"BACKUP_COMPLETE", b"FAIL_PART_07")
                elif issue == "duplicate":
                    self.remote[self.log_path] = log.splitlines(keepends=True)[0] + log
                else:
                    self.remote[self.log_path] = log.split(b"\n", 1)[1]
                rc, output = self.run_tool("fetch-nor-backup")
                self.assertNotEqual(rc, 0, output)
                self.assertNotIn("[OK]", output)
                self.assertNotIn("clean-nor-backup", output)

    def test_cleanup_checks_saved_image_and_current_camera_log(self):
        self.prepare()
        self.assertEqual(self.run_tool("fetch-nor-backup")[0], 0)
        (folder,) = self.dest.iterdir()
        args = ("clean-nor-backup", "--verified-dir", str(folder))
        image = folder / "nor_full_18m.bin"
        self.live.reset_mock()
        with image.open("r+b") as saved:
            saved.write(b"!")
            saved.flush()
            self.assertNotEqual(self.run_tool(*args)[0], 0)
            self.live.assert_not_called()
            saved.seek(0)
            saved.write(b"\0")
        self.remote[self.log_path] = b"different camera backup"
        self.assertNotEqual(self.run_tool(*args)[0], 0)
        self.cf.delete_exact.assert_not_called()
        self.cf.delete_path.assert_not_called()
        self.remote[self.log_path] = (folder / "backup.log").read_bytes()
        self.assertEqual(self.run_tool(*args)[0], 0)
        self.assertEqual(self.cf.delete_exact.call_count, 19)
        self.cf.delete_exact.assert_called_with(self.log_path, a1_manager.sha256(self.remote[self.log_path]))

    def test_failed_verification_ends_menu_before_install(self):
        with mock.patch.object(a1_manager, "cmd_install_stage1") as install:
            for result in (2, RuntimeError("interrupted download")):
                with mock.patch.object(a1_manager, "cmd_fetch_nor_backup", side_effect=[result]), \
                     mock.patch("builtins.input", side_effect=["5", "6", "q"]):
                    self.assertNotEqual(self.run_tool()[0], 0)
                    install.assert_not_called()
            with mock.patch.object(a1_manager, "cmd_fetch_nor_backup", return_value=0), \
                 mock.patch("builtins.input", side_effect=["5", "6", "q"]):
                self.assertEqual(self.run_tool()[0], 0)
                install.assert_called_once_with(auto_confirm=False)


if __name__ == "__main__":
    unittest.main(verbosity=2)
