"""Windows mode on the Windows already installed on this PC.

Instead of a fresh Windows on a disk image, the virtual PC boots the
person's own Windows partition where it is, so their programs, files and
settings are all there and the PC still starts that Windows natively too.

The virtual PC sees a disk the same size and layout as the real one,
built with device-mapper from three pieces:

  head  a private copy of everything before the Windows partition (the
        partition table, the EFI partition, Microsoft's reserved one)
  live  the Windows partition itself
  tail  a private copy of everything after it (the recovery partition and
        the backup partition table)

The partition table and every identifier in it are the real ones, so
Windows' boot configuration finds its partition exactly as it does on the
hardware. The EFI partition the virtual PC boots from is only a copy:
nothing in the virtual PC can write to the real one, which Loomra OS starts
from on many PCs.

Only one of Loomra OS and Windows can have the partition open at a time.
device-mapper claims the partition for itself, so while the virtual PC's
disk exists the kernel refuses to mount it, and while Loomra OS has it
mounted the disk can't be put together. attach() takes the partition from
Loomra OS (unmounting it) and detach() gives it back once Windows has shut
down. A Windows saved to disk would come back to a partition Loomra OS or
the native Windows may have changed meanwhile, so this Windows is never
saved, only paused and shut down (Service.save_ok).
"""

import glob
import json
import os
import re
import shutil
import subprocess
import tempfile

from . import config

DIR = os.path.join(config.STATE_DIR, "existing")
HEAD = os.path.join(DIR, "head.img")
TAIL = os.path.join(DIR, "tail.img")
DM_NAME = "wildos-windows-disk"
# Where Loomra OS had the partition mounted before Windows took it, for
# give_back, which the libvirt hook runs in a process of its own. In /run:
# after a restart the PC mounts it from fstab anyway.
RELEASED = "/run/wildos-winmode-released.json"
DISK = "/dev/mapper/" + DM_NAME
SECTOR = 512

# The service that starts Windows mode's setup inside Windows at its first
# start in the virtual PC (adopt.ps1). It does nothing when Windows starts on
# the PC's own hardware, and setup.ps1 removes it once setup has finished.
ADOPT_SERVICE = "WildOSAdopt"
ADOPT_DIR = "ProgramData/WildOS"


class Busy(RuntimeError):
    """Loomra OS is using the Windows partition, so Windows can't have it."""


def log(*parts):
    print("winmoded: existing:", *parts, flush=True)


def _run(args, check=True, timeout=60, **kw):
    p = subprocess.run(args, capture_output=True, text=True, timeout=timeout, **kw)
    if check and p.returncode != 0:
        raise RuntimeError(f"{os.path.basename(args[0])}: {(p.stderr or p.stdout).strip()[-300:]}")
    return p.stdout


