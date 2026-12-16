"""Launch ids, stages and results (the launch rework of 16 Dec 2026), and
wake's stages as they happen. No D-Bus, libvirt or Windows: the agent and the service are built
bare and their calls recorded."""

import json
import os
import tempfile
import unittest
from types import SimpleNamespace
from unittest import mock

from winmode import agent, launchlog, rdp, system


def visible(lid, came_from, via, stages, first_window, name="Firefox"):
    return {"launch": lid, "app": "firefox", "name": name, "from": came_from, "via": via, "result": "visible",
            "stages": stages, "first_window": first_window, "at": "2026-12-16T16:59:41"}


class LaunchLog(unittest.TestCase):
    def test_the_last_line_of_a_launch_counts(self):
        path = os.path.join(tempfile.mkdtemp(), "launches.jsonl")
        launchlog.append(path, {"launch": "a", "result": "failed", "reason": "hidden"})
        launchlog.append(path, {"launch": "b", "result": "visible", "first_window": 1.0})
        launchlog.append(path, {"launch": "a", "result": "visible", "first_window": 30.0, "supersedes": True})
        # Records from before launch ids are kept as they are.
        launchlog.append(path, {"app": "notepad", "first_window": 0.4})
        recs = launchlog.read(path)
        self.assertEqual([r.get("launch") for r in recs], ["b", "a", None])
        self.assertEqual(recs[1]["result"], "visible")

    def test_stage_durations_run_to_the_next_stage_and_the_last_to_visible(self):
        rec = visible("x", "stopped", "new connection",
                      {"starting": 0.0, "preparing": 22.0, "signing_in": 22.3, "opening": 38.0}, 41.5)
        self.assertEqual(launchlog.durations(rec), {"starting": 22.0, "preparing": 0.3, "signing_in": 15.7, "opening": 3.5})
        self.assertEqual(launchlog.durations(dict(rec, result="failed")), {})

    def test_medians_need_three_launches_from_the_same_starting_point(self):
        recs = [visible(str(i), "stopped", "new connection", {"starting": 0, "signing_in": 20 + i}, 40 + i) for i in range(2)]
        learned = launchlog.learn(recs)
        k = launchlog.key("stopped", "new connection")
        self.assertEqual(launchlog.remaining(learned, k, "starting", 0), -1)
        self.assertEqual(launchlog.late_after(learned, k, "starting"), -1)
        recs.append(visible("2", "stopped", "new connection", {"starting": 0, "signing_in": 22}, 42))
        recs.append(visible("3", "running", "session", {"opening": 0}, 0.5))
        learned = launchlog.learn(recs)
        self.assertEqual(launchlog.expected(learned, k), {"starting": 21, "signing_in": 20})
        # 21 s in starting, 5 s gone, then 20 s signing in.
        self.assertEqual(launchlog.remaining(learned, k, "starting", 5), 36)
        self.assertEqual(launchlog.remaining(learned, k, "starting", 30), 20)
        self.assertEqual(launchlog.late_after(learned, k, "starting"), 34.5)
        # Another starting point knows nothing yet.
        self.assertEqual(launchlog.remaining(learned, launchlog.key("running", "session"), "opening", 0), -1)

    def test_summary_for_settings(self):
        rec = visible("x", "running", "new connection", {"signing_in": 0.06, "opening": 1.7}, 2.6)
        out = launchlog.summary(rec)
        self.assertEqual(out["seconds"], 2.6)
        self.assertEqual(out["stages"], [{"stage": "signing_in", "seconds": 1.64}, {"stage": "opening", "seconds": 0.9}])
        failed = launchlog.summary({"launch": "y", "name": "Firefox", "result": "failed", "reason": "hidden", "ended": 20.1})
        self.assertEqual((failed["result"], failed["reason"], failed["seconds"]), ("failed", "hidden", 20.1))
        self.assertIsNone(launchlog.summary(None))


