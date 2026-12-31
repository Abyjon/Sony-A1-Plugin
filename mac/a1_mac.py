#!/usr/bin/env python3
"""macOS wrapper for tools/a1_manager.py. It does not modify any project file.

The project was written for Windows, where a separate driver is installed for
the camera. On a Mac, seven things differ, and this file only deals with those:

  1. macOS opens a camera in Mass Storage mode as a drive. It has to be asked to
     let go first, which needs administrator rights.
  2. It then only lets go to an app that may access "Removable Volumes".
  3. Letting go takes a moment, so claiming the camera has to be retried.
  4. The project's reset() step does nothing on Windows. On a Mac it mistakes the
     tool's own connection for macOS holding the camera and resets the camera in
     the middle of the session, so it has to do nothing here too.
  5. The camera reconnects as a new accessory, which macOS may ask you to allow.
  6. If the camera sends more than was asked for, Windows keeps the rest for the
     next read. macOS treats it as an error, so the rest is kept here instead.
  7. The original tool hides errors from this stage and gives Windows advice.

Nothing here touches what is sent to the camera: the model and firmware check,
the file hashes, the flash steps and the "YES" confirmations are the project's.
"""
import contextlib
import ctypes
import functools
import platform
import plistlib
import re
import subprocess
import sys
import time
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))

import a1_transport as transport  # also puts the vendored USB library on sys.path
import a1_manager
import usb.core
import usb.util
from pmca.usb.driver.generic import GenericUsbException
from pmca.usb.driver.generic.libusb import UsbBackend
from pmca.usb.sony import SonySenserAuthDevice

NO_ACCESS, NO_DEVICE, OTHER = -3, -4, -99  # libusb error codes
WINDOWS_TIP = "[Windows Driver Tip]"
BUILT_IN_DRIVE = "PMHOME"  # Sony's own small drive inside the camera; it is there even with no cards
REPLUG = "Unplug the camera, wait 5 seconds, plug it back in, then try again."
PERMISSION = (
    "macOS is not letting Terminal use the camera yet.\n"
    "  - If macOS is asking to let Terminal access removable volumes, click Allow.\n"
    "  - If nothing is asking: System Settings > Privacy & Security >\n"
    "    Files & Folders > Terminal, and turn on Removable Volumes."
)

WATCH_THE_LIGHT = (
    "\n" + "!" * 68 + "\n"
    "  THE CAMERA MAY HAVE STARTED REWRITING ITS FIRMWARE ANYWAY.\n"
    "  Losing contact with the Mac does not stop it. Look at the camera's light:\n"
    "    Blinking: it is writing. Do NOT remove the battery or unplug anything.\n"
    "    Fully off after blinking: it finished.\n"
    "    Solid: something failed. Leave the battery in and get help first.\n"
    + "!" * 68)

_last_auth_error = None
_upload_started = False


def say(text):
    print(f"[Mac] {text}", flush=True)


def is_mac():
    return sys.platform == "darwin"


# --- 1 to 3: get the camera from macOS while it is in Mass Storage mode ------

def camera_parts():
    """Everything macOS has attached to a Sony camera (empty if that can't be read)."""
    try:
        tree = plistlib.loads(subprocess.run(
            ["/usr/sbin/ioreg", "-a", "-l", "-r", "-c", "IOUSBHostDevice"],
            capture_output=True, timeout=20).stdout)
    except Exception:
        return []
    parts = []

    def walk(node, in_camera):
        in_camera = in_camera or node.get("idVendor") == transport.SONY_VID
        if in_camera:
            parts.append(node)
        for child in node.get("IORegistryEntryChildren", []):
            walk(child, in_camera)

    for root in tree if isinstance(tree, list) else [tree]:
        walk(root, False)
    return parts


def camera_volumes():
    """Folders where macOS has a drive inside a Sony camera open: memory cards, and PMHOME."""
    disks = {part.get("BSD Name") for part in camera_parts()} - {None}
    try:
        mounts = subprocess.run(["/sbin/mount"], capture_output=True, text=True, timeout=20).stdout
    except Exception:
        return []  # could not check; the launcher has already asked for the cards to be out
    found = []
    for line in mounts.splitlines():
        device, _, rest = line.partition(" on ")
        if device.replace("/dev/", "", 1) in disks:
            found.append(rest.rpartition(" (")[0])
    return found


