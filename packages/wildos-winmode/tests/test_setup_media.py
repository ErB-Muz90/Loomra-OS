"""What setup does when the parts Windows mode runs on won't install, when
the Windows download is checked, and when Windows Setup is slow to start:
the cases behind GitHub discussions 181 and 183."""

import json
import os
import shutil
import subprocess
import tempfile
import time
import unittest

from winmode import setup

# apt-get's own words, from a Debian 13 container with the Loomra OS stable
# repository and no trixie-backports.
UNRESOLVABLE = """Reading package lists...
Building dependency tree...
Reading state information...
Solving dependencies...
Some packages could not be installed. This may mean that you have
requested an impossible situation or if you are using the unstable
distribution that some required packages have not yet been created
or been moved out of Incoming.
The following information may help to resolve the situation:

The following packages have unmet dependencies:
 libfreerdp-client3-3 : Depends: libsso-mib0 (>= 0.5.0) but it is not installable
E: Unable to correct problems, you have held broken packages.
"""
FETCH = """Err:12 https://deb.debian.org/debian trixie/main amd64 qemu-system-x86 amd64 1:10.0.12+ds-0+deb13u1
  404  Not Found [IP: 151.101.2.132 443]
E: Failed to fetch https://deb.debian.org/debian/pool/main/q/qemu/qemu-system-x86_10.0.12.deb  404  Not Found
E: Unable to fetch some archives, maybe run apt-get update or try with --fix-missing?
"""
CLOCK = """E: Release file for https://deb.debian.org/debian/dists/trixie-updates/InRelease is not valid yet (invalid for another 3h 2min 1s). Updates for this repository will not be applied.
"""


def done(out="", code=0):
    return subprocess.CompletedProcess(["apt-get"], code, out, "")


class Svc:
    def __init__(self):
        self.cfg = {"domain": "wildos-windows", "account": "wild", "share_root": "/nonexistent-share"}
        self.state = {"setup": {"running": True, "options": {"office": False}, "licence": {"source": "none"},
                                "stages": {}, "done": []}}
        self.installed = False

    def save_state(self):
        pass

    def notify(self):
        pass

    def runtime_installed(self):
        self.installed = True


class AptReasons(unittest.TestCase):
    def test_a_part_the_sources_cant_provide_is_named(self):
        kind, line = setup.apt_reason(UNRESOLVABLE)
        self.assertEqual(kind, "unresolvable")
        self.assertEqual(line, "libfreerdp-client3-3 : Depends: libsso-mib0 (>= 0.5.0) but it is not installable")

    def test_a_failed_download_is_named(self):
        kind, line = setup.apt_reason(FETCH)
        self.assertEqual(kind, "fetch")
        self.assertTrue(line.startswith("Err:12 ") or line.startswith("E: Failed to fetch"), line)

    def test_a_wrong_clock_counts_as_a_download_problem(self):
        self.assertEqual(setup.apt_reason(CLOCK)[0], "fetch")

    def test_anything_else_gives_the_last_error(self):
        kind, line = setup.apt_reason("Setting up x...\nE: Sub-process /usr/bin/dpkg returned an error code (1)\n")
        self.assertEqual((kind, line), ("other", "E: Sub-process /usr/bin/dpkg returned an error code (1)"))
        self.assertEqual(setup.apt_reason(""), ("other", ""))


class Runtime(unittest.TestCase):
    """runtime() with apt-get answering from a script."""

    def setUp(self):
        self.saved = (setup.runtime_installed, setup.online, setup.subprocess.run, setup.log_file)
        setup.runtime_installed = lambda: False
        setup.online = lambda: True
        setup.log_file = lambda text: self.logged.append(text)
        real_run = subprocess.run

        def run(cmd, *a, **kw):
            if cmd[:1] == ["systemctl"]:
                return subprocess.CompletedProcess(cmd, 3, "", "")
            return real_run(cmd, *a, **kw)
        setup.subprocess.run = run
        self.logged = []
        self.svc = Svc()
        self.s = setup.Setup(self.svc)
        self.answers = []
        self.asked = []

        def apt(args, env, timeout, refresh=False, progress=False):
            self.asked.append("update" if "update" in args else "install")
            return self.answers.pop(0)
        self.s.apt = apt

    def tearDown(self):
        setup.runtime_installed, setup.online, setup.subprocess.run, setup.log_file = self.saved

    def test_parts_that_cant_be_installed_stop_with_apts_reason(self):
        self.answers = [done(), done(UNRESOLVABLE, 100)]
        with self.assertRaises(setup.Problem) as e:
            self.s.runtime()
        self.assertEqual(e.exception.kind, "failed")
        self.assertFalse(e.exception.retry)
        self.assertIn("libsso-mib0", e.exception.detail)
        self.assertEqual(setup.problem_record(e.exception)["detail"], e.exception.detail)
        # apt's whole answer is kept in setup.log.
        self.assertTrue(any("unmet dependencies" in text for text in self.logged))

    def test_stale_lists_show_why_the_refresh_failed(self):
        self.answers = [done(CLOCK, 100), done(UNRESOLVABLE, 100)]
        with self.assertRaises(setup.Problem) as e:
            self.s.runtime()
        self.assertEqual(e.exception.kind, "download")
        self.assertIn("libsso-mib0", e.exception.detail)
        self.assertIn("not valid yet", e.exception.detail)

    def test_a_failed_download_refreshes_the_lists_and_tries_once_more(self):
        self.answers = [done(), done(FETCH, 100), done(), done()]
        self.s.runtime()
        self.assertEqual(self.asked, ["update", "install", "update", "install"])
        self.assertTrue(self.svc.installed)

    def test_a_download_that_keeps_failing_says_which(self):
        self.answers = [done(), done(FETCH, 100), done(), done(FETCH, 100)]
        with self.assertRaises(setup.Problem) as e:
            self.s.runtime()
        self.assertEqual(e.exception.kind, "download")
        self.assertIn("404", e.exception.detail)

    def test_problems_card_carries_the_detail(self):
        self.s.save(stage="media")
        self.s.fail_with(setup.Problem("failed", "Some of the parts...", retry=False, detail="x : Depends: y"))
        self.assertEqual(self.s.status()["problem"]["detail"], "x : Depends: y")


