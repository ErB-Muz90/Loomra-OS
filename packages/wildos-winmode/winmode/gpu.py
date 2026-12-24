"""Graphics for Windows: which route this PC allows, and getting the device
ready for the virtual PC.

Without a graphics device of its own, Windows draws every window in
software on the processors it shares with its apps. Two routes give it real
hardware:

- spare: a whole graphics card (or the processor's built-in graphics) that
  Loomra OS isn't showing anything on, handed to Windows. The fastest, and a
  real trade: Loomra OS can't use that device meanwhile, and Windows can't be
  saved to disk while it holds it. So it is only ever the person's choice.
- slice: a share of Intel's built-in graphics (SR-IOV), Loomra OS keeping the
  rest. Costs Loomra OS almost nothing, so Automatic turns it on wherever it
  is known to be safe: the driver Loomra OS already runs (xe) can make
  slices, without switching drivers, and the chip isn't one that leaks.

Tiger Lake and its siblings leak: measured on an XPS 13 (i7-1185G7) on 5 Dec
2026, the graphics engine wrote for the slice under the main device's
identity, the IOMMU blocked it, and every block reset Loomra OS's own drawing
until the desktop froze. Watch (in system.py) looks for exactly that in the
first minutes of each new route and turns it off for good on that device.
"""

import os
import re
import subprocess

PCI = "/sys/bus/pci/devices"

# Intel graphics whose slices aren't kept apart from Loomra OS's own work:
# every chip with the Xe-LP graphics of Tiger Lake. Rocket Lake, Alder Lake
# (S, P and N), Raptor Lake and DG1 have the same graphics and, in the
# kernel's xe driver (xe_pci.c, 7.3), the same code path as the Tiger Lake
# that leaked, which xe still only runs when forced (require_force_probe).
SLICE_BLOCKED = {
    "8086:" + d for d in (
        "9a40 9a49 9a59 9a60 9a68 9a70 9a78 9ac0 9ac9 9ad9 9af8 "  # Tiger Lake
        "4c80 4c8a 4c8b 4c8c 4c90 4c9a "  # Rocket Lake
        "4680 4682 4688 468a 468b 4690 4692 4693 "  # Alder Lake-S
        "a780 a781 a782 a783 a788 a789 a78a a78b "  # Raptor Lake-S
        "4626 4628 462a 46a0 46a1 46a2 46a3 46a6 46a8 46aa 46b0 46b1 46b2 46b3 46c0 46c1 46c2 46c3 "  # Alder Lake-P
        "a720 a7a0 a7a8 a7aa a7ab a721 a7a1 a7a9 a7ac a7ad "  # Raptor Lake-P and U
        "46d0 46d1 46d2 46d3 46d4 "  # Alder Lake-N
        "4905 4906 4907 4908 4909"  # DG1
    ).split()
}
# The slice handed to Windows, of the built-in graphics at 00:02.0.
SLICES = 1
# Below this much memory, a device Windows holds locks too much of it: all
# of Windows' memory stays pinned while it has one.
SPARE_MIN_BYTES = 15 * 1024 ** 3