def wait_for_drives(limit=8):
    """Let macOS finish opening the drives it found in the camera, so a card can't be missed."""
    start = time.monotonic()
    while time.monotonic() - start < limit:
        drives = sum(1 for part in camera_parts() if part.get("IOObjectClass") == "IOMedia" and part.get("Whole"))
        if len(camera_volumes()) >= drives:
            return
        time.sleep(1)


def is_built_in(volume):
    return Path(volume).name.split(" ")[0] == BUILT_IN_DRIVE


def close_camera_volumes():
    """Refuse if a card is in the camera. Close PMHOME gently: never force it, never eject it."""
    for attempt in range(6):
        volumes = camera_volumes()
        cards = [v for v in volumes if not is_built_in(v)]
        if cards:
            raise RuntimeError(
                f"There is still a memory card in the camera ({', '.join(cards)}). Eject it in "
                "Finder, turn the camera off, take out both cards, then try again.")
        if not volumes:
            return
        if attempt == 0:
            say(f"Closing the camera's own {BUILT_IN_DRIVE} drive (it is not a memory card)...")
        for volume in volumes:
            with contextlib.suppress(Exception):
                subprocess.run(["/usr/sbin/diskutil", "unmount", volume], capture_output=True, timeout=60)
        time.sleep(1)
    raise RuntimeError(
        f"macOS would not close the camera's own {BUILT_IN_DRIVE} drive. Close any window or app "
        "that is showing it, then try again.")


def storage_driver_attached():
    """Is macOS still using the camera as a drive?"""
    return any(re.search("Storage|IOSCSI|IOMedia", part.get("IOObjectClass", "")) for part in camera_parts())


def still_there(dev):
    return any((d.bus, d.address, d.idProduct) == (dev.bus, dev.address, dev.idProduct)
               for d in transport.usb_devices())


def take_from_macos(dev):
    time.sleep(2)  # let macOS finish setting the camera up before taking it over
    wait_for_drives()
    close_camera_volumes()
    if not still_there(dev):
        raise RuntimeError("The camera was still reconnecting. Wait 10 seconds, then try again.")
    try:
        held = dev.is_kernel_driver_active(0)
    except usb.core.USBError:
        held = False  # nothing attached, for example after an earlier attempt
    if held:
        say("Asking macOS to let go of the camera...")
        try:
            dev.detach_kernel_driver(0)
        except (usb.core.USBError, NotImplementedError) as exc:
            print_details(dev)
            raise RuntimeError(
                f"macOS would not let go of the camera ({exc}). Start this from A1-Tool.command, "
                "enter your Mac password when asked, and quit Photos, Image Capture and any Sony "
                f"apps. {REPLUG}") from exc
    claim(dev)
    say("The camera is ready to use.")
    dev.taken_from_macos = True


def claim(dev):
    """Connect to the camera, which can take macOS a moment and may need your permission."""
    begin = since = time.monotonic()
    last_state = None
    explained = False
    fresh_starts = 0
    while True:
        try:
            usb.util.claim_interface(dev, 0)
            return
        except usb.core.USBError as exc:
            code = exc.backend_error_code
            if code == NO_DEVICE:
                raise RuntimeError(f"The camera disconnected. {REPLUG}") from exc
            # macOS 27 gives the same error for "still in use" and "no permission", so look.
            if code == NO_ACCESS or storage_driver_attached():
                state, limit = "in use", 40
            elif code == OTHER:
                state, limit = "no permission", 120
            else:
                state, limit = "starting", 20
            now = time.monotonic()
            if state != last_state:  # something changed, so start counting again
                last_state, since = state, now
            waited = now - since
            if state == "no permission" and waited > 1 and not explained:
                explained = True
                say(PERMISSION)
            if waited > limit or now - begin > 240:
                if print_details(dev):
                    return
                raise RuntimeError(
                    (f"{PERMISSION}\n  - If Terminal is not listed there: turn it on under Full Disk Access\n"
                     "    instead, then quit and reopen Terminal." if state == "no permission"
                     else f"macOS kept hold of the camera ({exc}).") + f"\n{REPLUG}") from exc
            if state != "starting" and fresh_starts < 2 and waited > 6 * (fresh_starts + 1):
                # macOS can leave its driver on the old connection; make a new one nothing holds.
                fresh_starts += 1
                for value in (0, None):
                    with contextlib.suppress(usb.core.USBError):
                        dev.set_configuration(value)
            time.sleep(0.5)