class RdpArguments(unittest.TestCase):
    def test_the_launch_id_and_first_stage_go_to_wildos_rdp(self):
        args = rdp.loading_arguments("wildos-winmode-firefox", "Firefox", "", "", r"C:\firefox.exe", "3fa9c01b", "starting")
        self.assertEqual(args[:4], ["--launch-id", "3fa9c01b", "--stage", "starting"])
        self.assertNotIn("--reason", args)

    def test_a_client_that_ended_before_its_arguments_is_replaced(self):
        d = tempfile.mkdtemp()
        c = rdp.Connection(lambda o: None, lambda: None, os.path.join(d, "connection.log"))
        started = []

        class Pipe:
            def __init__(self, broken):
                self.broken = broken

            def write(self, data):
                if self.broken:
                    raise BrokenPipeError()
                started.append(data)

            def close(self):
                pass

        def popen(cmd, env):
            c.proc = SimpleNamespace(stdin=Pipe(broken=False), poll=lambda: None)
            cmds.append(cmd)
        cmds = []
        c.proc, c.waiting = SimpleNamespace(stdin=Pipe(True), poll=lambda: None), True
        c._popen = popen
        with mock.patch.object(rdp.GLib, "get_monotonic_time", lambda: 1):
            c.start(["/v:x"], "pw")
        self.assertEqual(len(cmds), 1)
        self.assertEqual(started, [b"/v:x\n/p:pw\n"])

    def test_five_old_connection_logs_are_kept(self):
        d = tempfile.mkdtemp()
        log = os.path.join(d, "connection.log")
        c = rdp.Connection(lambda o: None, lambda: None, log)
        c.native_client = "/bin/true"
        with mock.patch.object(rdp.GLib, "child_watch_add", lambda *a: None):
            for i in range(7):
                c._popen(["/bin/sh", "-c", f"echo {i}"], None)
                c.proc.wait()
                c.proc.stdin.close()
        with open(log + ".5") as f:
            self.assertEqual(f.read().strip(), "1")
        self.assertFalse(os.path.exists(log + ".6"))


class Remote:
    def __init__(self):
        self.sent = []

    def __getattr__(self, name):
        return lambda *args, **kw: self.sent.append((name, args, kw))


class Conn:
    def __init__(self, running=False, open_=False):
        self.running, self.open, self.started = running, open_, None
        self.spawned = []

    def spawn(self, *args, **kw):
        self.spawned.append(kw)
        self.running = True
        return True


