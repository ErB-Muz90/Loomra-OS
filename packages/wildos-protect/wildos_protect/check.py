"""What this PC has today, read without changing anything.

Everything here is read from the kernel, the firmware variables and the
disk's own LUKS header, so the answer is the same whoever asks. Each part
is read on its own and a part that can't be read says so ("unknown")
instead of stopping the rest: a PC with no TPM, no fingerprint reader or
an unusual disk layout still gets a full answer.
"""

from __future__ import annotations

import glob
import json
import os
import re
import subprocess
import time
from typing import Callable

Runner = Callable[[list[str]], tuple[int, str]]


def run(cmd: list[str]) -> tuple[int, str]:
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=20)
        return p.returncode, p.stdout
    except (OSError, subprocess.TimeoutExpired):
        return 127, ""


def read(path: str, default: str = "") -> str:
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read().strip()
    except OSError:
        return default


def efi_flag(name: str, root: str = "/sys/firmware/efi/efivars") -> bool | None:
    # The first four bytes of an EFI variable are its attributes; the value
    # follows. None when the firmware has no such variable (or no UEFI).
    paths = glob.glob(os.path.join(root, name + "-*"))
    if not paths:
        return None
    try:
        with open(paths[0], "rb") as f:
            data = f.read()
    except OSError:
        return None
    return len(data) > 4 and data[4] == 1


def root_luks(runner: Runner = run) -> dict:
    """The LUKS container under /, and what its header holds."""
    # -s walks down from the mounted device to what it sits on, so the LUKS
    # partition shows up as a child of the opened mapping.
    code, out = runner(["lsblk", "-J", "-s", "-o", "NAME,PATH,TYPE,FSTYPE", _root_source(runner)])
    device = None
    if code == 0:
        try:
            device = _find_crypto(json.loads(out).get("blockdevices", []))
        except ValueError:
            device = None
    if not device:
        return {"encrypted": False}
    code, out = runner(["cryptsetup", "luksDump", "--dump-json-metadata", device])
    info: dict = {"encrypted": True, "device": device}
    if code != 0:
        info["header"] = "unknown"
        return info
    meta = json.loads(out)
    segment = next(iter(meta.get("segments", {}).values()), {})
    info["luks"] = 2
    info["cipher"] = segment.get("encryption", "unknown")
    keyslots = []
    for sid, slot in sorted(meta.get("keyslots", {}).items(), key=lambda kv: int(kv[0])):
        kdf = slot.get("kdf", {})
        keyslots.append({"slot": int(sid), "pbkdf": kdf.get("type"),
                         "memory_kib": kdf.get("memory"), "time": kdf.get("time")})
    info["keyslots"] = keyslots
    key_size = next(iter(meta.get("keyslots", {}).values()), {}).get("key_size")
    info["key_bits"] = key_size * 8 if key_size else None
    tokens = []
    for tid, tok in sorted(meta.get("tokens", {}).items(), key=lambda kv: int(kv[0])):
        tokens.append({
            "token": int(tid),
            "type": tok.get("type"),
            "keyslots": [int(k) for k in tok.get("keyslots", [])],
            # A TPM token without a PIN releases the key to anyone who
            # switches the PC on. Loomra OS never makes one; a PC set up
            # elsewhere might have one, and the score marks it down.
            "pin": bool(tok.get("tpm2-pin") or tok.get("fido2-clientPin-required")),
            "pcrs": tok.get("tpm2-pcrs") or tok.get("tpm2-hash-pcrs"),
            "pcrlock": bool(tok.get("tpm2_pcrlock") or tok.get("tpm2-pcrlock")),
        })
    info["tokens"] = tokens
    return info


def _root_source(runner: Runner) -> str:
    code, out = runner(["findmnt", "-n", "-o", "SOURCE", "/"])
    # Btrfs reports the subvolume too: /dev/mapper/luks-...[/@]
    return re.sub(r"\[.*\]$", "", out.strip()) if code == 0 else "/"


def _find_crypto(devices: list) -> str | None:
    for dev in devices:
        if dev.get("fstype") == "crypto_LUKS":
            return dev.get("path")
        found = _find_crypto(dev.get("children", []))
        if found:
            return found
    return None


def tpm(runner: Runner = run, sysfs: str = "/sys/class/tpm") -> dict:
    devices = sorted(glob.glob(os.path.join(sysfs, "tpm[0-9]*")))
    if not devices:
        return {"present": False}
    dev = devices[0]
    version = read(os.path.join(dev, "tpm_version_major"))
    info = {"present": True, "version": int(version) if version.isdigit() else None}
    code, out = runner(["systemd-analyze", "has-tpm2"])
    # "yes" only when firmware, driver, kernel and the userspace libraries
    # all line up; a missing library is the usual reason for "partial".
    info["usable"] = code == 0
    info["detail"] = out.strip().splitlines()[0] if out.strip() else ""
    maker = read(os.path.join(dev, "device", "description")) or read(os.path.join(dev, "device", "hid"))
    info["maker"] = maker or "unknown"
    return info