def print_details(dev):
    """Technical lines worth sending back if this fails. Returns True if the last try worked."""
    attached = sorted({part.get("IOObjectClass", "?") for part in camera_parts()})
    say("Details to send back with the message below:")
    print("  attached: " + (", ".join(attached) or "nothing listed"), flush=True)
    with contextlib.suppress(Exception):
        dev.backend.lib.libusb_set_debug(dev.backend.ctx, 3)
    try:
        usb.util.claim_interface(dev, 0)
        return True
    except Exception as exc:
        print(f"  last try: {type(exc).__name__} {getattr(exc, 'backend_error_code', '')} {exc}", flush=True)
        return False
    finally:
        with contextlib.suppress(Exception):
            dev.backend.lib.libusb_set_debug(dev.backend.ctx, 0)


# --- 4 to 6: follow the camera into service mode -----------------------------

def ready_in_service_mode(dev):
    """Windows always selects the USB configuration for the tool; macOS may not."""
    try:
        try:
            dev.get_active_configuration()
        except usb.core.USBError:
            dev.set_configuration()
        for attempt in range(10):
            try:
                usb.util.claim_interface(dev, 0)
                return
            except usb.core.USBError as exc:
                if exc.backend_error_code == NO_DEVICE or attempt == 9:
                    raise
                time.sleep(0.5)
    except usb.core.USBError as exc:
        raise NotImplementedError(str(exc)) from exc  # the project looks again on this


def is_mac_camera(dev):
    return is_mac() and dev.idVendor == transport.SONY_VID


_original_init = UsbBackend.__init__
_original_reset = UsbBackend.reset
_original_read = UsbBackend.read


