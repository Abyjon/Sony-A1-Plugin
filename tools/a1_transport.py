#!/usr/bin/env python3
"""
Standalone bounded USB service transport for Sony ILCE-1 (Gen-1) Firmware 4.00.

Communicates over Sony's USB service channel (VID 0x054c, PID 0x0336) via
libusb-1.0 (pyusb + libusb-package + vendored Sony-PMCA-RE protocol layer).

Safety invariants:
  - Strictly verifies /usr/share/pmbp/DeviceInfo.xml (517 B + exact ILCE-1 4.00 SHA-256)
    before permitting ANY upload or delete operation.
  - Enforces explicit per-session readable/deletable path allowlists.
  - Enforces single-use write and delete permits.
  - Always cleans /tmp/jiritsu/libJit.so by exact SHA-256 match after module execution.
  - Refuses to reuse a transport session after any framing or I/O error.
"""
from __future__ import annotations

import contextlib
import errno
import hashlib
import struct
import sys
import time
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
VENDOR_DIR = TOOLS_DIR / "vendor"
if str(VENDOR_DIR) not in sys.path:
    sys.path.insert(0, str(VENDOR_DIR))

SONY_VID = 0x054C
SONY_SERVICE_PID = 0x0336

LIBRARY = b"/tmp/jiritsu/libJit.so"
BUSY = b"../../tmp/jbusy"
DEVICE_INFO = b"../../usr/share/pmbp/DeviceInfo.xml"
DEVICE_INFO_LEN = 517
DEVICE_INFO_SHA256 = "e44713178fad970870ead845c93abdfcf150c418de11b306da91f2d09d67c1b7"

MOUNT_ERROR = 0x10000004
UMOUNT_ERROR = 0x10000005
NO_FILE = 0x10000006
MKDIR_ERROR = 0x1000000D
RMDIR_ERROR = 0x1000000E

JIRITSU_MOUNT = 0x4002
MOUNT_SERVICE_PAYLOAD = b"\x00\x00"
UNMOUNT_SERVICE_PAYLOAD = b"\x00\x01"
SERVICE_HEADER = struct.Struct("<IHHBBBB")
SERVICE_PART_MAX = 0x100000
SERVICE_RESPONSE_MAX = 8 * 1024 * 1024 + 4
SERVICE_READY_TIMEOUT = 15.0


