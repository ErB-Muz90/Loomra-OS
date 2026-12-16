"""Windows mode on the Windows already on the PC (existing.py) is never saved
to disk: when idle it stays paused in memory, and shuts down only for
battery or memory."""

import unittest
from types import SimpleNamespace
from unittest import mock

from winmode import lifecycle, system

GB = 1024 ** 3


class OwnWindowsIdle(unittest.TestCase):
    def test_your_own_windows_stays_paused_unless_memory_or_battery_says_otherwise(self):
        act = lifecycle.existing_idle_action
        self.assertEqual(act("automatic", False, 8 * GB, 32 * GB), lifecycle.PAUSE)
        # Never to disk, even when Settings says so.
        self.assertEqual(act("save", False, 8 * GB, 32 * GB), lifecycle.PAUSE)
        self.assertEqual(act("keep", True, 1, 32 * GB), lifecycle.PAUSE)
        self.assertEqual(act("automatic", True, 8 * GB, 32 * GB), lifecycle.SHUTDOWN)
        self.assertEqual(act("automatic", False, 1 * GB, 32 * GB), lifecycle.SHUTDOWN)
        self.assertEqual(act("automatic", False, 8 * GB, 32 * GB, mem_pressure=True), lifecycle.SHUTDOWN)
        self.assertEqual(act("shutdown", False, 8 * GB, 32 * GB), lifecycle.SHUTDOWN)

    def test_a_long_pause_is_not_ended_for_your_own_windows(self):
        life = lifecycle.Lifecycle(60)
        life.update(0, vm_state="paused")
        self.assertIsNone(life.reconsider_paused("automatic", False, 8 * GB, 32 * GB, paused_seconds=86400, existing=True))
        self.assertEqual(life.reconsider_paused("automatic", False, 1 * GB, 32 * GB, existing=True), lifecycle.SHUTDOWN)
        self.assertIsNone(life.reconsider_paused("keep", False, 1 * GB, 32 * GB, existing=True))
        # Everyone else's still goes to disk.
        self.assertEqual(life.reconsider_paused("automatic", False, 4 * GB, 32 * GB, paused_seconds=86400), lifecycle.SAVE)

    def service(self, existing):
        svc = system.Service.__new__(system.Service)
        svc.life = lifecycle.Lifecycle(60)
        svc.life.update(0, vm_state="running", windows=0)
        svc.state = {"when_idle": "automatic", "existing": {"account": "XPS"} if existing else None}
        svc.cfg = {"idle_seconds": 60}
        svc.busy_action, svc.upkeep_running, svc.guest_update_tried = None, False, 0
        svc.power = SimpleNamespace(on_battery=False)
        svc.restart_wanted = lambda: False
        svc.guest_outdated = lambda: False
        svc.ran = []
        svc.run_idle = lambda action: svc.ran.append(action)
        svc.restart_for_memory = lambda why="": svc.ran.append("shutdown")
        return svc

    def test_idle_pauses_your_own_windows_instead_of_shutting_it_down(self):
        svc = self.service(existing=True)
        with mock.patch.object(system.hostinfo, "meminfo", lambda: (16 * GB, 32 * GB)), \
                mock.patch.object(system.hostinfo, "under_pressure", lambda: False), \
                mock.patch.object(system.time, "monotonic", lambda: 10_000.0), \
                mock.patch.object(system.virsh, "state", lambda d: "running"):
            svc.domain = "w"
            system.Service.idle_fired(svc)
        self.assertEqual(svc.ran, [lifecycle.PAUSE])


if __name__ == "__main__":
    unittest.main()