def secure_boot() -> dict:
    enabled = efi_flag("SecureBoot")
    if enabled is None:
        return {"uefi": os.path.isdir("/sys/firmware/efi"), "enabled": False, "setup_mode": None}
    return {"uefi": True, "enabled": enabled, "setup_mode": efi_flag("SetupMode")}


def mok(runner: Runner = run) -> dict:
    code, out = runner(["mokutil", "--list-enrolled", "--short"])
    if code == 127:
        return {"tool": False, "keys": []}
    keys = [line.strip() for line in out.splitlines() if line.strip()]
    pending_code, pending = runner(["mokutil", "--list-new", "--short"])
    return {"tool": True, "keys": keys,
            "pending": [line.strip() for line in pending.splitlines() if line.strip()] if pending_code == 0 else []}


def fido2(runner: Runner = run) -> dict:
    code, out = runner(["systemd-cryptenroll", "--fido2-device=list"])
    lines = [line for line in out.splitlines()[1:] if line.strip()] if code == 0 else []
    devices = []
    for line in lines:
        parts = line.split(None, 2)
        devices.append({"path": parts[0], "name": parts[2] if len(parts) > 2 else parts[-1]})
    return {"devices": devices}


def fingerprint(runner: Runner = run) -> dict:
    code, out = runner(["busctl", "--system", "--json=short", "call", "net.reactivated.Fprint",
                        "/net/reactivated/Fprint/Manager", "net.reactivated.Fprint.Manager", "GetDevices"])
    if code != 0:
        return {"reader": False}
    try:
        devices = json.loads(out).get("data", [[]])[0]
    except (ValueError, IndexError):
        devices = []
    return {"reader": bool(devices)}


def memory_and_swap(meminfo: str = "/proc/meminfo", swaps: str = "/proc/swaps") -> dict:
    total_kib = 0
    for line in read(meminfo).splitlines():
        if line.startswith("MemTotal:"):
            total_kib = int(line.split()[1])
    disk_swap_kib = 0
    for line in read(swaps).splitlines()[1:]:
        fields = line.split()
        # zram lives in memory, so it holds nothing across a power-off.
        if len(fields) >= 3 and not fields[0].startswith("/dev/zram"):
            disk_swap_kib += int(fields[2])
    return {"ram_mib": total_kib // 1024, "disk_swap_mib": disk_swap_kib // 1024,
            "swap_fits_ram": disk_swap_kib >= total_kib > 0}


def power(cmdline_path: str = "/proc/cmdline") -> dict:
    disk = read("/sys/power/disk")
    cmdline = read(cmdline_path)
    lockdown = re.search(r"\[(\w+)\]", read("/sys/kernel/security/lockdown"))
    return {
        # Debian's signed kernel locks itself down under Secure Boot, and
        # lockdown switches hibernation off: "[disabled]".
        "hibernate": bool(disk) and "[disabled]" not in disk,
        "sleep_states": read("/sys/power/mem_sleep").split(),
        "lockdown": lockdown.group(1) if lockdown else "unknown",
        "resume_set": "resume=" in cmdline,
        "resume_offset_set": "resume_offset=" in cmdline,
    }


def nvidia(pci: str = "/sys/bus/pci/devices") -> dict:
    present = any(read(os.path.join(d, "vendor")) == "0x10de" and read(os.path.join(d, "class")).startswith("0x03")
                  for d in glob.glob(os.path.join(pci, "*")))
    return {"present": present, "driver_loaded": os.path.isdir("/sys/module/nvidia")}


def firmware() -> dict:
    dmi = "/sys/class/dmi/id"
    return {k: read(os.path.join(dmi, k), "unknown")
            for k in ("sys_vendor", "product_name", "product_version", "bios_vendor", "bios_version")}


def check(runner: Runner = run) -> dict:
    started = time.monotonic()
    state = {
        "disk": root_luks(runner),
        "tpm": tpm(runner),
        "secure_boot": secure_boot(),
        "mok": mok(runner),
        "fido2": fido2(runner),
        "fingerprint": fingerprint(runner),
        "memory": memory_and_swap(),
        "power": power(),
        "nvidia": nvidia(),
        "firmware": firmware(),
        # Secure Boot's databases changed and the TPM's new policy couldn't
        # be worked out ("1"), or shim was updated ("shim"): the next start
        # may ask for the recovery key, and Settings says so beforehand.
        "tpm_policy": {
                       "warning": read("/var/lib/wildos-protect/relock-failed") or None},
    }
    state["seconds"] = round(time.monotonic() - started, 2)
    return state