def _read(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return ""


def blkid(dev):
    out = _run(["blkid", "-o", "export", dev], check=False)
    return dict(line.split("=", 1) for line in out.splitlines() if "=" in line)


def partition_info(dev):
    """Where a partition sits on its disk, in bytes, from sysfs."""
    name = os.path.basename(os.path.realpath(dev))
    sys_part = f"/sys/class/block/{name}"
    parent = os.path.basename(os.path.dirname(os.path.realpath(sys_part)))
    start = int(_read(f"{sys_part}/start")) * SECTOR
    size = int(_read(f"{sys_part}/size")) * SECTOR
    disk_size = int(_read(f"/sys/class/block/{parent}/size")) * SECTOR
    return {"device": "/dev/" + name, "disk": "/dev/" + parent, "start": start, "size": size, "disk_size": disk_size}


def by_partuuid(partuuid):
    path = f"/dev/disk/by-partuuid/{partuuid.lower()}"
    return os.path.realpath(path) if os.path.exists(path) else None


def mountpoints(dev):
    dev = os.path.realpath(dev)
    out = []
    with open("/proc/self/mountinfo") as f:
        for line in f:
            parts = line.split()
            sep = parts.index("-")
            if os.path.realpath(parts[sep + 2]) == dev:
                out.append(parts[4].replace("\\040", " "))
    return out


def hive_value(hive, key, name):
    p = subprocess.run(["hivexget", hive, key, name], capture_output=True, text=True, timeout=30)
    return p.stdout.strip() if p.returncode == 0 else ""


def local_accounts(sam):
    """The names of the people's own accounts, not Windows' built-in ones."""
    p = subprocess.run(["hivexsh", sam], input="cd SAM\\Domains\\Account\\Users\\Names\nls\n",
                       capture_output=True, text=True, timeout=30)
    builtin = {"administrator", "defaultaccount", "guest", "wdagutilityaccount"}
    return [n for n in p.stdout.split("\n") if n.strip() and n.strip().lower() not in builtin]


def microsoft_accounts(sam):
    """The accounts tied to a Microsoft account, whose password for Windows
    mode is the Microsoft account's, not their PIN (the setup window says so)."""
    found = []
    for name in local_accounts(sam):
        p = subprocess.run(["hivexsh", sam], input=f"cd SAM\\Domains\\Account\\Users\\Names\\{name}\nlsval\n",
                           capture_output=True, text=True, timeout=30)
        m = re.search(r"hex\((\w+)\)", p.stdout)
        if not m:
            continue
        rid = int(m.group(1))  # hivexsh shows the value type, which is the RID, in decimal
        p = subprocess.run(["hivexsh", sam], input=f"cd SAM\\Domains\\Account\\Users\\{rid:08X}\nlsval\n",
                           capture_output=True, text=True, timeout=30)
        if '"InternetUserName"' in p.stdout:
            found.append(name)
    return found


class Mounted:
    """The Windows partition's files: where Loomra OS has it mounted already,
    or mounted for the moment (read-only unless asked) and unmounted after."""

    def __init__(self, dev, write=False):
        self.dev, self.write, self.tmp = dev, write, None

    def __enter__(self):
        for mp in mountpoints(self.dev):
            if not self.write or "rw" in _mount_options(mp):
                return mp
        self.tmp = tempfile.mkdtemp(prefix="wildos-windows-")
        opts = "rw" if self.write else "ro"
        _run(["mount", "-t", "ntfs3", "-o", opts, self.dev, self.tmp], check=False)
        if not os.path.isdir(os.path.join(self.tmp, "Windows")):
            # The kernel driver is called ntfs on newer kernels.
            _run(["mount", "-t", "ntfs", "-o", opts, self.dev, self.tmp])
        return self.tmp

    def __exit__(self, *exc):
        if self.tmp:
            subprocess.run(["umount", self.tmp], capture_output=True)
            os.rmdir(self.tmp)


def _mount_options(mp):
    with open("/proc/self/mountinfo") as f:
        for line in f:
            parts = line.split()
            if parts[4] == mp:
                return parts[5].split(",")
    return []


def _find_ci(root, *names):
    """A path under an NTFS root matched without regard to case."""
    path = root
    for name in names:
        try:
            match = next((e for e in os.listdir(path) if e.lower() == name.lower()), None)
        except OSError:
            return None
        if match is None:
            return None
        path = os.path.join(path, match)
    return path


def lettered_partitions(system):
    """Windows' drive letters for GPT partitions, from MountedDevices:
    {letter: partuuid}. Windows finds each by its partition's own ID, so a
    partition shown to it with that ID gets its usual letter back."""
    p = subprocess.run(["hivexsh", system], input="cd MountedDevices\nlsval\n", capture_output=True, text=True, timeout=30)
    out = {}
    for m in re.finditer(r'"\\\\DosDevices\\\\([A-Z]):"=hex\(3\):([0-9a-f,]+)', p.stdout):
        raw = bytes.fromhex(m.group(2).replace(",", ""))
        if raw.startswith(b"DMIO:ID:") and len(raw) == 24:
            g = raw[8:]
            out[m.group(1)] = "-".join([g[3::-1].hex(), g[5:3:-1].hex(), g[7:5:-1].hex(), g[8:10].hex(), g[10:].hex()])
    return out


def describe(root):
    """What setup needs to know about the Windows under `root`."""
    config_dir = _find_ci(root, "Windows", "System32", "config")
    if not config_dir:
        return None
    software = _find_ci(config_dir, "SOFTWARE")
    system = _find_ci(config_dir, "SYSTEM")
    sam = _find_ci(config_dir, "SAM")
    cv = "Microsoft\\Windows NT\\CurrentVersion"
    build = hive_value(software, cv, "CurrentBuild")
    current = hive_value(system, "Select", "Current") or "1"
    cs = f"ControlSet{int(current):03d}"
    return {
        "edition": hive_value(software, cv, "EditionID"),
        "release": hive_value(software, cv, "DisplayVersion"),
        "build": build,
        "windows11": build.isdigit() and int(build) >= 22000,
        "computer": hive_value(system, f"{cs}\\Control\\ComputerName\\ComputerName", "ComputerName"),
        "accounts": local_accounts(sam),
        "microsoft": microsoft_accounts(sam),
        # Its other drives (D: and on) that are on this PC now.
        "drives": [{"letter": letter, "partuuid": pu} for letter, pu in sorted(lettered_partitions(system).items())
                   if letter != "C" and by_partuuid(pu)],
        # A Windows hibernated, or shut down with Fast Startup, has the
        # partition half written in a memory image; starting it anywhere
        # but from that image would lose that.
        "hibernated": bool(_find_ci(root, "hiberfil.sys")),
    }


def candidates():
    """Every Windows installed on this PC's disks, newest first."""
    found = []
    for dev in sorted(glob.glob("/sys/class/block/*/partition")):
        name = os.path.basename(os.path.dirname(dev))
        path = "/dev/" + name
        tags = blkid(path)
        if tags.get("TYPE") not in ("ntfs", "ntfs3"):
            continue
        try:
            with Mounted(path) as root:
                info = describe(root)
        except (RuntimeError, OSError) as e:
            log(f"couldn't look inside {path}: {e}")
            continue
        if not info:
            continue
        info.update(partition_info(path), partuuid=tags.get("PARTUUID", ""), uuid=tags.get("UUID", ""),
                    mounts=mountpoints(path))
        found.append(info)
    found.sort(key=lambda i: int(i["build"] or 0), reverse=True)
    return found


def _copy_range(src, dst, start, length):
    with open(src, "rb") as s, open(dst + ".new", "wb") as d:
        s.seek(start)
        left = length
        while left:
            block = s.read(min(left, 8 * 1024 * 1024))
            if not block:
                raise RuntimeError(f"{src} ended early")
            d.write(block)
            left -= len(block)
    os.chmod(dst + ".new", 0o600)
    os.replace(dst + ".new", dst)


def prepare(part):
    """Makes the private head and tail copies for the partition described
    by `part` (partition_info), and points the copied EFI partition's
    fallback boot path at Windows Boot Manager."""
    os.makedirs(DIR, mode=0o700, exist_ok=True)
    # Not copy-on-write on Btrfs: the copies are written in place like a disk.
    subprocess.run(["chattr", "+C", DIR], capture_output=True)
    head = part["start"]
    tail_start = part["start"] + part["size"]
    _copy_range(part["disk"], HEAD, 0, head)
    _copy_range(part["disk"], TAIL, tail_start, part["disk_size"] - tail_start)
    fix_fallback_boot(HEAD, part)
    log(f"copied the {head // 2**20} MiB before and {(part['disk_size'] - tail_start) // 2**20} MiB after the Windows partition")


def esp_before(part):
    """The EFI partition on the same disk ahead of the Windows partition,
    as (start, size) in bytes."""
    disk = os.path.basename(part["disk"])
    for sys_part in sorted(glob.glob(f"/sys/class/block/{disk}/{disk}*")):
        name = os.path.basename(sys_part)
        kind = _run(["lsblk", "-dno", "PARTTYPE", "/dev/" + name], check=False).strip().lower()
        if kind != "c12a7328-f81f-11d2-ba4b-00a0c93ec93b":
            continue
        start = int(_read(f"{sys_part}/start")) * SECTOR
        size = int(_read(f"{sys_part}/size")) * SECTOR
        if start + size <= part["start"]:
            return start, size
    return None


def fix_fallback_boot(image, part):
    """A fresh virtual PC has no boot entries, so it starts \\EFI\\BOOT\\
    BOOTX64.EFI from the first EFI partition it finds. On a PC that also
    starts Loomra OS that is often Loomra OS's own loader; in the copy it is
    Windows Boot Manager instead. The copy's partition table describes the
    whole disk, which Linux won't read from a file this short, so the EFI
    partition is found on the real disk and opened at the same place."""
    where = esp_before(part)
    if not where:
        raise RuntimeError("the disk has no EFI partition before Windows")
    loop = _run(["losetup", "--find", "--show", "--offset", str(where[0]), "--sizelimit", str(where[1]), image]).strip()
    try:
        mnt = tempfile.mkdtemp(prefix="wildos-esp-")
        _run(["mount", "-t", "vfat", loop, mnt])
        try:
            bootmgr = _find_ci(mnt, "EFI", "Microsoft", "Boot", "bootmgfw.efi")
            if not bootmgr:
                raise RuntimeError("the EFI partition has no Windows Boot Manager")
            efi = _find_ci(mnt, "EFI")
            boot = _find_ci(efi, "BOOT") or os.path.join(efi, "BOOT")
            os.makedirs(boot, exist_ok=True)
            target = _find_ci(boot, "BOOTX64.EFI") or os.path.join(boot, "BOOTX64.EFI")
            shutil.copyfile(bootmgr, target)
        finally:
            subprocess.run(["umount", mnt], capture_output=True)
            os.rmdir(mnt)
    finally:
        subprocess.run(["losetup", "-d", loop], capture_output=True)


def attached():
    return os.path.exists(DISK)


def _holders(mp):
    """The programs keeping `mp` busy, for the message: "name (pid)".
    fuser's stdout holds only the PIDs; its stderr table mixes in the mount
    point and kernel lines, and its COMMAND column is /proc/PID/comm, which
    for a helper started from a versioned binary is just "2.1.340". The
    program's own first argument names it properly."""
    p = subprocess.run(["fuser", "-m", mp], capture_output=True, text=True, timeout=20)
    found = {}
    for pid in re.findall(r"\d+", p.stdout or ""):
        try:
            with open(f"/proc/{pid}/cmdline", "rb") as f:
                argv0 = f.read().split(b"\0", 1)[0].decode(errors="replace")
            # Chromium-based apps rewrite their title into one long string
            name = os.path.basename(argv0.split(" ", 1)[0])
            if not name:
                with open(f"/proc/{pid}/comm") as f:
                    name = f.read().strip()
        except OSError:
            continue
        found.setdefault(name or "a program", []).append(pid)
    return [f"{name} ({', '.join(pids[:3])}{', ...' if len(pids) > 3 else ''})"
            for name, pids in sorted(found.items())]


def _unit_for(mp):
    out = subprocess.run(["systemd-escape", "--path", "--suffix=mount", mp], capture_output=True, text=True)
    return out.stdout.strip()


def _mounts(dev):
    """How Loomra OS has the partition mounted: [{point, type, options}]."""
    dev = os.path.realpath(dev)
    out = []
    with open("/proc/self/mountinfo") as f:
        for line in f:
            parts = line.split()
            sep = parts.index("-")
            if os.path.realpath(parts[sep + 2]) == dev:
                out.append({"point": parts[4].replace("\\040", " "), "type": parts[sep + 1],
                            "options": ",".join(dict.fromkeys(o for o in (parts[5] + "," + parts[sep + 3]).split(",") if o)),
                            "dev": dev})
    return out


def release_from_host(dev):
    """Unmounts the partition everywhere Loomra OS has it. Returns how it was
    mounted, for give_back. Busy, naming what is using it, if it can't."""
    points = _mounts(dev)
    for m in points:
        mp = m["point"]
        subprocess.run(["systemctl", "stop", _unit_for(mp)], capture_output=True, text=True, timeout=60)
        if mp in mountpoints(dev):
            subprocess.run(["umount", mp], capture_output=True, text=True, timeout=60)
        if mp in mountpoints(dev):
            who = _holders(mp)
            raise Busy(("Windows can't start while " + ", ".join(who) + f" is using files in {mp}. Close it and try again.")
                       if who else f"Windows can't start while Loomra OS is using {mp}. Close anything open from it and try again.")
    _release_elsewhere(dev)
    return points


def _release_elsewhere(dev):
    """A service with private mounts (Debian's jitterentropy-rngd has
    MountFlags=private) keeps its own copy of every mount there was when it
    started, and an unmount here never reaches it. That copy keeps the
    partition open, and device-mapper then refuses it as busy. Those copies
    go too; a service can't use them anyway, since its sandbox hides the
    drives."""
    rdev = os.stat(dev).st_rdev
    want = f"{os.major(rdev)}:{os.minor(rdev)}"
    own = os.readlink("/proc/self/ns/mnt")
    done, left = set(), []
    for pid in filter(str.isdigit, os.listdir("/proc")):
        try:
            ns = os.readlink(f"/proc/{pid}/ns/mnt")
            if ns == own or ns in done:
                continue
            with open(f"/proc/{pid}/mountinfo") as f:
                points = [line.split()[4].replace("\\040", " ") for line in f if line.split()[2] == want]
        except OSError:
            continue
        done.add(ns)
        # Deepest first, in case one is mounted inside another.
        for mp in sorted(points, key=len, reverse=True):
            p = subprocess.run(["nsenter", f"--mount=/proc/{pid}/ns/mnt", "umount", mp],
                               capture_output=True, text=True, timeout=30)
            if p.returncode != 0:
                p = subprocess.run(["nsenter", f"--mount=/proc/{pid}/ns/mnt", "umount", "-l", mp],
                                   capture_output=True, text=True, timeout=30)
            if p.returncode == 0:
                log(f"unmounted {mp} in {_comm(pid)}'s own view of the drives")
            else:
                left.append(_comm(pid))
    if left:
        raise Busy("Windows can't start while " + ", ".join(sorted(set(left))) + " is holding on to the drive. Restart the PC and try again.")


def _comm(pid):
    try:
        with open(f"/proc/{pid}/comm") as f:
            return f.read().strip()
    except OSError:
        return "a service"


def _remember_released(points):
    if not points:
        return
    try:
        with open(RELEASED) as f:
            known = json.load(f)
    except (OSError, ValueError):
        known = []
    with open(RELEASED, "w") as f:
        json.dump(known + points, f)


def attach(rec):
    """Puts the virtual PC's disk together from the partition recorded in
    `rec` (state["existing"]). Loomra OS gives the partition up first."""
    if attached():
        attach_drives(rec)
        return DISK
    dev = by_partuuid(rec["partuuid"])
    if not dev:
        raise RuntimeError("The disk Windows is on isn't connected.")
    part = partition_info(dev)
    if part["start"] != rec["start"] or part["size"] != rec["size"]:
        # The partition was moved or resized since setup: the copies around
        # it would no longer match the disk.
        raise RuntimeError("The Windows partition has changed size since Windows mode was set up. Set Windows mode up again.")
    for path in (HEAD, TAIL):
        if not os.path.exists(path):
            raise RuntimeError("Windows mode's copy of the disk's start-up area is missing. Set Windows mode up again.")
    _remember_released(release_from_host(dev))
    loops = []
    try:
        for path in (HEAD, TAIL):
            loops.append(_run(["losetup", "--find", "--show", path]).strip())
        h, s = rec["start"] // SECTOR, rec["size"] // SECTOR
        t = os.path.getsize(TAIL) // SECTOR
        table = (f"0 {h} linear {loops[0]} 0\n"
                 f"{h} {s} linear {dev} 0\n"
                 f"{h + s} {t} linear {loops[1]} 0\n")
        _run(["dmsetup", "create", DM_NAME], input=table)
    except Exception:
        for loop in loops:
            subprocess.run(["losetup", "-d", loop], capture_output=True)
        give_back()
        raise
    # The loop devices go away by themselves once device-mapper lets go.
    for loop in loops:
        subprocess.run(["losetup", "-d", loop], capture_output=True)
    log("Windows' partition is the virtual PC's now")
    attach_drives(rec)
    return DISK


def attach_drives(rec):
    for drive in rec.get("drives") or []:
        try:
            attach_drive(drive)
        except Busy:
            detach(rec)
            raise
        except (RuntimeError, OSError, subprocess.SubprocessError) as e:
            # Windows still starts; that drive is missing from it this time.
            log(f"drive {drive.get('letter')}: couldn't give it to Windows:", e)


def drive_dm(drive):
    return f"wildos-windows-drive-{drive['letter'].lower()}"


def drive_files(drive):
    base = os.path.join(DIR, f"drive-{drive['letter'].lower()}")
    return base + "-head.img", base + "-tail.img"


def prepare_drive(drive, dev):
    """A disk of its own for one of Windows' other drives, which shares its
    physical disk with Loomra OS: a partition table made here, with that
    disk's ID and only this partition, at the same place and with the same
    ID, around the live partition. Windows sees nothing else on that disk."""
    part = partition_info(dev)
    head, tail = drive_files(drive)
    name = os.path.basename(part["disk"])
    pttype = _run(["lsblk", "-dno", "PARTTYPE", dev]).strip()
    disk_id = _run(["blkid", "-p", "-o", "value", "-s", "PTUUID", part["disk"]], check=False).strip()
    first, sectors = part["start"] // SECTOR, part["size"] // SECTOR
    # Room for the backup partition table after it, as on a real disk.
    total = part["start"] + part["size"] + 2 ** 20
    os.makedirs(DIR, mode=0o700, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=DIR, suffix=".img", delete=False) as f:
        img = f.name
    try:
        os.truncate(img, total)
        script = ("label: gpt\n" + (f"label-id: {disk_id}\n" if valid_uuid(disk_id) else "")
                  + f"first-lba: {min(first, 2048)}\n"
                  + f"start={first}, size={sectors}, type={pttype}, uuid={drive['partuuid']}\n")
        _run(["sfdisk", "--no-reread", "--no-tell-kernel", "-q", img], input=script)
        _copy_range(img, head, 0, part["start"])
        _copy_range(img, tail, part["start"] + part["size"], total - part["start"] - part["size"])
    finally:
        os.remove(img)
    log(f"drive {drive['letter']}: made its own partition table around {name}'s partition")
    return part


def attach_drive(drive):
    if os.path.exists("/dev/mapper/" + drive_dm(drive)):
        return
    dev = by_partuuid(drive["partuuid"])
    if not dev:
        raise RuntimeError("its disk isn't connected")
    head, tail = drive_files(drive)
    part = partition_info(dev)
    if not (os.path.exists(head) and os.path.exists(tail)) or os.path.getsize(head) != part["start"]:
        prepare_drive(drive, dev)
    _remember_released(release_from_host(dev))
    loops = []
    try:
        for path in (head, tail):
            loops.append(_run(["losetup", "--find", "--show", path]).strip())
        h, n = part["start"] // SECTOR, part["size"] // SECTOR
        t = os.path.getsize(tail) // SECTOR
        _run(["dmsetup", "create", drive_dm(drive)],
             input=f"0 {h} linear {loops[0]} 0\n{h} {n} linear {dev} 0\n{h + n} {t} linear {loops[1]} 0\n")
    finally:
        for loop in loops:
            subprocess.run(["losetup", "-d", loop], capture_output=True)
    log(f"drive {drive['letter']}: the virtual PC's now")


def detach(rec):
    """Takes the virtual PC's disk apart and gives the partition back to
    Loomra OS, mounted where it was. Only once Windows is off."""
    ok = True
    for drive in rec.get("drives") or []:
        name = drive_dm(drive)
        if os.path.exists("/dev/mapper/" + name):
            p = subprocess.run(["dmsetup", "remove", "--retry", name], capture_output=True, text=True, timeout=60)
            if p.returncode != 0:
                log(f"drive {drive['letter']}: couldn't take it back:", p.stderr.strip())
                ok = False
    if attached():
        p = subprocess.run(["dmsetup", "remove", "--retry", DM_NAME], capture_output=True, text=True, timeout=60)
        if p.returncode != 0:
            log("couldn't take the virtual PC's disk apart:", p.stderr.strip())
            return False
        log("Windows' partition is back with Loomra OS")
    if ok:
        give_back()
    return ok


def give_back():
    try:
        with open(RELEASED) as f:
            points = json.load(f)
    except (OSError, ValueError):
        return
    for m in points:
        if isinstance(m, str):
            m = {"point": m}
        mp = m["point"]
        subprocess.run(["systemctl", "start", _unit_for(mp)], capture_output=True, timeout=60)
        if m.get("dev") and mp not in mountpoints(m["dev"]):
            # Mounted by the desktop (udisks), with no fstab line to start
            # again from: mounted as it was.
            os.makedirs(mp, exist_ok=True)
            p = subprocess.run(["mount", "-t", m["type"], "-o", m["options"], m["dev"], mp], capture_output=True, text=True, timeout=60)
            if p.returncode != 0:
                log(f"couldn't mount {mp} again:", p.stderr.strip())
    os.remove(RELEASED)


ADOPT_PS1 = r"""# Loomra OS Windows mode: starts setup inside Windows the first time it
# starts in Windows mode's virtual PC. On this PC's own hardware there is no
# QEMU disk and no setup disc, so it does nothing.
if (-not (Get-CimInstance Win32_DiskDrive | Where-Object { $_.Model -match 'QEMU' })) { exit 0 }
$deadline = (Get-Date).AddSeconds(120)
do {
    $cd = Get-PSDrive -PSProvider FileSystem | Where-Object { Test-Path "$($_.Root)wildos\setup.ps1" } | Select-Object -First 1
    if ($cd) { break }
    Start-Sleep -Seconds 3
} while ((Get-Date) -lt $deadline)
if (-not $cd) { exit 0 }
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$($cd.Root)wildos\setup.ps1"
"""


def inject(dev):
    """Gets Windows to run Windows mode's setup at its first start in the
    virtual PC, with nobody signed in: adopt.ps1 in ProgramData and a
    service that starts it, added to the registry while Windows is off.
    The SYSTEM hive is backed up beside the head copy first."""
    with Mounted(dev, write=True) as root:
        target = os.path.join(root, *ADOPT_DIR.split("/"))
        os.makedirs(target, exist_ok=True)
        with open(os.path.join(target, "adopt.ps1"), "w", encoding="utf-8", newline="\r\n") as f:
            f.write(ADOPT_PS1)
        system = _find_ci(root, "Windows", "System32", "config", "SYSTEM")
        backup = os.path.join(DIR, "SYSTEM.before-windows-mode")
        if not os.path.exists(backup):
            shutil.copyfile(system, backup)
            os.chmod(backup, 0o600)
        current = hive_value(system, "Select", "Current") or "1"
        key = f"HKEY_LOCAL_MACHINE\\SYSTEM\\ControlSet{int(current):03d}\\Services\\{ADOPT_SERVICE}"
        command = (r'C:\Windows\System32\cmd.exe /c start "" C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe '
                   r'-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File C:\ProgramData\WildOS\adopt.ps1')
        reg = ("Windows Registry Editor Version 5.00\n\n"
               f"[{key}]\n"
               '"Type"=dword:00000010\n'
               '"Start"=dword:00000002\n'
               '"ErrorControl"=dword:00000000\n'
               f'"ImagePath"=str(2):"{_reg_escape(command)}"\n'
               '"ObjectName"="LocalSystem"\n'
               '"DisplayName"="Loomra OS Windows mode setup"\n')
        with tempfile.NamedTemporaryFile("w", suffix=".reg", delete=False) as f:
            f.write(reg)
            path = f.name
        try:
            _run(["hivexregedit", "--merge", "--prefix", "HKEY_LOCAL_MACHINE\\SYSTEM", system, path])
        finally:
            os.remove(path)
        subprocess.run(["sync", "-f", system])
    log("setup will start inside Windows at its first start in the virtual PC")


def forget(rec):
    """Windows mode no longer uses this Windows: the partition goes back to
    Loomra OS, the setup service comes out of Windows if it never ran, and
    the copies go. Windows itself is left as it is."""
    detach(rec)
    dev = by_partuuid(rec.get("partuuid", ""))
    if dev:
        try:
            with Mounted(dev, write=True) as root:
                system = _find_ci(root, "Windows", "System32", "config", "SYSTEM")
                current = hive_value(system, "Select", "Current") or "1"
                key = f"HKEY_LOCAL_MACHINE\\SYSTEM\\ControlSet{int(current):03d}\\Services\\{ADOPT_SERVICE}"
                if hive_value(system, f"ControlSet{int(current):03d}\\Services\\{ADOPT_SERVICE}", "ImagePath"):
                    with tempfile.NamedTemporaryFile("w", suffix=".reg", delete=False) as f:
                        f.write(f"Windows Registry Editor Version 5.00\n\n[-{key}]\n")
                        path = f.name
                    try:
                        _run(["hivexregedit", "--merge", "--prefix", "HKEY_LOCAL_MACHINE\\SYSTEM", system, path])
                    finally:
                        os.remove(path)
                # Blank password sign-in back to Windows' default, and the
                # task that switched it (setup.BLANK_SIGN_IN) left nothing to run.
                with tempfile.NamedTemporaryFile("w", suffix=".reg", delete=False) as f:
                    f.write("Windows Registry Editor Version 5.00\n\n"
                            f"[HKEY_LOCAL_MACHINE\\SYSTEM\\ControlSet{int(current):03d}\\Control\\Lsa]\n"
                            '"LimitBlankPasswordUse"=dword:00000001\n')
                    path = f.name
                try:
                    _run(["hivexregedit", "--merge", "--prefix", "HKEY_LOCAL_MACHINE\\SYSTEM", system, path])
                finally:
                    os.remove(path)
                for name in ("adopt.ps1", "blank-sign-in.ps1"):
                    leftover = _find_ci(root, *ADOPT_DIR.split("/"), name)
                    if leftover:
                        os.remove(leftover)
        except (RuntimeError, OSError) as e:
            log("couldn't take the setup service out of Windows:", e)
    shutil.rmtree(DIR, ignore_errors=True)


def _reg_escape(s):
    return s.replace("\\", "\\\\").replace('"', '\\"')


def disk_xml(bus):
    """The virtual PC's disk element: SATA until Windows has the virtio
    storage driver (setup.ps1 installs it), virtio from then on."""
    target = "vda" if bus == "virtio" else "sda"
    queues = "" if bus != "virtio" else " queues='@CPUS@'"
    return (f"<disk type='block' device='disk'>\n"
            f"      <driver name='qemu' type='raw' cache='none' io='native' discard='unmap'{queues}/>\n"
            f"      <source dev='{DISK}'/>\n"
            f"      <target dev='{target}' bus='{bus}'/>\n"
            f"      <boot order='1'/>\n"
            f"    </disk>")


def drives_xml(drives):
    """Windows' other drives, on virtio after its own disk."""
    out = []
    for i, drive in enumerate(drives or []):
        out.append(f"<disk type='block' device='disk'>\n"
                   f"      <driver name='qemu' type='raw' cache='none' io='native' discard='unmap'/>\n"
                   f"      <source dev='/dev/mapper/{drive_dm(drive)}'/>\n"
                   f"      <target dev='vd{chr(ord('c') + i)}' bus='virtio'/>\n"
                   f"    </disk>")
    return "\n    ".join(out)


def smbios():
    """The PC's own identity for the virtual PC's firmware, so Windows sees
    the same machine it was activated on."""
    d = "/sys/class/dmi/id/"
    return {k: _read(d + f) for k, f in (("manufacturer", "sys_vendor"), ("product", "product_name"),
                                        ("version", "product_version"), ("serial", "product_serial"),
                                        ("uuid", "product_uuid"), ("sku", "product_sku"), ("family", "product_family"),
                                        ("board_manufacturer", "board_vendor"), ("board_product", "board_name"),
                                        ("board_version", "board_version"), ("board_serial", "board_serial"),
                                        ("bios_vendor", "bios_vendor"), ("bios_version", "bios_version"),
                                        ("bios_date", "bios_date"))} | {"processor_id": processor_id()}


def processor_id():
    """The processor ID in this PC's firmware (SMBIOS type 4), the one
    Windows gives as Win32_Processor's ProcessorId. Inside the virtual PC
    Windows would otherwise see the ID of KVM's processor, which hides a few
    of the real one's features."""
    try:
        with open("/sys/firmware/dmi/entries/4-0/raw", "rb") as f:
            raw = f.read()
    except OSError:
        return 0
    if len(raw) < 16 or raw[0] != 4:
        return 0
    return int.from_bytes(raw[8:16], "little")


QEMU_NS = "http://libvirt.org/schemas/domain/qemu/1.0"


def identity_xml(xml, ids, esc):
    """The domain definition with this PC's firmware identity: SMBIOS from
    libvirt's sysinfo, and the processor ID, which sysinfo can't carry, on
    QEMU's own command line."""
    xml = re.sub(r"<sysinfo type='smbios'>.*?</sysinfo>", lambda m: sysinfo_xml(ids, esc), xml, count=1, flags=re.S)
    xml = re.sub(r"\s*<qemu:commandline>\s*<qemu:arg value='-smbios'/>\s*<qemu:arg value='type=4,[^']*'/>\s*</qemu:commandline>",
                 "", xml, flags=re.S)
    pid = ids.get("processor_id") or 0
    if not pid:
        return xml
    if "xmlns:qemu=" not in xml:
        xml = re.sub(r"<domain ([^>]*)>", lambda m: f"<domain {m.group(1)} xmlns:qemu='{QEMU_NS}'>", xml, count=1)
    line = (f"  <qemu:commandline>\n    <qemu:arg value='-smbios'/>\n"
            f"    <qemu:arg value='type=4,processor-id={int(pid)}'/>\n  </qemu:commandline>\n")
    return xml.replace("</domain>", line + "</domain>", 1)


def sysinfo_xml(ids, esc):
    # Word for word, the board maker's placeholders too ("Default string"):
    # apps key what they keep on this PC to these (Quantower's saved
    # passwords, to the board's serial), and an empty one is another PC.
    def entries(pairs):
        return "".join(f"\n      <entry name='{n}'>{esc(v)}</entry>" for n, v in pairs if v)
    system = entries([("manufacturer", ids["manufacturer"]), ("product", ids["product"]), ("version", ids["version"]),
                      ("serial", ids["serial"]), ("uuid", ids["uuid"]), ("sku", ids["sku"]), ("family", ids["family"])])
    board = entries([("manufacturer", ids["board_manufacturer"]), ("product", ids["board_product"]),
                     ("version", ids["board_version"]), ("serial", ids["board_serial"])])
    bios = entries([("vendor", ids["bios_vendor"]), ("version", ids["bios_version"]), ("date", ids["bios_date"])])
    out = "<sysinfo type='smbios'>"
    if bios:
        out += f"\n    <bios>{bios}\n    </bios>"
    out += f"\n    <system>{system}\n    </system>"
    if board:
        out += f"\n    <baseBoard>{board}\n    </baseBoard>"
    return out + "\n  </sysinfo>"


def hook(domain_name, op, cfg, state):
    """libvirt's qemu hook (data/libvirt/wildos-winmode): the disk is put
    together before the virtual PC starts by any route, and taken apart
    once it has stopped, giving the partition back. Not after a save to
    disk: that Windows' memory still expects the partition as it was, so
    Loomra OS must not mount it meanwhile."""
    rec = state.get("existing")
    if domain_name != cfg["domain"] or not rec:
        return 0
    if op == "prepare":
        try:
            attach(rec)
        except Busy as e:
            print(e, flush=True)
            return 1
    elif op == "release":
        if os.path.exists(f"/var/lib/libvirt/qemu/save/{domain_name}.save"):
            log("Windows was saved to disk: keeping its partition from Loomra OS")
            return 0
        detach(rec)
    return 0


def valid_uuid(u):
    return bool(re.fullmatch(r"[0-9a-fA-F]{8}-([0-9a-fA-F]{4}-){3}[0-9a-fA-F]{12}", u or ""))