def _read(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return ""


def _link(path):
    try:
        return os.path.basename(os.readlink(path))
    except OSError:
        return ""


def iommu_on(root="/sys/kernel/iommu_groups"):
    try:
        return bool(os.listdir(root))
    except OSError:
        return False


def igfx_translated(cmdline_path="/proc/cmdline"):
    """Whether the IOMMU covers Intel's built-in graphics too: Loomra OS's
    Standard mode leaves it out (intel_iommu=on,igfx_off) for speed, and
    without it the built-in graphics can't be handed over or sliced."""
    return "igfx_off" not in _read(cmdline_path)


def adapters(root=PCI):
    """Every display device: address, vendor:device, driver, whether it is
    the one the PC started on, whether a screen is connected to it, the
    other devices in its IOMMU group and how many slices it can make."""
    out = []
    try:
        names = sorted(os.listdir(root))
    except OSError:
        return out
    for addr in names:
        dev = os.path.join(root, addr)
        if not _read(os.path.join(dev, "class")).startswith("0x03"):
            continue
        if os.path.exists(os.path.join(dev, "physfn")):
            continue
        screens = False
        drm = os.path.join(dev, "drm")
        for card in (os.listdir(drm) if os.path.isdir(drm) else []):
            for conn in os.listdir(os.path.join(drm, card)):
                if conn.startswith(card + "-") and _read(os.path.join(drm, card, conn, "status")) == "connected":
                    screens = True
        try:
            members = sorted(os.listdir(os.path.join(os.path.realpath(os.path.join(dev, "iommu_group")), "devices")))
        except OSError:
            members = []
        total = _read(os.path.join(dev, "sriov_totalvfs"))
        out.append({
            "address": addr,
            "id": f"{_read(os.path.join(dev, 'vendor'))[2:]}:{_read(os.path.join(dev, 'device'))[2:]}".lower(),
            "driver": _link(os.path.join(dev, "driver")),
            "boot": _read(os.path.join(dev, "boot_vga")) == "1",
            "screens": screens,
            "group": members,
            "slices": int(total) if total.isdigit() else 0,
        })
    return out


VENDORS = {"10de": "NVIDIA", "1002": "AMD", "8086": "Intel"}
_names = {}


def name(adapter):
    """What Settings calls a graphics device: Intel's built-in graphics as
    such, a card by its model where lspci knows it ("NVIDIA GeForce RTX 2070
    SUPER" from "TU104 [GeForce RTX 2070 SUPER]"), else by its maker."""
    addr, vendor = adapter["address"], adapter["id"].split(":")[0]
    if vendor == "8086" and addr.startswith("0000:00:02."):
        return "Intel built-in graphics"
    key = (addr, adapter["id"])
    if key not in _names:
        _names[key] = _model_name(addr, vendor)
    return _names[key]


def _model_name(addr, vendor):
    model = ""
    try:
        out = subprocess.run(["lspci", "-vmm", "-s", addr], capture_output=True, text=True, timeout=5).stdout
        line = next((l for l in out.splitlines() if l.startswith("Device:")), "")
        m = re.search(r"\[([^\]]+)\]", line)
        model = m.group(1) if m else line.split(":", 1)[-1].strip()
    except (OSError, subprocess.SubprocessError):
        pass
    maker = VENDORS.get(vendor, "")
    if model:
        return model if not maker or model.lower().startswith(maker.lower()) else f"{maker} {model}"
    return f"{maker} graphics card" if maker else "Graphics card"


def _same_card(addr, other):
    """Functions of one card (00:02.0 and 00:02.1, or a card's graphics and
    its HDMI sound) share everything up to the function number."""
    return addr.rsplit(".", 1)[0] == other.rsplit(".", 1)[0]


def _builtin(adapter):
    return adapter["id"].startswith("8086:") and adapter["address"].startswith("0000:00:02.")


def _option(adapter, route, reason=None, needs=()):
    """One choice for Settings: ready, possible after a restart (needs says
    which change: "iommu" to bring the built-in graphics under the IOMMU,
    "driver" to run it on xe), or unavailable for a reason Settings words:
    faulted, generation, no-slices, firmware, only-one, screens, boot,
    memory or group."""
    status = "unavailable" if reason else "restart" if needs else "ready"
    return {"address": adapter["address"], "id": adapter["id"], "route": route, "status": status,
            "reason": reason, "needs": list(needs)}


def slice_option(adapter, iommu=True, igfx=True, blocked=()):
    if adapter["id"] in blocked:
        return _option(adapter, "slice", "faulted")
    if adapter["id"] in SLICE_BLOCKED:
        return _option(adapter, "slice", "generation")
    if adapter["slices"] <= 0:
        return _option(adapter, "slice", "no-slices")
    if not iommu:
        return _option(adapter, "slice", "firmware")
    needs = (["iommu"] if not igfx and _builtin(adapter) else []) + (["driver"] if adapter["driver"] != "xe" else [])
    return _option(adapter, "slice", needs=needs)


def spare_option(adapter, found, memory_bytes, iommu=True, igfx=True, blocked=()):
    """A whole device for Windows: no screen on it, not the one the PC
    started on, alone in its IOMMU group apart from its own other
    functions, with another display device left for Loomra OS."""
    if len(found) < 2:
        return _option(adapter, "spare", "only-one")
    if adapter["screens"]:
        return _option(adapter, "spare", "screens")
    if adapter["boot"]:
        return _option(adapter, "spare", "boot")
    if adapter["id"] in blocked:
        return _option(adapter, "spare", "faulted")
    if memory_bytes < SPARE_MIN_BYTES:
        return _option(adapter, "spare", "memory")
    if not iommu:
        return _option(adapter, "spare", "firmware")
    if _builtin(adapter) and not igfx:
        # Standard's igfx_off leaves the built-in graphics out of the IOMMU,
        # so it has no group of its own until the PC restarts without it.
        return _option(adapter, "spare", needs=["iommu"])
    if not adapter["group"]:
        return _option(adapter, "spare", "group")
    if not all(_same_card(adapter["address"], m) for m in adapter["group"]):
        return _option(adapter, "spare", "group")
    return _option(adapter, "spare")


def options(found, memory_bytes, iommu=True, igfx=True, blocked=()):
    """Every way this PC could give Windows graphics, each with its state:
    a slice of Intel's built-in graphics, then each whole device."""
    out = []
    for a in found:
        if _sliceable(a):
            out.append(slice_option(a, iommu, igfx, blocked))
        out.append(spare_option(a, found, memory_bytes, iommu, igfx, blocked))
    return out


def spare_candidates(found, memory_bytes, igfx=True):
    """Devices Loomra OS could give away, now or after a restart."""
    return [a for a in found if spare_option(a, found, memory_bytes, True, igfx)["status"] != "unavailable"]


def _sliceable(adapter):
    """Intel graphics that may make slices: the built-in graphics always
    get the choice shown, a card only when it can make them."""
    return _builtin(adapter) or (adapter["id"].startswith("8086:") and adapter["slices"] > 0)


def slice_candidate(found, blocked=()):
    """The slice Automatic takes: one that needs no driver switch."""
    for a in found:
        if _sliceable(a) and slice_option(a, True, True, blocked)["status"] == "ready":
            return a
    return None


def choose(found, setting, memory_bytes, iommu=True, igfx=True, blocked=()):
    """What Windows gets: {"route": "spare"|"slice"|"none", "device",
    "why", "restart" (the PC must restart first), "needs" (what changes
    for that restart), "spare": [addresses]}. setting is the person's:
    {"mode": "auto"|"off"|"spare"|"slice", "device"}."""
    mode = (setting or {}).get("mode", "auto")
    opts = options(found, memory_bytes, True, igfx, blocked)
    spares = [o["address"] for o in opts if o["route"] == "spare" and o["status"] != "unavailable"]
    base = {"route": "none", "device": None, "restart": False, "needs": [], "spare": spares}
    if mode == "off":
        return dict(base, why="turned off")
    if not iommu:
        return dict(base, why="this PC's firmware has the IOMMU switched off")
    if mode in ("spare", "slice"):
        want = (setting or {}).get("device")
        match = next((o for o in opts if o["route"] == mode and o["address"] == want), None)
        if not match or match["status"] == "unavailable":
            return dict(base, why="that graphics device can't be given to Windows on this PC")
        return dict(base, route=mode, device=want, restart=match["status"] == "restart", needs=match["needs"],
                    why="the spare graphics device" if mode == "spare" else "a slice of the built-in graphics")
    cand = slice_candidate(found, blocked)
    if cand:
        later = not igfx and _builtin(cand)
        return dict(base, route="slice", device=cand["address"], restart=later, needs=["iommu"] if later else [],
                    why="a slice of the built-in graphics")
    if any(a["id"] in SLICE_BLOCKED for a in found):
        return dict(base, why="this generation of Intel graphics can't keep a slice apart from Loomra OS")
    return dict(base, why="no graphics device on this PC can be shared with Windows")


def xe_force(ident):
    """modprobe.d lines that run a device on xe instead of i915, which this
    kernel's xe only does when asked (require_force_probe)."""
    dev = ident.split(":")[-1]
    return f"options xe force_probe={dev}\noptions i915 force_probe=!{dev}\n"


def slice_address(parent, root=PCI):
    """The first slice of a device, once made."""
    return _link(os.path.join(root, parent, "virtfn0")) or None


def make_slice(parent, root=PCI):
    """One slice of the built-in graphics, held back from Loomra OS's own
    driver (which would otherwise try to run it, and fail) and given to
    vfio-pci. Returns its address."""
    dev = os.path.join(root, parent)
    if _read(os.path.join(dev, "sriov_numvfs")) in ("", "0"):
        _write(os.path.join(dev, "sriov_drivers_autoprobe"), "0")
        _write(os.path.join(dev, "sriov_numvfs"), str(SLICES))
    vf = slice_address(parent, root)
    if not vf:
        raise OSError(f"{parent} made no slice")
    bind_vfio(vf, root)
    return vf


def remove_slices(parent, root=PCI):
    dev = os.path.join(root, parent)
    if _read(os.path.join(dev, "sriov_numvfs")) not in ("", "0"):
        _write(os.path.join(dev, "sriov_numvfs"), "0")


def bind_vfio(addr, root=PCI):
    """Hands a device to vfio-pci, the driver the virtual PC uses."""
    dev = os.path.join(root, addr)
    if _link(os.path.join(dev, "driver")) == "vfio-pci":
        return
    os.system("modprobe vfio-pci >/dev/null 2>&1")
    if os.path.exists(os.path.join(dev, "driver")):
        _write(os.path.join(dev, "driver", "unbind"), addr)
    _write(os.path.join(dev, "driver_override"), "vfio-pci")
    _write(_probe(root), addr)
    if _link(os.path.join(dev, "driver")) != "vfio-pci":
        raise OSError(f"{addr} wouldn't go to vfio-pci")


def release(addr, root=PCI):
    """Gives a spare device back to Loomra OS's own driver."""
    dev = os.path.join(root, addr)
    if _link(os.path.join(dev, "driver")) != "vfio-pci":
        return
    _write(os.path.join(dev, "driver", "unbind"), addr)
    _write(os.path.join(dev, "driver_override"), "\n")
    _write(_probe(root), addr)


def _probe(root):
    """/sys/bus/pci/drivers_probe, beside the devices folder."""
    return os.path.join(os.path.dirname(root.rstrip("/")), "drivers_probe")


def _write(path, value):
    with open(path, "w") as f:
        f.write(value)


def hostdev_xml(addresses):
    """Each device as libvirt hands it through. Intel's built-in graphics
    (or a slice of it) goes in Universal Pass-Through mode, the only one a
    q35 virtual PC with Windows mode's own screen allows: beside the
    virtual display, behind a PCIe port, without a ROM. On a UEFI PC the
    built-in graphics has no ROM to read, and QEMU only wants one for the
    legacy mode of an i440fx PC."""
    out = []
    for addr in addresses:
        m = re.match(r"([0-9a-f]{4}):([0-9a-f]{2}):([0-9a-f]{2})\.([0-7])$", addr)
        if not m:
            continue
        dom, bus, slot, fn = m.groups()
        rom = "      <rom bar='off'/>\n" if addr.startswith("0000:00:02.") else ""
        out.append(f"<hostdev mode='subsystem' type='pci' managed='no'>\n"
                   f"      <source>\n        <address domain='0x{dom}' bus='0x{bus}' slot='0x{slot}' function='0x{fn}'/>\n"
                   f"      </source>\n{rom}    </hostdev>")
    return out


def with_devices(xml, addresses):
    """The definition with exactly these devices handed through, and no
    others."""
    xml = re.sub(r"\s*<hostdev mode='subsystem' type='pci'.*?</hostdev>", "", xml, flags=re.S)
    blocks = hostdev_xml(addresses)
    if blocks:
        xml = xml.replace("</devices>", "".join(f"  {b}\n  " for b in blocks) + "</devices>", 1)
    return xml


def held_devices(xml):
    """The PCI devices a definition hands to Windows."""
    out = []
    for m in re.finditer(r"<hostdev mode='subsystem' type='pci'.*?<address domain='0x([0-9a-f]+)' bus='0x([0-9a-f]+)' "
                         r"slot='0x([0-9a-f]+)' function='0x([0-7])'", xml, re.S):
        dom, bus, slot, fn = m.groups()
        out.append(f"{int(dom, 16):04x}:{int(bus, 16):02x}:{int(slot, 16):02x}.{fn}")
    return out


# What the kernel says when a device Windows holds misbehaves: a blocked
# memory write from the graphics device, an engine fault, firmware that
# can't reset an engine, or a device that has given up.
FAULTS = re.compile(r"DMAR: \[DMA (?:Read|Write)[^\]]*\] Request device \[(?P<dev>[0-9a-f:.]+)\]"
                    r"|Engine memory CAT error|GuC engine reset request failed|device wedged|GPU HANG", re.I)


def faults(kernel_log, devices):
    """The lines in a stretch of the kernel log that count against a
    graphics route: memory blocks from one of the devices involved, or the
    graphics driver's own faults."""
    hits = []
    for line in kernel_log.splitlines():
        m = FAULTS.search(line)
        if m and (not m.group("dev") or m.group("dev") in devices):
            hits.append(line.strip())
    return hits


def handed(route, found, root=PCI):
    """The devices a route hands to Windows (a spare card with its other
    functions, its HDMI sound say, or the slice), and the devices whose
    faults count against it: for a slice, the device it is cut from too,
    whose name the leaks on Tiger Lake came under."""
    if route["route"] == "spare":
        card = next(a for a in found if a["address"] == route["device"])
        devs = card["group"] or [card["address"]]
        return devs, devs
    if route["route"] == "slice":
        vf = slice_address(route["device"], root)
        return ([vf] if vf else []), [route["device"]] + ([vf] if vf else [])
    return [], []
