"""wildos-cold: sleep with the disk's key wiped from memory.

Lockdown and "sleep that turns cold" both end here. While the disk is
still open this copies the start-up image (which already holds
cryptsetup, the YubiKey and TPM token plugins, Plymouth and the Loomra OS
start-up screen) into memory, moves the screen away from the desktop and
freezes everything signed in. cold-resume.sh then runs from that copy:
it suspends the disk, which wipes its key, sleeps, and on waking asks
for a way back through the start-up screen.

Debian's cryptsetup-suspend does the same with initramfs-tools, which
Loomra OS doesn't use; this is the dracut equivalent.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys

from . import check, steps, strength

ROOT = "/run/wildos-cold"
RESUME = "/usr/lib/wildos-protect/cold-resume.sh"
# A virtual terminal with no session on it. Switching there makes logind
# take the screen from the desktop, so the start-up screen can draw.
SPARE_VT = "12"
FROZEN = ("machine.slice", "user.slice")
# Tools cold-resume.sh needs that the start-up image may lack.
EXTRA = ["/usr/bin/od", "/usr/bin/tr", "/usr/bin/grep"]


def sh(*cmd, check_ok=True):
    return subprocess.run(cmd, check=check_ok, capture_output=True, text=True)


def mapping() -> tuple[str, str]:
    out = sh("dmsetup", "ls", "--target", "crypt").stdout
    names = [line.split()[0] for line in out.splitlines() if line.startswith("luks-")]
    if not names:
        raise SystemExit("no open LUKS disk")
    device = check.root_luks()["device"]
    return names[0], device


def order(mode: str, device: str) -> tuple[str, str]:
    """The ways back, in the order set in Protect this PC."""
    conf = strength.settings()
    tokens = json.loads(sh("cryptsetup", "luksDump", "--dump-json-metadata", device).stdout).get("tokens", {})
    types = {t.get("type") for t in tokens.values()}
    if mode == "lockdown" and conf.get("lockdown_password") == "on":
        _, slot = steps._token_slot(device, steps.LOCKDOWN_TOKEN)
        if slot is not None:
            return "lockdown", str(slot)
    ways = [w for w, t in (("fido2", "systemd-fido2"), ("tpm2", "systemd-tpm2")) if t in types]
    return " ".join(ways + ["password"]), ""


def copy_with_libs(path: str):
    out = sh("ldd", path, check_ok=False).stdout
    files = [path] + [w for line in out.splitlines() for w in line.split() if w.startswith("/")]
    for f in files:
        for p in {f, os.path.realpath(f)}:
            dest = ROOT + p
            if not os.path.exists(dest):
                os.makedirs(os.path.dirname(dest), exist_ok=True)
                shutil.copy2(os.path.realpath(p), dest)


def build():
    sh("umount", "-R", ROOT, check_ok=False)
    os.makedirs(ROOT, exist_ok=True)
    sh("mount", "-t", "tmpfs", "-o", "size=512m,mode=0700", "tmpfs", ROOT)
    # Private, and every bind below one-way (slave): / is a shared mount, so
    # without this, unmounting the copy afterwards would unmount the real
    # /dev, /sys and /run/udev too (seen on the test VM).
    sh("mount", "--make-rprivate", ROOT)
    image = f"/boot/initrd.img-{os.uname().release}"
    subprocess.run(["lsinitrd", "--unpack", image], cwd=ROOT, check=True, capture_output=True)
    for tool in EXTRA:
        copy_with_libs(tool)
    shutil.copy2(RESUME, ROOT + "/cold-resume.sh")
    for d in ("dev", "sys", "proc"):
        os.makedirs(f"{ROOT}/{d}", exist_ok=True)
        sh("mount", "--rbind", f"/{d}", f"{ROOT}/{d}")
        sh("mount", "--make-rslave", f"{ROOT}/{d}")
    os.makedirs(f"{ROOT}/run", exist_ok=True)
    sh("mount", "-t", "tmpfs", "tmpfs", f"{ROOT}/run")
    # Plymouth only takes the graphics card once udev says it is ready; with
    # no udev data it falls back to plain text on the console.
    os.makedirs(f"{ROOT}/run/udev", exist_ok=True)
    sh("mount", "--bind", "-o", "ro", "/run/udev", f"{ROOT}/run/udev")
    sh("mount", "--make-rslave", f"{ROOT}/run/udev")


VT_ACTIVATE = 0x5606
VT_WAITACTIVE = 0x5607


FIRMWARE = "/lib/firmware"
FIRMWARE_SEEN = "/var/lib/wildos-protect/firmware-seen"
FIRMWARE_NAME = re.compile(r"[A-Za-z0-9_.+/-]+\.(?:ucode|bin|sfi|ddc|ri|tplg|pnvm|fw|sbin|db|p7s|hex|img|dat)\b")


def warm_firmware():
    """Reads the firmware of every driver into memory.

    On its way to sleep the kernel reads each driver's firmware again so it
    is cached for waking (fw_pm_notify). With the disk locked that read
    never finishes and the PC hangs, screen lit and black. Files already in
    memory are read from there, so the disk is never asked.

    The names come from what loaded drivers declare, from the kernel log
    (Bluetooth and sound firmware is often not declared) and from every
    earlier sleep, as the log loses its start in a long session."""
    names = set()
    try:
        with open("/proc/modules", encoding="utf-8") as f:
            modules = [line.split()[0] for line in f if line.strip()]
        p = subprocess.run(["modinfo", "-F", "firmware", *modules], capture_output=True, text=True)
        names.update(n.strip() for n in p.stdout.splitlines() if n.strip())
    except (OSError, subprocess.SubprocessError):
        pass
    p = subprocess.run(["dmesg"], capture_output=True, text=True)
    logged = set(FIRMWARE_NAME.findall(p.stdout))
    try:
        with open(FIRMWARE_SEEN, encoding="utf-8") as f:
            logged.update(line.strip() for line in f if line.strip())
    except OSError:
        pass
    # The log often gives a bare file name (QuZ-a0-hr-b0-77.ucode for
    # iwlwifi-QuZ-a0-hr-b0-77.ucode), so it is matched against every file.
    found = set()
    for top, _dirs, files in os.walk(FIRMWARE):
        for fn in files:
            rel = os.path.relpath(os.path.join(top, fn), FIRMWARE)
            plain = re.sub(r"\.(zst|xz)$", "", rel)
            if plain in names or any(plain == n or plain.endswith("-" + n) or plain.endswith("/" + n) for n in logged):
                found.add(rel)
    for rel in found:
        try:
            with open(os.path.join(FIRMWARE, rel), "rb") as f:
                while f.read(1 << 20):
                    pass
        except OSError:
            continue
    try:
        os.makedirs(os.path.dirname(FIRMWARE_SEEN), exist_ok=True)
        with open(FIRMWARE_SEEN, "w", encoding="utf-8") as f:
            f.write("".join(n + "\n" for n in sorted(logged)))
    except OSError:
        pass


def active_vt() -> int | None:
    try:
        with open("/sys/class/tty/tty0/active", encoding="ascii") as f:
            return int(f.read().strip().removeprefix("tty"))
    except (OSError, ValueError):
        return None


def switch_vt(n: int):
    """Switches the screen to virtual terminal n and waits until it has.

    chvt can't find a console from a system service (it has no terminal),
    so this does what chvt does through /dev/tty0 itself. logind sees the
    switch and takes the screen from the desktop, or gives it back.
    """
    import fcntl
    fd = os.open("/dev/tty0", os.O_RDWR | os.O_NOCTTY)
    try:
        fcntl.ioctl(fd, VT_ACTIVATE, n)
        fcntl.ioctl(fd, VT_WAITACTIVE, n)
    finally:
        os.close(fd)


def teardown():
    # Lazily: /dev and /sys carry mounts of their own, and Plymouth may
    # take a moment to let go of the screen.
    sh("umount", "-R", "-l", ROOT, check_ok=False)
    shutil.rmtree(ROOT, ignore_errors=True)


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "sleep"
    name, device = mapping()
    ways, slot = order(mode, device)
    build()
    vt = active_vt()
    frozen = False
    resumed = False
    try:
        switch_vt(int(SPARE_VT))
        warm_firmware()
        os.sync()
        # Everyone signed in, and the virtual machines (Windows mode runs
        # under system libvirt, in machine.slice). A VM left running would
        # keep asking for its disk between waking and the PIN, get no
        # answer, and could give up on it.
        for slice_ in FROZEN:
            sh("systemctl", "freeze", slice_, check_ok=False)
        frozen = True
        p = subprocess.run(["chroot", ROOT, "/bin/sh", "/cold-resume.sh", name, ways, slot], check=False)
        resumed = p.returncode == 0
    finally:
        if frozen:
            for slice_ in reversed(FROZEN):
                sh("systemctl", "thaw", slice_, check_ok=False)
        if vt:
            switch_vt(vt)
        teardown()
    # Woken with the lockdown password: the other ways open again. If the PC
    # never went cold they stay shut until that password is typed.
    if mode == "lockdown" and resumed:
        steps.lockdown_release()
