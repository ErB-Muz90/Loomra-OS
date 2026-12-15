using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Threading;

namespace WildOS.Guest
{
    // A program that closed its windows but left processes behind (Acrobat
    // Reader does, #202) takes the next start of itself and shows nothing,
    // so the app never opens again until those are ended by hand. A start
    // is let run as usual; only when no window of the program comes and the
    // copies that were already running still show none are those copies,
    // with everything they started, ended and the program started once
    // more. A program waiting in the notification area shows its window
    // when started again, so it is left alone.
    static class Leftovers
    {
        const int WaitMs = 12000;
        // A copy this young may still be opening its first window.
        const long YoungTicks = 10L * TimeSpan.TicksPerSecond;

        // Copies of the program in this session that show no window, as a
        // set of pids (each maps to itself).
        public static Dictionary<long, long> Find(string program)
        {
            var found = new Dictionary<long, long>();
            if (string.IsNullOrEmpty(program)) return found;
            uint session = (uint)Process.GetCurrentProcess().SessionId;
            var shown = ShownPids();
            var parents = SessionHelper.Snapshot();
            long now = DateTime.UtcNow.Ticks - FileTimeOrigin;
            foreach (var p in parents)
            {
                uint pid = (uint)p.Key;
                uint s;
                if (pid == 0 || !Native.ProcessIdToSessionId(pid, out s) || s != session) continue;
                string image = Windows.ImagePath(pid);
                if (image == null || !string.Equals(image, program, StringComparison.OrdinalIgnoreCase)) continue;
                long created = SessionHelper.Created(pid);
                if (created == 0 || now - created < YoungTicks) continue;
                bool showing = false;
                long size;
                foreach (var member in Tree(pid, parents, out size))
                {
                    if (shown.ContainsKey(member.Value)) { showing = true; break; }
                }
                if (!showing) found[pid] = pid;
            }
            return found;
        }

        // After a start that had leftovers: once no window of the program
        // came in time, end the leftovers and start it again.
        public static void Watch(string program, Dictionary<long, long> leftovers, ProcessStartInfo start)
        {
            bool any = false;
            foreach (var l in leftovers) { any = true; break; }
            if (!any) return;
            var thread = new Thread(delegate ()
            {
                try { Settle(program, leftovers, start); }
                catch (Exception e) { Log.Write("leftovers: " + e.Message); }
            });
            thread.IsBackground = true;
            thread.Start();
        }

        static void Settle(string program, Dictionary<long, long> leftovers, ProcessStartInfo start)
        {
            int began = Environment.TickCount;
            while (unchecked(Environment.TickCount - began) < WaitMs)
            {
                Thread.Sleep(500);
                if (ProgramShowing(program)) return;
            }
            var still = Find(program);
            var parents = SessionHelper.Snapshot();
            long ended = 0;
            foreach (var l in leftovers)
            {
                if (!still.ContainsKey(l.Key)) continue;
                long size;
                var tree = Tree((uint)l.Key, parents, out size);
                // Children first, so none is left for its parent to restart.
                for (long i = size - 1; i >= 0; i--)
                {
                    if (End((uint)tree[i])) ended++;
                }
            }
            if (ended == 0) return;
            string what = "leftovers: ended " + ended.ToString(CultureInfo.InvariantCulture) + " windowless process(es) of ";
            Log.Write(what + Path.GetFileName(program) + ", starting it again");
            Thread.Sleep(500);
            try { Process.Start(start); }
            catch (Exception e) { Log.Write("leftovers: start again: " + e.Message); }
        }

        static bool ProgramShowing(string program)
        {
            var parents = SessionHelper.Snapshot();
            foreach (var w in ShownPids())
            {
                // The window's own process or one that started it.
                long at = w.Key;
                for (int depth = 0; depth < 8 && at > 0; depth++)
                {
                    string image = Windows.ImagePath((uint)at);
                    if (image != null && string.Equals(image, program, StringComparison.OrdinalIgnoreCase)) return true;
                    long parent;
                    if (!parents.TryGetValue(at, out parent) || parent == at) break;
                    at = parent;
                }
            }
            return false;
        }

        static Dictionary<long, long> ShownPids()
        {
            var pids = new Dictionary<long, long>();
            foreach (object o in Windows.List())
            {
                var w = o as Dictionary<string, object>;
                object pid;
                if (w != null && w.TryGetValue("pid", out pid) && pid is long) pids[(long)pid] = (long)pid;
            }
            return pids;
        }

        // A process and every process it started, parents before children:
        // position to pid. A child is younger than its parent: an older
        // process holding a number again isn't one.
        static Dictionary<long, long> Tree(uint root, Dictionary<long, long> parents, out long size)
        {
            var tree = new Dictionary<long, long>();
            var created = new Dictionary<long, long>();
            tree[0] = root;
            size = 1;
            created[root] = SessionHelper.Created(root);
            for (long i = 0; i < size; i++)
            {
                long at = tree[i];
                foreach (var p in parents)
                {
                    if (p.Value != at || p.Key == at || created.ContainsKey(p.Key)) continue;
                    long c = SessionHelper.Created((uint)p.Key);
                    if (c == 0 || c < created[at]) continue;
                    created[p.Key] = c;
                    tree[size++] = p.Key;
                }
            }
            return tree;
        }

        static bool End(uint pid)
        {
            IntPtr h = Native.OpenProcess(Native.PROCESS_TERMINATE, false, pid);
            if (h == IntPtr.Zero) return false;
            try { return Native.TerminateProcess(h, 1); }
            finally { Native.CloseHandle(h); }
        }

        // FILETIME counts from 1601, DateTime ticks from year 1.
        const long FileTimeOrigin = 504911232000000000L;
    }
}