class AgentLaunches(unittest.TestCase):
    def agent(self, state="Stopped", conn=None):
        a = agent.Agent.__new__(agent.Agent)
        a.removing, a.activation, a.queue, a.watched, a.ended_launches = False, None, [], [], []
        a.host, a.windows, a.pending, a.learned, a.stage_timer = {"state": state, "vm": "shut off"}, [], {}, {}, None
        a.registry, a.loading, a.wake_times, a.waking = {"firefox": {"name": "Firefox"}}, {}, {}, False
        a.conn, a.remote = conn or Conn(), Remote()
        a.last_launch = None
        a.end_preparing = lambda: None
        a.show_starting = lambda name, app: None
        a.hide_starting = lambda: None
        a.watch_installer = lambda path: None
        a.changed = lambda: None
        a.asked = []
        a.call_json = lambda method, args=None, signature=None, done=None, timeout=600: a.asked.append((method, args, done))
        self.data = tempfile.mkdtemp()
        patches = [mock.patch.object(agent.config, "user_data_dir", lambda: self.data),
                   mock.patch.object(agent.GLib, "timeout_add", lambda ms, fn: 1)]
        for p in patches:
            p.start()
            self.addCleanup(p.stop)
        return a

    def records(self):
        return launchlog.read(os.path.join(self.data, "launches.jsonl"))

    def test_a_cold_launch_gets_an_id_and_its_stages_as_they_happen(self):
        a = self.agent()
        a.launch(r"C:\Program Files\Mozilla Firefox\firefox.exe", [], "Firefox", "firefox", lambda m: None)
        (lid, launch), = a.pending.items()
        self.assertRegex(lid, r"^[0-9a-f]{8}$")
        self.assertEqual(a.conn.spawned[0]["launch_id"], lid)
        self.assertEqual(a.conn.spawned[0]["stage"], "starting")
        method, args, woke = a.asked[0]
        self.assertEqual((method, args), ("WakeLaunch", (lid,)))
        # The system service says where it is, while Wake is still running.
        a.host_signal(None, None, None, None, "WakeStage", GLib_tuple(json.dumps({"launch": lid, "stage": "preparing",
                                                                                     "seconds": 22, "from": "stopped"})))
        stages = [s[1][1] for s in a.remote.sent if s[0] == "launch_stage"]
        self.assertEqual(stages, ["starting", "preparing"])
        self.assertEqual(list(launch["stages"]), ["starting", "preparing"])
        # Stages never go back.
        a.host_signal(None, None, None, None, "WakeStage", GLib_tuple(json.dumps({"stage": "starting"})))
        self.assertEqual(list(launch["stages"]), ["starting", "preparing"])

    def test_only_wildos_rdp_says_the_app_opened(self):
        a = self.agent("Running", Conn(True, True))
        a.host["vm"] = "running"
        a.lookup_window = lambda handle, done: done("firefox")
        a.launch(r"C:\firefox.exe", [], "Firefox", "firefox", lambda m: None)
        (lid, launch), = a.pending.items()
        # Taken over, then hidden before its first picture (16:59): nothing recorded.
        a.remote_window(0x2005a, "Firefox")
        a.window_appeared("firefox", 0x2005a, 5.0, "window listed")
        self.assertEqual(self.records(), [])
        a.remote_result(lid, "failed", "hidden", 0x8004e, 20.0)
        a.remote_result(lid, "failed", "cancelled", 0, 25.0)
        recs = self.records()
        self.assertEqual((recs[-1]["result"], recs[-1]["reason"]), ("failed", "hidden"))
        # Then it showed after all: that counts instead.
        a.remote_result(lid, "visible", "", 0x8004e, 31.0)
        recs = self.records()
        self.assertEqual(len(recs), 1)
        self.assertEqual(recs[0]["result"], "visible")
        self.assertTrue(recs[0]["supersedes"])
        self.assertIn("window_taken", recs[0])
        self.assertEqual(a.last_launch["launch"], lid)

    def test_a_client_that_exits_without_a_result_lost_the_launch(self):
        a = self.agent()
        a.launch(r"C:\firefox.exe", [], "Firefox", "firefox", lambda m: None)
        (lid, launch), = a.pending.items()
        a.connection_exited()
        self.assertEqual(self.records()[0]["reason"], "connection_lost")

    def test_a_failed_wake_is_recorded_as_not_started(self):
        a = self.agent()
        a.conn.abandon = lambda: None
        out = []
        a.launch(r"C:\firefox.exe", [], "Firefox", "firefox", out.append)
        a.asked[0][2]({"ok": False, "error": "boom"})
        self.assertTrue(out[0])
        self.assertEqual(self.records()[0]["reason"], "not_started")

    def test_an_older_system_service_gets_plain_wake(self):
        a = self.agent()
        a.launch(r"C:\firefox.exe", [], "Firefox", "firefox", lambda m: None)
        a.asked[0][2]({"ok": False, "unanswered": True, "error": "GDBus.Error:org.freedesktop.DBus.Error.UnknownMethod: WakeLaunch"})
        self.assertEqual(a.asked[1][0], "Wake")

    def test_cancelled_while_windows_wakes_never_starts(self):
        a = self.agent()
        out = []
        a.launch(r"C:\firefox.exe", [], "Firefox", "firefox", out.append)
        (lid, _), = a.pending.items()
        a.remote_result(lid, "failed", "cancelled", 0, 3.0)
        self.assertEqual(a.queue, [])
        self.assertEqual(out, [""])

    def test_a_hidden_main_window_is_shown_by_wild_guest(self):
        a = self.agent("Running", Conn(True, True))
        a.launch(r"C:\Program Files\Mozilla Firefox\firefox.exe", [], "Firefox", "firefox", lambda m: None)
        (lid, _), = a.pending.items()
        a.remote_result(lid, "failed", "hidden", 0x8004e, 20.0)
        method, args, _ = a.asked[-1]
        self.assertEqual(method, "GuestRequest")
        self.assertEqual(json.loads(args[0]), {"type": "show", "hwnd": 0x8004e,
                                               "program": r"C:\Program Files\Mozilla Firefox\firefox.exe"})

    def test_try_again_is_a_new_launch(self):
        a = self.agent()
        a.launch(r"C:\firefox.exe", ["-x"], "Firefox", "firefox", lambda m: None)
        (lid, _), = a.pending.items()
        relaunched = []
        a.launch = lambda *args: relaunched.append(args[:4])
        a.remote_action(lid, "retry")
        a.remote_action(lid, "retry")
        self.assertEqual(relaunched, [(r"C:\firefox.exe", ["-x"], "Firefox", "firefox")])


