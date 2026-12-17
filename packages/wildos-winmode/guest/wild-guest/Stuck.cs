using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;

namespace WildOS.Guest
{
    // A copy of a program that is running in this session with no window at
    // all takes every later start of a program that runs one copy only, and
    // nothing ever shows (#253: Affinity hung while it started; #202:
    // Acrobat Reader left processes behind). Windows mode asks wild-guest
    // what copies of a program being opened are running, with what each has
    // of windows, processor time and memory, and only on the person's word
    // ends them. Nothing here ends anything by itself: a copy may hold work
    // that isn't saved.
    static class Stuck
    {
        // Hidden windows Windows or a framework gives any program with a
        // window thread: none of them is, or can become, the app's window.
        static readonly List<string> helperClasses = new List<string>
        {
            "IME", "MSCTFIME UI", "GDI+ Hook Window Class", "CicMarshalWndClass", "OleMainThreadWndClass", "OleDdeWndClass",
            "tooltips_class32", "UserAdapterWindowClass", "crashpad_SessionEndWatcher", "Chrome_SystemMessageWindow",
            "Base_PowerMessageWindow",
        };
        static readonly List<string> helperTitles = new List<string> { "SystemResourceNotifyWindow", "MediaContextNotificationWindow" };

        const long FileTimeOrigin = 116444736000000000L;
        // A copy started this long before the click was running before it.
        const long BeforeSlackMs = 2000;
        const int EndWaitMs = 5000;

        // The copies of the program a launch path names that run in this
        // session: each one not started by another copy, with every process
        // it started. `since` is the click, in milliseconds since 1970.
        public static Dictionary<string, object> Copies(string path, long since)
        {
            string program, root;
            if (!Resolve(path, out program, out root)) return Reply("copies", "copies", new List<object>(), "why", "program");
            if (WarmPool.KeepsWarm(program)) return Reply("copies", "copies", new List<object>(), "why", "warm");
            var parents = SessionHelper.Snapshot();
            var matching = Matching(program, root, parents);
            var windows = AllWindows();
            long now = NowMs();
            var list = new List<object>();
            foreach (var m in matching)
            {
                long parent;
                if (parents.TryGetValue(m.Key, out parent) && matching.ContainsKey(parent) && matching[parent] <= m.Value) continue;
                var tree = Tree((uint)m.Key, parents);
                long cpu = 0, memory = 0, processes = 0;
                foreach (var t in tree)
                {
                    processes++;
                    cpu += CpuMs((uint)t.Key);
                    memory += MemoryBytes((uint)t.Key);
                }
                var shown = new List<object>();
                long helpers = 0;
                foreach (var w in windows)
                {
                    if (!tree.ContainsKey(w.Value)) continue;
                    var hwnd = new IntPtr(w.Key);
                    if (Helper(hwnd)) helpers++;
                    else shown.Add(Describe(hwnd));
                }
                var c = new Dictionary<string, object>();
                c["pid"] = m.Key;
                c["started_ms"] = m.Value;
                c["before"] = m.Value < since - BeforeSlackMs;
                c["age_s"] = Math.Max(0, (now - m.Value) / 1000);
                c["processes"] = processes;
                c["cpu_ms"] = cpu;
                c["memory_mb"] = memory / (1024 * 1024);
                c["windows"] = shown;
                c["helper_windows"] = helpers;
                c["image"] = Path.GetFileName(Windows.ImagePath((uint)m.Key) ?? "");
                list.Add(c);
            }
            return Reply("copies", "copies", list, "at_ms", now);
        }