def _read(self, ep, length, timeout=None):
    if not is_mac_camera(self.dev):
        return _original_read(self, ep, length, timeout)
    if not hasattr(self, "kept"):
        self.kept = {}
        self.packet = {e.bEndpointAddress: e.wMaxPacketSize for e in self.getEndpoints()}
    data = self.kept.pop(ep, b"")
    if not data:
        packet = self.packet[ep]
        data = _original_read(self, ep, -(-length // packet) * packet, timeout)  # whole packets only
    if len(data) > length:
        data, self.kept[ep] = data[:length], data[length:]
    return data


def _reset(self):
    if not is_mac_camera(self.dev):  # already dealt with in _init below
        _original_reset(self)


def _init(self, device):
    _original_init(self, device)
    if is_mac_camera(device):
        if device.idProduct == transport.SONY_SERVICE_PID:
            ready_in_service_mode(device)
        else:
            take_from_macos(device)


_original_dispose = usb.util.dispose_resources


def _dispose(dev):
    """Closing a camera taken from macOS can reset it, so wait until it has switched."""
    if getattr(dev, "taken_from_macos", False):
        dev.taken_from_macos = False
        start = time.monotonic()
        with contextlib.suppress(Exception):
            while still_there(dev) and time.monotonic() - start < 10:
                time.sleep(0.25)
    _original_dispose(dev)


_original_auth = SonySenserAuthDevice.authenticate


def _authenticate(self):
    global _last_auth_error
    _last_auth_error = None
    try:
        return _original_auth(self)
    except Exception as exc:
        _last_auth_error = exc  # the project ignores this, so keep it for the message below
        raise


_original_wait = transport._wait_service_driver


def _wait_service_driver(timeout=transport.SERVICE_READY_TIMEOUT):
    if not is_mac():
        return _original_wait(timeout)
    start, told = time.monotonic(), False
    while True:
        seen = [d.idProduct for d in transport.usb_devices()]
        waited = time.monotonic() - start
        if transport.SONY_SERVICE_PID in seen:
            break
        if seen and waited > 20:
            reason = f" ({type(_last_auth_error).__name__}: {_last_auth_error})" if _last_auth_error else ""
            raise RuntimeError(f"The camera stayed in its normal USB mode{reason}. {REPLUG}")
        if waited > 120:
            raise RuntimeError(
                "The camera did not come back in service mode. If macOS asked to allow an accessory, "
                f"it has to be allowed. {REPLUG}")
        if waited > 3 and not told:
            told = True
            say("Waiting for the camera to reconnect. If macOS asks to allow an accessory, click Allow.")
        time.sleep(0.25)
    time.sleep(1)  # give the camera's service a moment to start
    return _original_wait(timeout)


# --- 7: say what went wrong in Mac terms -------------------------------------

def wait_for_camera(limit=10):
    """Between steps the camera reconnects; wait until it has settled."""
    before, start = None, time.monotonic()
    while time.monotonic() - start < limit:
        now = [(d.idProduct, d.bus, d.address) for d in transport.usb_devices()]
        if now and now == before:
            return
        before = now
        time.sleep(1)


_original_live_camera = transport.live_camera


@contextlib.contextmanager
def _live_camera():
    if is_mac():
        wait_for_camera()
    try:
        with _original_live_camera() as camera:
            yield camera
    except RuntimeError as exc:
        if is_mac() and WINDOWS_TIP in str(exc):
            raise RuntimeError(str(exc).split(WINDOWS_TIP)[0].rstrip(" .\n") + ".") from exc
        raise
    except GenericUsbException as exc:  # has no text of its own, so the tool would print a blank error
        raise RuntimeError(f"The USB connection to the camera was lost ({exc.__context__}).") from exc


_original_command = transport.CameraFiles.command


def _command(self, code, data):
    global _upload_started
    if code == 0x4010:  # sending a program to the camera, which runs it on arrival
        _upload_started = True
    return _original_command(self, code, data)


def guard(step):
    """If contact is lost during a firmware step, say that the camera may still be writing."""
    @functools.wraps(step)
    def run(*args, **kwargs):
        global _upload_started
        _upload_started = False
        try:
            return step(*args, **kwargs)
        except BaseException:  # including Ctrl-C
            if _upload_started:
                print(WATCH_THE_LIGHT, flush=True)
            raise
    return run


a1_manager.cmd_install_stage1 = guard(a1_manager.cmd_install_stage1)
a1_manager.cmd_restore_stage1 = guard(a1_manager.cmd_restore_stage1)
transport.CameraFiles.command = _command
UsbBackend.__init__ = _init
UsbBackend.reset = _reset
UsbBackend.read = _read
usb.util.dispose_resources = _dispose
SonySenserAuthDevice.authenticate = _authenticate
transport._wait_service_driver = _wait_service_driver
transport.live_camera = _live_camera


def mac_check():
    """No camera and no administrator rights needed: can this Mac run the USB part at all?"""
    import libusb_package
    import usb.backend.libusb1

    backend = usb.backend.libusb1.get_backend(find_library=libusb_package.find_library)
    if backend is None:
        print("FAIL: the USB library would not load on this Mac.")
        return 1
    v = backend.lib.libusb_get_version

    class Version(ctypes.Structure):
        _fields_ = [("major", ctypes.c_uint16), ("minor", ctypes.c_uint16), ("micro", ctypes.c_uint16),
                    ("nano", ctypes.c_uint16), ("rc", ctypes.c_char_p), ("describe", ctypes.c_char_p)]

    v.restype = ctypes.POINTER(Version)
    ver = v().contents
    count = len(list(usb.core.find(find_all=True, backend=backend)))
    print(f"macOS {platform.mac_ver()[0] or '?'} on {platform.machine()}, Python {platform.python_version()}, "
          f"USB library {ver.major}.{ver.minor}.{ver.micro}")
    print(f"USB devices this Mac can see: {count} (0 is normal with nothing plugged in)")
    for dev in transport.usb_devices():
        mode = "service mode" if dev.idProduct == transport.SONY_SERVICE_PID else "normal mode"
        print(f"Sony device found: 054c:{dev.idProduct:04x} ({mode})")
    print("PASS: the USB library works on this Mac.")
    return 0


if __name__ == "__main__":
    if sys.argv[1:] == ["mac-check"]:
        raise SystemExit(mac_check())
    raise SystemExit(a1_manager.main())