class Signature(unittest.TestCase):
    """windows_iso() on a finished download in a temporary cache."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.saved = (setup.CACHE, setup.WINDOWS_ISO, setup.is_iso, setup._sha256, setup.log_file)
        setup.CACHE = self.tmp
        setup.WINDOWS_ISO = os.path.join(self.tmp, "windows.iso")
        setup.is_iso = lambda path: os.path.exists(path)
        setup.log_file = lambda text: None
        self.iso = os.path.join(self.tmp, "windows.iso")
        with open(self.iso, "wb") as f:
            f.write(b"Windows 11" * 1000)
        self.meta_path = os.path.join(self.tmp, "windows-iso.json")
        with open(self.meta_path, "w") as f:
            json.dump({"url": "https://example.invalid/w.iso", "file": "w.iso", "fetched": time.time(),
                       "sha256": setup.hashlib.sha256(b"Windows 11" * 1000).hexdigest()}, f)
        self.s = setup.Setup(Svc())
        self.hashed = 0
        real = self.saved[3]

        def counted(*a, **kw):
            self.hashed += 1
            return real(*a, **kw)
        setup._sha256 = counted

    def tearDown(self):
        setup.CACHE, setup.WINDOWS_ISO, setup.is_iso, setup._sha256, setup.log_file = self.saved
        shutil.rmtree(self.tmp, ignore_errors=True)

    def test_a_checked_download_isnt_hashed_again_after_going_back(self):
        self.s.windows_iso()
        self.assertEqual(self.hashed, 1)
        self.assertTrue(self.s.done("windows-iso"))
        # The install failed twice and setup went back to the media stage.
        self.s.unmark("windows-iso")
        self.s.windows_iso()
        self.assertEqual(self.hashed, 1)
        self.assertTrue(self.s.done("windows-iso"))

    def test_a_changed_download_is_checked_again(self):
        self.s.windows_iso()
        self.s.unmark("windows-iso")
        with open(self.iso, "ab") as f:
            f.write(b"!")
        with self.assertRaises(setup.Problem):
            # Fails Microsoft's signature, is deleted, and the fresh link
            # is asked for from Microsoft (refused here: no network).
            setup.msdl.fetch, saved = (lambda lang: (_ for _ in ()).throw(setup.msdl.Refused("test"))), setup.msdl.fetch
            try:
                self.s.windows_iso()
            finally:
                setup.msdl.fetch = saved
        self.assertEqual(self.hashed, 2)
        self.assertFalse(os.path.exists(self.iso))

    def test_hashing_shows_how_far_it_is(self):
        shown = []
        clock = [0.0]
        saved = setup.time.monotonic

        def tick():
            clock[0] += 1.5
            return clock[0]
        setup.time.monotonic = tick
        try:
            with open(self.iso, "wb") as f:
                f.truncate(64 * 1024 * 1024)
            setup._sha256(self.iso, None, lambda d, t: shown.append((d, t)))
        finally:
            setup.time.monotonic = saved
        self.assertTrue(shown)
        self.assertTrue(all(t == 64 * 1024 * 1024 and 0 < d <= t for d, t in shown))
        self.s.save(stage="media")
        self.s.check_signature(self.iso)
        self.assertEqual(self.s.rec["stages"]["media"]["percent"], 89)


class SlowDisks(unittest.TestCase):
    def test_hard_disk_through_a_partition(self):
        saved = setup._block_device, setup._read, setup.os.path.realpath
        setup._block_device = lambda path: os.makedev(8, 2)
        setup.os.path.realpath = lambda p: "/sys/devices/pci0000:00/ata1/block/sda/sda2" if p.startswith("/sys/dev/block/") else p
        answers = {"/sys/devices/pci0000:00/ata1/block/sda/queue/rotational": "1"}
        setup._read = lambda p: answers.get(p, "")
        try:
            self.assertTrue(setup.slow_disk("/var/lib/wildos/winmode/windows.qcow2"))
            answers["/sys/devices/pci0000:00/ata1/block/sda/queue/rotational"] = "0"
            self.assertFalse(setup.slow_disk("/var/lib/wildos/winmode/windows.qcow2"))
        finally:
            setup._block_device, setup._read, setup.os.path.realpath = saved

    def test_btrfs_is_followed_to_its_device(self):
        tmp = tempfile.mkdtemp()
        try:
            info = os.path.join(tmp, "mountinfo")
            with open(info, "w") as f:
                f.write("44 1 0:36 /@ / rw,noatime shared:1 - btrfs /dev/null rw,ssd\n"
                        "56 44 0:28 / /run rw,nosuid shared:13 - tmpfs tmpfs rw\n")
            self.assertEqual(setup._block_device("/var/lib", info), os.stat("/dev/null").st_rdev)
            self.assertEqual(setup._block_device("/run", info), os.stat("/run").st_dev)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


class SlowStart(unittest.TestCase):
    """step_install() on a fake clock, with Windows Setup reading from its
    disc but not yet writing much to its disk."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.saved = (setup.DISK, setup.virsh.state, setup.virsh.run, setup.virsh.read_bytes, setup.qga.ping,
                      setup.time.time, setup.time.sleep, setup.slow_disk, setup.log_file)
        setup.DISK = os.path.join(self.tmp, "windows.qcow2")
        open(setup.DISK, "wb").close()
        self.clock = [1_000_000.0]
        setup.time.time = lambda: self.clock[0]
        setup.time.sleep = lambda s: self.clock.__setitem__(0, self.clock[0] + s)
        setup.virsh.state = lambda d: "running"
        self.resets = []
        setup.virsh.run = lambda *a, **kw: self.resets.append(self.clock[0]) if a[0] == "reset" else ""
        self.read = 0
        setup.virsh.read_bytes = lambda d, dev: self.read
        self.answer_at = None
        setup.qga.ping = lambda d, t: self.answer_at is not None and self.clock[0] >= self.answer_at
        setup.slow_disk = lambda path: False
        setup.log_file = lambda text: None
        self.s = setup.Setup(Svc())
        self.s.prepare_start = lambda domain: "running"
        self.s.press_to_boot = lambda domain: None

    def tearDown(self):
        (setup.DISK, setup.virsh.state, setup.virsh.run, setup.virsh.read_bytes, setup.qga.ping,
         setup.time.time, setup.time.sleep, setup.slow_disk, setup.log_file) = self.saved
        shutil.rmtree(self.tmp, ignore_errors=True)

    def test_a_missed_key_is_pressed_again(self):
        with self.assertRaises(setup.Problem):
            self.s.step_install()
        self.assertEqual(len(self.resets), setup.BOOT_TRIES - 1)
        self.assertLess(self.resets[0] - 1_000_000, setup.BOOT_WAIT + 60)

    def test_a_hard_disk_gets_longer(self):
        setup.slow_disk = lambda path: True
        with self.assertRaises(setup.Problem):
            self.s.step_install()
        self.assertGreater(self.resets[0] - 1_000_000, setup.SLOW_BOOT_WAIT)

    def test_an_installer_still_loading_isnt_restarted(self):
        self.read = 600 * 1000 ** 2
        self.answer_at = 1_000_000 + 2 * setup.BOOT_WAIT
        self.s.step_install()
        self.assertEqual(self.resets, [])
        self.assertTrue(self.s.done("install"))

    def test_an_installer_that_never_gets_further_is_restarted_in_the_end(self):
        self.read = 600 * 1000 ** 2
        with self.assertRaises(setup.Problem):
            self.s.step_install()
        self.assertGreater(self.resets[0] - 1_000_000, 3 * setup.BOOT_WAIT)


class SetupLog(unittest.TestCase):
    def test_lines_are_kept_with_the_time_and_rotated(self):
        tmp = tempfile.mkdtemp()
        saved = setup.LOG, setup.LOG_LIMIT
        setup.LOG, setup.LOG_LIMIT = os.path.join(tmp, "setup.log"), 100
        try:
            setup.log_file("apt-get install failed (100):\n    E: Unable to correct problems")
            with open(setup.LOG) as f:
                lines = f.read().splitlines()
            self.assertEqual(len(lines), 2)
            self.assertRegex(lines[0], r"^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d apt-get install failed \(100\):$")
            self.assertEqual(os.stat(setup.LOG).st_mode & 0o777, 0o644 & ~_umask())
            setup.log_file("x" * 200)
            setup.log_file("after")
            self.assertTrue(os.path.exists(setup.LOG + ".1"))
            with open(setup.LOG) as f:
                self.assertTrue(f.read().endswith(" after\n"))
        finally:
            setup.LOG, setup.LOG_LIMIT = saved
            shutil.rmtree(tmp, ignore_errors=True)


def _umask():
    mask = os.umask(0)
    os.umask(mask)
    return mask


if __name__ == "__main__":
    unittest.main()