        // Ends the copies Copies listed ({"pid", "started_ms"} each) and
        // everything they started, once the person said so. A copy that
        // has a window by now (it came after all) stops the lot: nothing is
        // ended. Waits a few seconds for them to be gone.
        public static Dictionary<string, object> End(string path, List<object> copies)
        {
            string program, root;
            if (!Resolve(path, out program, out root) || WarmPool.KeepsWarm(program)) return Reply("end", "gone", false, "why", "program");
            var parents = SessionHelper.Snapshot();
            var matching = Matching(program, root, parents);
            var windows = AllWindows();
            var trees = new List<object>();
            foreach (object o in copies ?? new List<object>())
            {
                var c = o as Dictionary<string, object>;
                long pid = Json.Num(c, "pid", 0), was = Json.Num(c, "started_ms", 0);
                long started;
                // Gone already, or the number is another process's now.
                if (pid <= 0 || !matching.TryGetValue(pid, out started) || started - was > 1 || was - started > 1) continue;
                var tree = Tree((uint)pid, parents);
                foreach (var w in windows)
                {
                    if (!tree.ContainsKey(w.Value) || Helper(new IntPtr(w.Key))) continue;
                    Log.Write("stuck: " + Path.GetFileName(program ?? root) + " has a window now; nothing ended");
                    return Reply("end", "gone", false, "why", "window");
                }
                trees.Add(tree);
            }
            if (trees.Count == 0) return Reply("end", "gone", true, "ended", 0L, "failed", 0L, "left", 0L, "why", "gone");
            long ended = 0, failed = 0;
            var handles = new List<object>();
            foreach (object o in trees)
            {
                var tree = (Dictionary<long, long>)o;
                // Children first, so none is left for its parent to start
                // again.
                foreach (object youngest in YoungestFirst(tree))
                {
                    uint pid = (uint)(long)youngest;
                    IntPtr wait = Native.OpenProcess(Native.SYNCHRONIZE, false, pid);
                    if (wait != IntPtr.Zero) handles.Add(wait);
                    if (Terminate(pid)) ended++;
                    // One that ended meanwhile wasn't refused.
                    else if (SessionHelper.Created(pid) != 0) failed++;
                }
            }
            int began = Environment.TickCount;
            long left = 0;
            foreach (object o in handles)
            {
                var h = (IntPtr)o;
                int spent = unchecked(Environment.TickCount - began);
                uint remaining = (uint)Math.Max(0, EndWaitMs - spent);
                if (Native.WaitForSingleObject(h, remaining) != Native.WAIT_OBJECT_0) left++;
                Native.CloseHandle(h);
            }
            string what = "stuck: ended " + ended.ToString(CultureInfo.InvariantCulture) + " process(es) of " + Path.GetFileName(program ?? root);
            string after = failed.ToString(CultureInfo.InvariantCulture) + " refused, " + left.ToString(CultureInfo.InvariantCulture) + " still running";
            Log.Write(what + " with no window, as the person asked; " + after);
            return Reply("end", "gone", left == 0 && failed == 0, "ended", ended, "failed", failed, "left", left);
        }

        // A program's full path, or the folder of the package a packaged
        // app comes from (any program in it may be the app's).
        static bool Resolve(string path, out string program, out string root)
        {
            program = null;
            root = null;
            string app = Packages.AumidFor(path);
            if (app != null)
            {
                string family = Packages.Family(app);
                var roots = family == null ? null : Packages.Roots(family);
                if (roots != null && roots.Count > 0) root = roots[0];
                return root != null;
            }
            program = Paths.Local(path);
            return program != null;
        }

        // Every process of this session running the program: pid to when it
        // started, in milliseconds since 1970.
        static Dictionary<long, long> Matching(string program, string root, Dictionary<long, long> parents)
        {
            var found = new Dictionary<long, long>();
            uint session = (uint)System.Diagnostics.Process.GetCurrentProcess().SessionId;
            foreach (var p in parents)
            {
                uint pid = (uint)p.Key;
                uint s;
                if (pid == 0 || !Native.ProcessIdToSessionId(pid, out s) || s != session) continue;
                string image = Windows.ImagePath(pid);
                if (image == null) continue;
                bool same = program != null ? string.Equals(image, program, StringComparison.OrdinalIgnoreCase) : Paths.Inside(image, root);
                if (!same) continue;
                long created = SessionHelper.Created(pid);
                if (created != 0) found[p.Key] = (created - FileTimeOrigin) / 10000;
            }
            return found;
        }

        // Every top-level window, shown or not, cloaked or not: handle to
        // the process it belongs to.
        static Dictionary<long, long> AllWindows()
        {
            var all = new Dictionary<long, long>();
            Native.EnumWindows(delegate (IntPtr hwnd, IntPtr param)
            {
                uint pid;
                Native.GetWindowThreadProcessId(hwnd, out pid);
                all[hwnd.ToInt64()] = pid;
                return true;
            }, IntPtr.Zero);
            return all;
        }

        static bool Helper(IntPtr hwnd)
        {
            if (Native.IsWindowVisible(hwnd)) return false;
            var cls = new StringBuilder(256);
            Native.GetClassName(hwnd, cls, cls.Capacity);
            string name = cls.ToString();
            if (helperClasses.Contains(name) || name.StartsWith(".NET-BroadcastEventWindow", StringComparison.Ordinal)) return true;
            var title = new StringBuilder(64);
            Native.GetWindowText(hwnd, title, title.Capacity);
            if (helperTitles.Contains(title.ToString())) return true;
            // A hidden window with no size can't be shown as anything.
            Native.RECT rect;
            return Native.GetWindowRect(hwnd, out rect) && (rect.Right - rect.Left <= 1 || rect.Bottom - rect.Top <= 1);
        }