class Preconnect(unittest.TestCase):
    def agent(self):
        a = agent.Agent.__new__(agent.Agent)
        a.options, a.preconnect_for, a.last_wake_seen, a.preconnected = {}, None, None, False
        a.host = {"vm": "running", "guest_address": "192.168.207.10", "rdp_port": 3389}
        a.conn, a.desktop, a.activation_desktop = SimpleNamespace(running=False), SimpleNamespace(running=False), \
            SimpleNamespace(running=False)
        a.waking, a.queue, a.removing, a.activation, a.pending = False, [], False, None, {}
        a.end_preparing = lambda: None
        a.drive_folder = lambda: None
        a.credentials = lambda done: done({"account": "XPS", "password": "", "blank": True, "domain": ""})
        a.started = []

        def start(args, password):
            a.started.append(args)
            a.conn.running = True
        a.conn.start = start
        return a

    def test_after_a_new_wake_the_connection_opens_with_no_app(self):
        a = self.agent()
        timers = []
        with mock.patch.object(agent.GLib, "timeout_add_seconds", lambda s, fn: timers.append(fn) or 1):
            a.preconnect_soon({"action": "wake", "at": 100})
            self.assertEqual(timers, [])
            a.preconnect_soon({"action": "wake", "at": 100})
            self.assertEqual(timers, [])
            a.preconnect_soon({"action": "wake", "at": 200})
            self.assertEqual(len(timers), 1)
            timers[0]()
        self.assertEqual(len(a.started), 1)
        app = [x for x in a.started[0] if x.startswith("/app:")][0]
        self.assertIn("--start", app)
        self.assertTrue(a.preconnected)

    def test_never_while_something_else_has_the_session(self):
        for busy in ("desktop", "launch", "off"):
            a = self.agent()
            if busy == "desktop":
                a.desktop.running = True
            elif busy == "launch":
                a.pending = {"x": {"result": None}}
            else:
                a.host["vm"] = "shut off"
            a.preconnect()
            self.assertEqual(a.started, [], busy)

    def test_the_accounts_own_setting_turns_it_off(self):
        a = self.agent()
        a.options["preconnect"] = False
        a.last_wake_seen = 1
        with mock.patch.object(agent.GLib, "timeout_add_seconds", lambda s, fn: self.fail("scheduled")):
            a.preconnect_soon({"action": "wake", "at": 2})


def GLib_tuple(text):
    return SimpleNamespace(unpack=lambda: (text,))


class WakeStages(unittest.TestCase):
    def test_each_stage_is_said_as_it_begins(self):
        svc = system.Service.__new__(system.Service)
        svc.domain, svc.state, svc.cfg = "w", {}, {"guest_address": "x", "rdp_port": 3389}
        svc.full_memory = lambda: None
        svc.wait_rdp = lambda s: True
        seen = []
        with mock.patch.object(system.virsh, "state", lambda d: "paused"), \
                mock.patch.object(system.virsh, "resume", lambda d: None), \
                mock.patch.object(system.qga, "wait", lambda d, s: True), \
                mock.patch.object(system.qga, "set_time", lambda d: seen.append("clock")):
            out = system.Service.wake(svc, progress=lambda stage, s, came_from: seen.append((stage, came_from)))
        self.assertEqual(seen, [("starting", "paused"), ("preparing", "paused"), "clock", ("signing_in", "paused")])
        self.assertEqual(out["from"], "paused")
        self.assertIn("clock", out["stages"])

    def test_a_running_windows_only_signs_in(self):
        svc = system.Service.__new__(system.Service)
        svc.domain, svc.state = "w", {}
        svc.full_memory = lambda: None
        svc.wait_rdp = lambda s: True
        seen = []
        with mock.patch.object(system.virsh, "state", lambda d: "running"):
            system.Service.wake(svc, progress=lambda stage, s, came_from: seen.append(stage))
        self.assertEqual(seen, ["signing_in"])


class Timeline(unittest.TestCase):
    def test_a_launch_by_id_number_or_last(self):
        from winmode import cli
        recs = [{"launch": "aa11"}, {"app": "old"}, {"launch": "bb22"}]
        self.assertEqual(cli.find_launch("last", recs)["launch"], "bb22")
        self.assertEqual(cli.find_launch("2", recs)["launch"], "aa11")
        self.assertEqual(cli.find_launch("aa", recs)["launch"], "aa11")
        self.assertIsNone(cli.find_launch("9", recs))

    def test_both_sides_in_time_order(self):
        import io
        from contextlib import redirect_stdout
        from winmode import cli
        d = tempfile.mkdtemp()
        launchlog.append(os.path.join(d, "launches.jsonl"), visible("3fa9c01b", "running", "new connection",
                                                                    {"signing_in": 0.06}, 4.9))
        with open(os.path.join(d, "connection.log"), "w") as f:
            f.write("2026-12-16T16:59:43.120 launch=3fa9c01b connected\nunrelated\n")
        journal = {"--user": [(1797440382.0, "launch=3fa9c01b +0.000s open 'Firefox'")]}
        out = io.StringIO()
        with mock.patch.object(cli.config, "user_data_dir", lambda: d), \
                mock.patch.object(cli, "journal_lines", lambda args: journal.get(args[0], []) if "-u" in args else []), \
                redirect_stdout(out):
            self.assertEqual(cli.timeline("last"), 0)
        text = out.getvalue()
        self.assertIn("Launch 3fa9c01b: Firefox", text)
        self.assertIn("agent    launch=3fa9c01b +0.000s open", text)
        self.assertIn("rdp log  2026-12-16T16:59:43.120 launch=3fa9c01b connected", text)
        self.assertNotIn("unrelated", text)


if __name__ == "__main__":
    unittest.main()
