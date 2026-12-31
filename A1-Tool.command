#!/bin/bash
# Mac launcher for the Sony A1 plugin tool (unofficial add-on, not from the project).
cd "$(dirname "$0")" || exit 1
PY=".venv/bin/python"
WENT_BACK=99

finish() { echo; read -r -p "Press Return to close." _; exit "$1"; }

if ! head -c 1 tools/a1_manager.py >/dev/null 2>&1; then
  echo "This file can't read the rest of the Sony-A1-Plugin folder. Keep it inside that"
  echo "folder. If macOS asked to let Terminal use your Downloads folder, click Allow."
  finish 1
fi

if ! python3 -c 'import sys; sys.exit(sys.version_info < (3, 9))' 2>/dev/null; then
  echo "Python 3.9 or newer is needed. Get it from https://www.python.org/downloads/"
  echo "then open this file again."
  finish 1
fi

if ! "$PY" -c 'import usb.core, libusb_package, Cryptodome' 2>/dev/null; then
  echo "First run: installing the USB packages into this folder only..."
  python3 -m venv .venv && "$PY" -m pip install -q --only-binary :all: -r mac/requirements-mac.txt
  if ! "$PY" -c 'import usb.core, libusb_package, Cryptodome'; then
    echo "The packages could not be installed. Check your internet connection."
    finish 1
  fi
fi

check_mac() {   # no camera needed
  if ! "$PY" -B tools/verify.py manifest; then
    echo "STOP: the downloaded files are not right. Don't go any further with them."
    return
  fi
  "$PY" -B mac/a1_mac.py mac-check || echo "STOP: the USB part does not work on this Mac."
}

camera() {   # talks to the camera, so it needs administrator rights
  echo
  echo "Get ready:"
  echo "  - both memory cards OUT of the camera, battery full"
  echo "  - camera: MENU > Setup > USB > USB Connection Mode > Mass Storage"
  echo "  - camera on, plugged straight into this Mac (not through a hub)"
  echo "  - Photos, Image Capture, Dropbox, Google Drive and any Sony apps closed"
  echo
  echo "macOS may ask for three things. All three are expected:"
  echo "  - your Mac password, typed in this window (nothing shows as you type)"
  echo "  - Terminal using removable volumes: click Allow"
  echo "  - an accessory connecting, maybe twice: click Allow"
  echo
  echo "If the tool prints 'python tools/...' commands, ignore them. They are for"
  echo "Windows. Use the numbers in this menu instead."
  read -r -p "Press Return when ready, or type q to go back: " a
  [ "$a" = "q" ] && return $WENT_BACK
  sudo "$PY" -B mac/a1_mac.py "$@"
  rc=$?
  # Hand logs and backups back to you instead of the administrator account
  for d in sessions backups; do
    [ -d "$d" ] && sudo chown -R "$(id -u):$(id -g)" "$d"
  done
  return $rc
}

safe_step() {   # steps that never write to the firmware
  next="$1"; shift
  camera "$@"
  rc=$?
  case $rc in
    0) echo; echo "$next" ;;
    $WENT_BACK) ;;
    *) echo
       echo "That did not finish. This step does not write to the camera's firmware, so"
       echo "nothing there has changed. Unplug the camera, wait 5 seconds, plug it back in"
       echo "and try once more. If it fails again, copy this whole window and ask for help." ;;
  esac
  return $rc
}

installer() {
  # Do not open the firmware installer unless a NOR backup has been verified this session.
  if [ "$backup_state" = failed ]; then
    echo
    echo "The last backup check (option 4) FAILED, so the installer stays closed."
    echo "Run option 3, cold-boot, then option 4 again and make sure all 3 sectors say MATCH."
    return
  fi
  if [ "$backup_state" != ok ]; then
    echo
    echo "No verified NOR backup yet this session, so the installer stays closed."
    echo "First run option 3 (start backup), cold-boot, then option 4 (download) and confirm"
    echo "all 3 sectors say MATCH. Then this will open."
    return
  fi
  echo
  echo "STOP AND READ: this menu can rewrite the camera's firmware (its steps 6 and 16)."
  echo " - Back up first (options 3 and 4) and only go on if all 3 sectors say MATCH."
  echo " - On the camera, turn Airplane Mode ON and USB Power Supply OFF."
  echo " - Once a rewrite starts, go by the CAMERA'S LIGHT, not this window. The"
  echo "   camera keeps working even if this window shows an error or closes."
  echo " - NEVER remove the battery or unplug USB while the light blinks."
  echo " - Light goes fully off: finished. Wait 3 seconds, unplug USB, then take the"
  echo "   battery out and put it back in."
  echo " - Light stays solid: something failed, possibly AFTER writing began."
  echo "   Leave the battery in and get help before doing anything else."
  echo " - Do one step at a time. Skip its steps 4, 5 and 10: use this menu's 3, 4 and 6."
  read -r -p "Type INSTALLER to open it, or press Return to go back: " a
  [ "$a" = "INSTALLER" ] || return
  camera
}

copy_card() {
  echo; echo "Drives connected now:"; ls -1 /Volumes
  read -r -p "Type the memory card's name exactly (blank to go back): " name
  [ -z "$name" ] && return
  if [ ! -d "/Volumes/$name/DCIM" ]; then
    echo "/Volumes/$name has no DCIM folder, so it doesn't look like a camera card. Stopped."
    return
  fi
  if ! "$PY" -B mac/a1_mac.py install-card "/Volumes/$name"; then
    echo "The copy did not finish. Don't use this card in the camera until it does."
  elif diskutil eject "/Volumes/$name"; then
    echo "The card is safe to take out."
  else
    echo "Eject the card in Finder before taking it out."
  fi
}

backup_state=   # "", "ok" or "failed": set by options 3/4; gates the installer (option 5)
while true; do
  echo
  echo "=== Sony A1 plugin: Mac launcher ==="
  echo "  1. Check the downloaded files and this Mac (no camera needed)"
  echo "  2. Check the camera (does not write to its flash)"
  echo "  3. Start a flash backup on the camera (reads flash only)"
  echo "  4. Download the backup to this Mac (after waiting and a battery pull)"
  echo "  5. Open the full installer menu (CAN rewrite camera firmware)"
  echo "  6. Copy the plugin to a memory card (after the camera steps)"
  echo "  q. Quit"
  read -r -p "Choose: " c || exit 0
  case "$c" in
    1) check_mac ;;
    2) safe_step "Both install steps should say STOCK on an untouched camera." status ;;
    3) safe_step "Now wait a full minute, unplug USB, take the battery out and put it back in, turn the camera on, plug it in again, then choose 4." backup-nor
       case $? in 0) backup_state= ;; esac ;;   # a new backup must be re-verified before the installer
    4) safe_step "All 3 sectors must say MATCH above. If any says UNEXPECTED, stop." fetch-nor-backup
       case $? in 0) backup_state=ok ;; "$WENT_BACK") ;; *) backup_state=failed ;; esac ;;
    5) installer ;;
    6) copy_card ;;
    q|Q) exit 0 ;;
    *) echo "Please choose 1 to 6, or q." ;;
  esac
done