        // What Windows mode records of a window: never its title.
        static Dictionary<string, object> Describe(IntPtr hwnd)
        {
            var cls = new StringBuilder(256);
            Native.GetClassName(hwnd, cls, cls.Capacity);
            int cloaked = 0;
            try { Native.DwmGetWindowAttribute(hwnd, Native.DWMWA_CLOAKED, out cloaked, 4); } catch (DllNotFoundException) { }
            Native.RECT rect;
            Native.GetWindowRect(hwnd, out rect);
            var w = new Dictionary<string, object>();
            w["hwnd"] = hwnd.ToInt64();
            w["class"] = cls.ToString();
            w["visible"] = Native.IsWindowVisible(hwnd);
            w["cloaked"] = cloaked != 0;
            w["width"] = (long)(rect.Right - rect.Left);
            w["height"] = (long)(rect.Bottom - rect.Top);
            return w;
        }

        // A process and every process it started: pid to when each started
        // (FILETIME). A child is younger than its parent: an older process
        // holding a number again isn't one.
        static Dictionary<long, long> Tree(uint root, Dictionary<long, long> parents)
        {
            var tree = new Dictionary<long, long>();
            tree[root] = SessionHelper.Created(root);
            bool grew = true;
            while (grew)
            {
                grew = false;
                foreach (var p in parents)
                {
                    long parentCreated;
                    if (p.Key == p.Value || tree.ContainsKey(p.Key) || !tree.TryGetValue(p.Value, out parentCreated)) continue;
                    long c = SessionHelper.Created((uint)p.Key);
                    if (c == 0 || c < parentCreated) continue;
                    tree[p.Key] = c;
                    grew = true;
                }
            }
            return tree;
        }

        // A tree's processes youngest first, so what a process started
        // comes before it.
        static List<object> YoungestFirst(Dictionary<long, long> tree)
        {
            var order = new List<object>();
            var taken = new Dictionary<long, long>();
            for (;;)
            {
                bool found = false;
                long best = 0, bestAt = long.MinValue;
                foreach (var t in tree)
                {
                    if (taken.ContainsKey(t.Key) || t.Value < bestAt) continue;
                    best = t.Key;
                    bestAt = t.Value;
                    found = true;
                }
                if (!found) return order;
                taken[best] = best;
                order.Add(best);
            }
        }

        static long CpuMs(uint pid)
        {
            IntPtr h = Native.OpenProcess(Native.PROCESS_QUERY_LIMITED_INFORMATION, false, pid);
            if (h == IntPtr.Zero) return 0;
            try
            {
                long created, exit, kernel, user;
                return Native.GetProcessTimes(h, out created, out exit, out kernel, out user) ? (kernel + user) / 10000 : 0;
            }
            finally { Native.CloseHandle(h); }
        }

        static long MemoryBytes(uint pid)
        {
            IntPtr h = Native.OpenProcess(Native.PROCESS_QUERY_LIMITED_INFORMATION | Native.PROCESS_VM_READ, false, pid);
            if (h == IntPtr.Zero) return 0;
            try
            {
                var counters = new Native.PROCESS_MEMORY_COUNTERS();
                counters.cb = (uint)System.Runtime.InteropServices.Marshal.SizeOf(typeof(Native.PROCESS_MEMORY_COUNTERS));
                return Native.K32GetProcessMemoryInfo(h, ref counters, counters.cb) ? counters.WorkingSetSize.ToInt64() : 0;
            }
            finally { Native.CloseHandle(h); }
        }

        static bool Terminate(uint pid)
        {
            IntPtr h = Native.OpenProcess(Native.PROCESS_TERMINATE, false, pid);
            if (h == IntPtr.Zero) return false;
            try { return Native.TerminateProcess(h, 1); }
            finally { Native.CloseHandle(h); }
        }

        static long NowMs()
        {
            return (DateTime.UtcNow.Ticks - new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Utc).Ticks) / TimeSpan.TicksPerMillisecond;
        }

        static Dictionary<string, object> Reply(string type, params object[] pairs)
        {
            var m = new Dictionary<string, object>();
            m["type"] = type;
            for (int i = 0; i + 1 < pairs.Length; i += 2) m[(string)pairs[i]] = pairs[i + 1];
            return m;
        }
    }
}