def sha256(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def _require_usb_deps():
    try:
        import usb.core  # noqa: F401
        import usb.backend.libusb1  # noqa: F401
        import libusb_package  # noqa: F401
        from Cryptodome.Hash import SHA256  # noqa: F401
    except ImportError as exc:
        raise RuntimeError(
            f"Missing Python USB dependency ({exc}).\n"
            "Run: pip install -r requirements.txt"
        ) from exc


def usb_devices():
    _require_usb_deps()
    import usb.core
    import usb.backend.libusb1
    import libusb_package

    backend = usb.backend.libusb1.get_backend(find_library=libusb_package.find_library)
    if backend is None:
        raise RuntimeError("Bundled libusb-1.0 backend is unavailable")
    return list(usb.core.find(find_all=True, idVendor=SONY_VID, backend=backend))


def list_sony_devices() -> list[dict]:
    out = []
    for dev in usb_devices():
        pid = int(dev.idProduct)
        role = "service_mode (054c:0336)" if pid == SONY_SERVICE_PID else "usb_device (expected Mass Storage)"
        iface_classes = []
        try:
            for cfg in dev:
                for intf in cfg:
                    iface_classes.append(int(intf.bInterfaceClass))
        except Exception:
            pass
        if pid != SONY_SERVICE_PID and 8 in iface_classes:
            role = "mass_storage (ready to switch to 054c:0336)"
        out.append({
            "vendor": f"0x{dev.idVendor:04x}",
            "product": f"0x{pid:04x}",
            "bus": getattr(dev, "bus", None),
            "address": getattr(dev, "address", None),
            "interface_classes": iface_classes,
            "role": role,
        })
    return out


def read_service_answer(driver, sequence: int, timeout_s: float = 45.0):
    """Bounded 054c:0336 service response reader with header/sequence verification."""
    deadline = time.monotonic() + timeout_s

    def read_nonempty(length: int) -> bytes:
        for _ in range(5):
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("Service response deadline exceeded")
            data = driver.read(length, timeout=max(1, min(5000, int(remaining * 1000))))
            if data:
                return bytes(data)
        raise RuntimeError("Service response stalled after five zero-length reads")

    out = bytearray()
    total = response = None
    while True:
        header = read_nonempty(SERVICE_HEADER.size)
        if len(header) != SERVICE_HEADER.size:
            raise ValueError(f"Invalid service header length: {len(header)}")
        size, func, seq, ver, micon, off, status = SERVICE_HEADER.unpack(header)
        if seq != sequence:
            raise ValueError(
                f"Wrong service sequence: expected={sequence} got={seq} "
                f"size={size} func={func:#x} ver={ver} status={status:#x}"
            )
        if total is None:
            total, response = size, status
            if total > SERVICE_RESPONSE_MAX:
                raise ValueError(f"Service response exceeds 8 MiB limit ({total} B)")
        elif size != total - len(out) or status != response:
            raise ValueError("Inconsistent continuation header")
        part = min(size, SERVICE_PART_MAX)
        got = 0
        while got < part:
            want = min(part - got, 0x8000)
            chunk = read_nonempty((want + 511) // 512 * 512)
            if len(chunk) > want:
                raise ValueError("Service response overran part")
            out.extend(chunk)
            got += len(chunk)
        if len(out) == total:
            return response, bytes(out)


def _retryable_usb_open_error(error: Exception) -> bool:
    from usb.core import USBError

    if isinstance(error, NotImplementedError):
        return True
    if not isinstance(error, USBError):
        return False
    code = error.backend_error_code
    if code is not None:
        return code in (-1, -4, -5, -6, -7, -12)
    return error.errno in (errno.EIO, errno.ENODEV, errno.ENOENT, errno.EBUSY, errno.ETIMEDOUT)


def _wait_service_driver(timeout: float = SERVICE_READY_TIMEOUT):
    from pmca.usb.driver.generic import GenericUsbDriver
    from pmca.usb.driver.generic.libusb import UsbBackend
    import usb.util

    started = time.monotonic()
    deadline = started + timeout
    last_error = None
    attempts = 0
    while time.monotonic() < deadline:
        dev = None
        try:
            candidates = [d for d in usb_devices() if d.idProduct == SONY_SERVICE_PID]
            if len(candidates) > 1:
                raise RuntimeError("Multiple Sony 054c:0336 devices found; disconnect extra cameras.")
            if candidates and time.monotonic() < deadline:
                dev = candidates[0]
                attempts += 1
                driver = GenericUsbDriver(UsbBackend(dev))
                return dev, driver, {
                    "open_attempts": attempts,
                    "elapsed_seconds": round(time.monotonic() - started, 3),
                }
        except Exception as error:
            if dev is not None:
                try:
                    usb.util.dispose_resources(dev)
                except Exception:
                    pass
            if not _retryable_usb_open_error(error):
                raise
            last_error = error
        remaining = deadline - time.monotonic()
        if remaining > 0:
            time.sleep(min(0.25, remaining))

    hint = (
        "\n[Windows Driver Tip]\n"
        "  1. Open Zadig (https://zadig.akeo.ie/) -> Options -> List All Devices.\n"
        "  2. Select the Sony device with USB ID 054C:0336 (and the Mass Storage interface if needed).\n"
        "  3. Install/Replace driver with WinUSB, then retry."
    )
    details = f" (last error: {type(last_error).__name__}: {last_error})" if last_error else ""
    raise RuntimeError(
        f"Sony service device 054c:0336 did not become ready within {timeout:g}s "
        f"after {attempts} open attempts{details}.{hint}"
    ) from last_error


def _make_bounded_device(driver):
    from pmca.usb.sony import SonySenserDevice

    class BoundedSenserDevice(SonySenserDevice):
        def __init__(self, drv):
            super().__init__(drv)
            self.failed = False

        def sendSenserPacket(self, pFunc, data, oData=None):
            if self.failed:
                raise RuntimeError("Service transport failed; reconnect camera before further commands.")
            if (
                self.driver.getId() != (SONY_VID, SONY_SERVICE_PID)
                or pFunc != 0x40
                or oData is not None
                or not data
                or len(data) > self.SenserMaxSize
            ):
                raise ValueError("Request is outside the bounded Sony service transport")
            if self._sequence > 0xFFFF:
                raise ValueError("Service sequence exhausted; reconnect camera.")
            header = self.SenserPacketHeader.pack(
                size=len(data),
                pFunc=pFunc,
                sequence=self._sequence,
                version=0,
                miconType=0,
                offsetType=0,
                response=0,
            )
            try:
                self.driver.write(header + data)
                answer = read_service_answer(self.driver, self._sequence)
            except Exception:
                self.failed = True
                raise
            self._sequence += 1
            return answer

    return BoundedSenserDevice(driver)


@contextlib.contextmanager
def live_camera():
    """Open an authenticated bounded Sony 054c:0336 camera session."""
    _require_usb_deps()
    from pmca.usb.driver.generic import GenericUsbDriver
    from pmca.usb.driver.generic.libusb import UsbBackend
    from pmca.usb.sony import SonySenserAuthDevice, SonySenserCamera
    import usb.util

    devices = usb_devices()
    if len(devices) == 0:
        raise RuntimeError(
            "No Sony USB camera detected.\n"
            "Make sure the ILCE-1 is powered ON, connected via USB cable, and set to:\n"
            "  MENU -> Setup -> USB -> USB Connection Mode -> Mass Storage"
        )
    if len(devices) > 1:
        raise RuntimeError(f"Expected 1 Sony USB device, found {len(devices)}. Disconnect other Sony devices.")

    dev = devices[0]
    if dev.idProduct != SONY_SERVICE_PID:
        interface = next((i for c in dev for i in c), None)
        if interface is None or interface.bInterfaceClass != 8:
            raise RuntimeError(
                f"Connected Sony device (054c:{dev.idProduct:04x}) is not in USB Mass Storage mode.\n"
                "Please set MENU -> Setup -> USB -> USB Connection Mode -> Mass Storage."
            )
        try:
            try:
                driver = GenericUsbDriver(UsbBackend(dev))
            except (NotImplementedError, Exception) as exc:
                raise RuntimeError(
                    f"Cannot open Sony Mass Storage USB device (054c:{dev.idProduct:04x}): {exc}\n"
                    "[Windows Driver Tip] Use Zadig (Options -> List All Devices) to bind WinUSB "
                    f"to 054C:{dev.idProduct:04X}, then retry."
                ) from exc
            auth = SonySenserAuthDevice(driver)
            auth.start()
            try:
                auth.authenticate()
            except Exception:
                pass  # Handoff to 054c:0336 intentionally disconnects the MSC handle.
        finally:
            usb.util.dispose_resources(dev)
        del auth, driver

    dev, driver, conn_info = _wait_service_driver()
    auth = None
    try:
        auth = SonySenserAuthDevice(driver)
        auth.start()
        auth.authenticate()
        camera = SonySenserCamera(_make_bounded_device(driver))
        camera.connection_info = conn_info
        camera._cleanup_callbacks = []
        try:
            yield camera
        finally:
            for cb in reversed(camera._cleanup_callbacks):
                try:
                    cb()
                except Exception as exc:
                    print(f"[WARN] Service session cleanup warning: {exc}", file=sys.stderr)
    finally:
        try:
            if auth is not None:
                auth.stop()
        finally:
            usb.util.dispose_resources(dev)


class CameraFiles:
    """Bounded, allowlisted file-channel wrapper over Sony 054c:0336 Jiritsu protocol."""

    def __init__(self, camera, readable: set[bytes], deletable: set[bytes], payload: bytes | None = None):
        self.camera = camera
        self.payload = payload
        self.readable = set(readable) | {LIBRARY, BUSY, DEVICE_INFO}
        self.deletable = set(deletable) | {LIBRARY}
        self.selected: bytes | None = None
        self.verified = False
        self.failed = False
        self.write_permit = False
        self.delete_permit = False
        self._mount_permit = False
        self._unmount_permit = False
        self._mount_used = False
        self._unmount_used = False
        self._mounted_by_session = False

    def command(self, code: int, data: bytes) -> tuple[int, bytes]:
        if self.failed:
            raise RuntimeError("Transport uncertain; reconnect camera before further commands.")
        if code == 0x400F:
            if data[:1] != b"\0" or data[1:] not in self.readable:
                raise ValueError(f"Path outside allowlist: {data[1:]!r}")
        elif code == 0x4011:
            if self.selected not in self.readable or data != b"\0\xff\0":
                raise ValueError("Invalid read request")
        elif code == JIRITSU_MOUNT:
            if data == MOUNT_SERVICE_PAYLOAD:
                if not self._mount_permit or self._mount_used or self._mounted_by_session:
                    raise ValueError("Invalid single-use service mount permit")
                self._mount_permit = False
                self._mount_used = True
            elif data == UNMOUNT_SERVICE_PAYLOAD:
                if not self._unmount_permit or self._unmount_used or not self._mounted_by_session:
                    raise ValueError("Invalid single-use service unmount permit")
                self._unmount_permit = False
                self._unmount_used = True
            else:
                raise ValueError(f"Unsupported JIRITSU_MOUNT payload: {data!r}")
        elif code == 0x4010:
            if (
                not self.verified
                or not self.write_permit
                or self.selected != LIBRARY
                or self.payload is None
                or data != b"\0\xff\0" + self.payload
            ):
                raise ValueError("Invalid single-use upload permit")
            self.write_permit = False
        elif code == 0x4012:
            if (
                not self.verified
                or not self.delete_permit
                or self.selected not in self.deletable
                or data != b"\0\xff"
            ):
                raise ValueError("Invalid single-use delete permit")
            self.delete_permit = False
        else:
            raise ValueError(f"Unsupported Jiritsu command: {code:#x}")

        try:
            ans = self.camera._sendAdjustControlPacket(0x1001, code, data)
        except Exception:
            self.failed = True
            raise
        if len(ans) < 4:
            self.failed = True
            raise RuntimeError("Short Jiritsu response")
        st = int.from_bytes(ans[:4], "little")
        body = ans[4:]
        if code == 0x400F:
            self.selected = data[1:] if st == 0 else None
        return st, body

    def select(self, path: bytes) -> None:
        st, _ = self.command(0x400F, b"\0" + path)
        if st != 0:
            raise RuntimeError(f"Select {path!r} failed: {st:#x}")

    def _read_raw(self, path: bytes) -> tuple[int, bytes]:
        self.select(path)
        return self.command(0x4011, b"\0\xff\0")

    def read(self, path: bytes) -> bytes | None:
        st, body = self._read_raw(path)
        if st == NO_FILE:
            return None
        if st != 0:
            raise RuntimeError(f"Read {path!r} failed: {st:#x}")
        return body

    def _mount_service_partition(self) -> None:
        self._mount_permit = True
        st, _ = self.command(JIRITSU_MOUNT, MOUNT_SERVICE_PAYLOAD)
        if st != 0:
            raise RuntimeError(f"JIRITSU_MOUNT (00 00) failed: {st:#x}")
        self._mounted_by_session = True
        print("[INFO] Service workspace /tmp/jiritsu lazily mounted via JIRITSU_MOUNT (0x4002).")
        cbs = getattr(self.camera, "_cleanup_callbacks", None)
        if isinstance(cbs, list):
            cbs.append(self.release_service_partition)

    def release_service_partition(self) -> int | None:
        if not self._mounted_by_session or self._unmount_used or self.failed:
            return None
        self._unmount_permit = True
        st, _ = self.command(JIRITSU_MOUNT, UNMOUNT_SERVICE_PAYLOAD)
        self._mounted_by_session = False
        if st != 0:
            print(
                f"[WARN] JIRITSU_MOUNT unmount (00 01) returned {st:#x} (/tmp/jiritsu may remain until reboot).",
                file=sys.stderr,
            )
        return st

    def delete_path(self, path: bytes) -> bool:
        if self.read(path) is None:
            return False
        self.select(path)
        self.delete_permit = True
        st, _ = self.command(0x4012, b"\0\xff")
        if st != 0:
            raise RuntimeError(f"Delete {path!r} failed: {st:#x}")
        return True

    def delete_exact(self, path: bytes, expected_sha256: str) -> bool:
        actual = self.read(path)
        if actual is None:
            return False
        if sha256(actual) != expected_sha256:
            raise RuntimeError(f"Refusing to delete {path!r}: SHA-256 mismatch (foreign file preserved).")
        self.select(path)
        self.delete_permit = True
        st, _ = self.command(0x4012, b"\0\xff")
        if st != 0:
            raise RuntimeError(f"Delete {path!r} failed: {st:#x}")
        return True

    def preflight_ilce1_400(self) -> None:
        """Strictly verify connected camera is Sony ILCE-1 (Gen-1) Official Firmware 4.00."""
        st, di = self._read_raw(DEVICE_INFO)
        if st == MOUNT_ERROR:
            self._mount_service_partition()
            st, di = self._read_raw(DEVICE_INFO)
        if st == NO_FILE:
            raise RuntimeError("Failed to read DeviceInfo.xml from camera.")
        if st != 0:
            raise RuntimeError(f"Read {DEVICE_INFO!r} failed: {st:#x}")
        actual_hash = sha256(di)
        if len(di) != DEVICE_INFO_LEN or actual_hash != DEVICE_INFO_SHA256:
            raise RuntimeError(
                "BLOCKED: Connected camera is NOT Sony ILCE-1 (Gen-1) Official Firmware 4.00!\n"
                f"  Expected DeviceInfo.xml: {DEVICE_INFO_LEN} B, sha256={DEVICE_INFO_SHA256}\n"
                f"  Actual   DeviceInfo.xml: {len(di)} B, sha256={actual_hash}\n"
                "Refusing to continue for camera safety."
            )
        self.verified = True

    def run_module_once(
        self,
        payload: bytes,
        receipt_path: bytes,
        *,
        poll_attempts: int = 40,
        poll_interval: float = 0.1,
        delete_receipt_after: bool = False,
    ) -> bytes:
        """Upload one verified .so module to /tmp/jiritsu/libJit.so, collect receipt, and clean staging."""
        if not self.verified:
            raise RuntimeError("preflight_ilce1_400() must pass before running any module")
        if self.read(LIBRARY) is not None or self.read(BUSY) is not None:
            raise RuntimeError("Camera staging RAM (/tmp/jiritsu/libJit.so or /tmp/jbusy) is not clean. Run cleanup first.")
        if self.read(receipt_path) is not None:
            self.delete_path(receipt_path)

        self.payload = payload
        expected_sha = sha256(payload)
        self.select(LIBRARY)
        self.write_permit = True
        st, _ = self.command(0x4010, b"\0\xff\0" + payload)
        if st != 0:
            try:
                self.delete_exact(LIBRARY, expected_sha)
            except Exception:
                pass
            raise RuntimeError(f"Module upload/trigger failed: status={st:#x}")

        rec = None
        for _ in range(poll_attempts):
            rec = self.read(receipt_path)
            if rec is not None:
                break
            time.sleep(poll_interval)

        self.delete_exact(LIBRARY, expected_sha)
        if rec is None:
            raise TimeoutError(f"Timed out waiting for camera receipt {receipt_path.decode('ascii', 'replace')}")
        if delete_receipt_after:
            self.delete_exact(receipt_path, sha256(rec))
        return rec
