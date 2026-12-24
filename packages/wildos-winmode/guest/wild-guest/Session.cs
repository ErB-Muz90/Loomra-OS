using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Pipes;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

namespace WildOS.Guest
{
    // The session helper: "wild-guest.exe --session", started by the
    // service in each session of the Windows mode account. It lists that
    // session's windows, starts programs inside it, so every app after the
    // first joins the one RemoteApp connection Loomra OS holds, and applies
    // Loomra OS's colours. It has no window of its own, so RemoteApp never
    // shows it and Windows still ends the session's apps as it normally
    // would.
    static class SessionHelper
    {
        // The account's own folder: the session runs with its ordinary,
        // non-elevated rights, which cannot write to ProgramData\WildOS.
        static readonly string SessionLog = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"WildOS\wild-guest-session.log");

        // Year 9999, the last moment a DateTime holds.
        public const long MaxUnixMs = 253402300799000;

        static Lines lines;
        static WarmPool pool;
        static string lastFingerprint;

        public static int Run()
        {
            Log.FilePath = SessionLog;
            NamedPipeClientStream pipe = null;
            for (int attempt = 0; attempt < 60 && pipe == null; attempt++)
            {
                try
                {
                    var p = new NamedPipeClientStream(".", "wildos-guest", PipeDirection.InOut, PipeOptions.Asynchronous);
                    p.Connect(2000);
                    pipe = p;
                }
                catch (Exception)
                {
                    Thread.Sleep(1000);
                }
            }
            if (pipe == null) return 1;
            lines = new Lines(pipe);
            Log.Write("session helper connected");
            Send(Message("session-hello", "pid", (long)Process.GetCurrentProcess().Id));
            try { Theme.Apply(Theme.Load()); } catch (Exception e) { Log.Write("theme: " + e.Message); }
            ConsoleDefault();
            Elevation.FoldersByShare(SharedDrive());
            RecycleBin.OffForShare(SharedDrive());
            pool = new WarmPool();
            new Thread(Watch) { IsBackground = true, Name = "windows" }.Start();
            try
            {
                string line;
                while ((line = lines.ReadLine()) != null)
                {
                    Dictionary<string, object> m;
                    try { m = Json.ParseObject(line); }
                    catch (Exception) { continue; }
                    if (m != null) Handle(m);
                }
            }
            catch (Exception e)
            {
                Log.Write("pipe closed: " + e.Message);
            }
            return 0;
        }

        const string Conhost = "{B23D10C0-E52E-411E-9D5B-C09FDF709C7D}";

        // In the Windows Loomra OS installed, a console a program opens itself
        // (an installer's script, a launcher's command line) shows in
        // Windows' own console window, as on Windows 10, rather than being
        // handed to Windows Terminal, which RemoteApp can lose. Only while
        // the account hasn't chosen: a choice made in Terminal's settings
        // stays, and a PC's own Windows keeps whatever it had.
        static void ConsoleDefault()
        {
            try
            {
                var settings = Json.ParseObject(File.ReadAllText(@"C:\ProgramData\WildOS\settings.json"));
                if (settings == null || Json.Bool(settings, "existing", false)) return;
                using (var k = Microsoft.Win32.Registry.CurrentUser.CreateSubKey(@"Console\%%Startup"))
                {
                    if (k.GetValue("DelegationConsole") != null || k.GetValue("DelegationTerminal") != null) return;
                    k.SetValue("DelegationConsole", Conhost, Microsoft.Win32.RegistryValueKind.String);
                    k.SetValue("DelegationTerminal", Conhost, Microsoft.Win32.RegistryValueKind.String);
                    Log.Write("console: programs' own consoles open in Windows' console window");
                }
            }
            catch (Exception e)
            {
                Log.Write("console: " + e.Message);
            }
        }

        static Dictionary<string, object> Message(string type, params object[] pairs)
        {
            var m = new Dictionary<string, object>();
            m["type"] = type;
            for (int i = 0; i + 1 < pairs.Length; i += 2) m[(string)pairs[i]] = pairs[i + 1];
            return m;
        }

        static void Send(Dictionary<string, object> m)
        {
            try { lines.Write(m); }
            catch (Exception) { Environment.Exit(0); }
        }

        // Once a second is plenty for noticing that the last app closed and
        // costs nothing measurable; Loomra OS asks about a new window directly
        // the moment it sees one, so taskbar grouping does not wait for it.
        static void Watch()
        {
            OnConnect(false);
            long connected = ConnectTime();
            while (true)
            {
                long now = ConnectTime();
                if (now != connected)
                {
                    connected = now;
                    OnConnect(true);
                }
                try
                {
                    var list = Windows.List();
                    string fp = Windows.Fingerprint(list);
                    if (fp != lastFingerprint)
                    {
                        lastFingerprint = fp;
                        Send(Message("windows", "windows", list));
                    }
                }
                catch (Exception e)
                {
                    Log.Write("windows: " + e.Message);
                }
                Thread.Sleep(1000);
            }
        }

        static readonly object connecting = new object();

        // Windows does not send a reconnecting RemoteApp client the windows
        // already on screen, so they arrive blank until they next change.
        // Every window is redrawn whenever a client connects (the session's
        // connect time moves, which also catches a connection taking over one
        // Windows still thinks is open), and once more a moment later for
        // apps that paint late. Mapping the drive can take up to a minute,
        // so all of it runs beside the window list, which must keep going:
        // Loomra OS reads from it whether an app is still open.
        static void OnConnect(bool redraw)
        {
            var t = new Thread(delegate ()
            {
                lock (connecting)
                {
                    MapDrive();
                    if (!redraw) return;
                    Thread.Sleep(500);
                    RedrawAll();
                    Thread.Sleep(1500);
                    RedrawAll();
                }
            });
            t.IsBackground = true;
            t.Start();
        }

        // Z: is the folders Loomra OS shares through the RemoteApp connection
        // (FreeRDP's /drive:wildos), which exists only while it is connected,
        // so it is mapped again on every connect. \\tsclient appears a moment
        // after the connection does, and on a slow PC (Loomra OS itself in a
        // virtual machine) that moment can be most of a minute.
        static string SharedDrive()
        {
            try
            {
                var settings = Json.ParseObject(File.ReadAllText(@"C:\ProgramData\WildOS\settings.json"));
                string d = Json.Str(settings, "drive");
                if (!string.IsNullOrEmpty(d)) return d + ":";
            }
            catch (Exception) { }
            return "Z:";
        }

        const string Share = @"\\tsclient\wildos";

        static bool Mapped(string drive)
        {
            var current = new StringBuilder(260);
            int length = current.Capacity;
            return Native.WNetGetConnection(drive, current, ref length) == 0 &&
                string.Equals(current.ToString(), Share, StringComparison.OrdinalIgnoreCase);
        }

        static bool MapDrive(int seconds = 60)
        {
            string drive = SharedDrive();
            if (Mapped(drive)) return true;
            int result = 0;
            for (int attempt = 0; attempt < seconds; attempt++)
            {
                // A program started with the connection maps the drive from
                // its own process too, so the other one may have got there
                // first; a working mapping is never taken down.
                if (Mapped(drive)) return true;
                Native.WNetCancelConnection2(drive, 0, true);
                var resource = new Native.NETRESOURCE { dwType = Native.RESOURCETYPE_DISK, lpLocalName = drive, lpRemoteName = Share };
                result = Native.WNetAddConnection2(resource, null, null, 0);
                if (result == 0)
                {
                    Log.Write("mapped " + drive + " to " + Share + (attempt > 0 ? " after " + attempt + " s" : ""));
                    MakeAutoRecover(drive);
                    return true;
                }
                Thread.Sleep(1000);
            }
            Log.Write("couldn't map " + drive + " to " + Share + ": error " + result);
            gaveUpOn = ConnectTime();
            return false;
        }

        // The connection a mapping attempt last gave up on, so launches
        // after it don't each wait out the same failure.
        static long gaveUpOn = -1;

        // Every program waits for the drive, not only one on it or given a
        // file there: setup moves Desktop, Documents and Downloads to Z:, so
        // an installer, a Save dialog or Office opening Documents reads Z:
        // as it starts, and started before the mapping it said Z:\ wasn't
        // available. One that names the drive tries again even after a
        // failure, since it can't run at all without it.
        static void WaitForDrive(Dictionary<string, object> m)
        {
            string drive = SharedDrive();
            if (Mapped(drive)) return;
            bool onDrive = false;
            string prefix = drive + "\\";
            foreach (string s in new[] { Json.Str(m, "path"), Json.Str(m, "cwd"), Json.Str(m, "arguments") })
            {
                if (s != null && s.IndexOf(prefix, StringComparison.OrdinalIgnoreCase) >= 0) onDrive = true;
            }
            var list = Json.List(m, "args");
            if (list != null)
            {
                foreach (object a in list)
                {
                    var s = a as string;
                    if (s != null && s.IndexOf(prefix, StringComparison.OrdinalIgnoreCase) >= 0) onDrive = true;
                }
            }
            lock (connecting)
            {
                long now = ConnectTime();
                if (!onDrive && now == gaveUpOn) return;
                MapDrive(30);
            }
        }

        // Setup points Office's AutoRecover at this hidden folder but can't
        // make it, since the drive doesn't exist until a connection does.
        static void MakeAutoRecover(string drive)
        {
            try
            {
                string documents = drive + @"\Documents";
                if (!Directory.Exists(documents)) return;
                var dir = Directory.CreateDirectory(documents + @"\.autorecover");
                dir.Attributes |= FileAttributes.Hidden;
            }
            catch (Exception e)
            {
                Log.Write("autorecover folder: " + e.Message);
            }
        }

        static long ConnectTime()
        {
            IntPtr buffer;
            uint bytes;
            if (!Native.WTSQuerySessionInformation(IntPtr.Zero, Native.WTS_CURRENT_SESSION, Native.WTSSessionInfo, out buffer, out bytes)) return 0;
            try
            {
                if (bytes < Native.WTSINFO_ConnectTime + 8) return 0;
                long time;
                Native.CopyLong(out time, new IntPtr(buffer.ToInt64() + Native.WTSINFO_ConnectTime), 8UL);
                return time;
            }
            finally { Native.WTSFreeMemory(buffer); }
        }

        static void RedrawAll()
        {
            Native.EnumWindows((hwnd, param) =>
            {
                if (Native.IsWindowVisible(hwnd))
                    Native.RedrawWindow(hwnd, IntPtr.Zero, IntPtr.Zero,
                        Native.RDW_INVALIDATE | Native.RDW_ERASE | Native.RDW_FRAME | Native.RDW_ALLCHILDREN | Native.RDW_UPDATENOW);
                return true;
            }, IntPtr.Zero);
        }

        static void Handle(Dictionary<string, object> m)
        {
            object id;
            m.TryGetValue("id", out id);
            string type = Json.Str(m, "type");
            Dictionary<string, object> reply;
            try
            {
                switch (type)
                {
                    case "windows":
                        reply = Message("windows", "windows", Windows.List());
                        break;
                    case "window":
                        reply = Message("window", "window", Windows.Describe(new IntPtr(Json.Num(m, "hwnd", 0)), false));
                        break;
                    case "running":
                        reply = Running(m);
                        break;
                    case "copies":
                        reply = Stuck.Copies(Json.Str(m, "path"), Json.Num(m, "since", 0));
                        break;
                    case "end":
                        EndCopies(id, m);
                        return;
                    case "launch":
                        if (!Mapped(SharedDrive()))
                        {
                            LaunchAfterDrive(id, m);
                            return;
                        }
                        reply = LaunchWarm(m) ?? Launch(m, true);
                        break;
                    case "warm":
                        pool.SetWanted(Json.List(m, "apps"), (int)Json.Num(m, "limit", 0));
                        reply = Message("warm", "ok", true);
                        break;
                    case "warm-list":
                        reply = Message("warm-list", "apps", pool.Describe());
                        break;
                    case "documents":
                        // Office busy past the wait still leaves the window
                        // titles to go by; office is then null, not empty.
                        List<object> office = null;
                        try { office = pool.OfficeDocuments(); }
                        catch (Exception e) { Log.Write("documents: " + e.Message); }
                        reply = Message("documents", "office", office, "windows", Windows.List());
                        break;
                    case "packaged-apps":
                        ListPackaged(id, Json.Bool(m, "icons", true));
                        return;
                    case "theme":
                        Theme.Apply(m);
                        reply = Message("theme", "ok", true, "applied", true);
                        break;
                    case "show":
                        reply = Json.Bool(m, "surface", false) ? Surface(m) : Show(m);
                        break;
                    default:
                        reply = Message("error", "error", "unknown type " + type);
                        break;
                }
            }
            catch (Exception e)
            {
                reply = Message("error", "error", e.Message);
            }
            reply["id"] = id;
            Send(reply);
        }

        // The drive can take up to a minute to appear after a connection,
        // and the window list Loomra OS asks for meanwhile mustn't queue
        // behind it. Store apps start through COM, so the thread is STA like
        // the one it stands in for.
        static void LaunchAfterDrive(object id, Dictionary<string, object> m)
        {
            var t = new Thread(delegate ()
            {
                Dictionary<string, object> reply;
                try
                {
                    WaitForDrive(m);
                    reply = LaunchWarm(m) ?? Launch(m, true);
                }
                catch (Exception e)
                {
                    reply = Message("error", "error", e.Message);
                }
                reply["id"] = id;
                Send(reply);
            });
            t.SetApartmentState(ApartmentState.STA);
            t.IsBackground = true;
            t.Start();
        }

        // Ending a stuck copy waits a few seconds for it to go; the window
        // list Loomra OS asks for meanwhile mustn't wait behind it.
        static void EndCopies(object id, Dictionary<string, object> m)
        {
            var t = new Thread(delegate ()
            {
                Dictionary<string, object> reply;
                try { reply = Stuck.End(Json.Str(m, "path"), Json.List(m, "copies")); }
                catch (Exception e) { reply = Message("error", "error", e.Message); }
                reply["id"] = id;
                Send(reply);
            });
            t.IsBackground = true;
            t.Start();
        }

        // Asked by the service, which can't see the account's packages. It
        // reads the Shell's Applications folder, which wants an apartment of
        // its own and takes a second or two: launches go on meanwhile.
        static void ListPackaged(object id, bool icons)
        {
            var t = new Thread(delegate ()
            {
                Dictionary<string, object> reply;
                try { reply = Message("packaged-apps", "apps", Packages.List(icons)); }
                catch (Exception e) { reply = Message("error", "error", e.Message); }
                reply["id"] = id;
                Send(reply);
            });
            t.SetApartmentState(ApartmentState.STA);
            t.IsBackground = true;
            t.Start();
        }

        static Dictionary<string, object> LaunchWarm(Dictionary<string, object> m)
        {
            if (pool == null || !string.IsNullOrEmpty(Json.Str(m, "arguments"))) return null;
            var args = new List<string>();
            var list = Json.List(m, "args");
            if (list != null) foreach (object a in list) args.Add(a as string ?? "");
            try { return pool.TryLaunch(Json.Str(m, "path"), args); }
            catch (Exception e)
            {
                Log.Write("warm launch: " + e.Message);
                return null;
            }
        }

        public static int StartOnce(string encoded)
        {
            Log.FilePath = SessionLog;
            try
            {
                var m = Json.ParseObject(Encoding.UTF8.GetString(Convert.FromBase64String(encoded)));
                if (FirstTime(Json.Str(m, "once")))
                {
                    var result = Launch(m);
                    if (Json.Str(result, "type") == "error") Log.Write("start: " + Json.Str(result, "error"));
                }
                else
                {
                    Log.Write("start: already started for this connection, which reconnected");
                }
            }
            catch (Exception e)
            {
                Log.Write("start: " + e.Message);
            }
            KeepConnection();
            return 0;
        }

        // Remote Desktop ends a RemoteApp connection soon after the last
        // program it started through that connection ends, and the session
        // helper's programs don't count. Every app opened after that paid
        // for a new connection (about 4.5 s on an XPS 13) and lost its warm
        // copy, since only an open connection's launches go through the
        // session helper. So the connection's first program stays, with no
        // window, for as long as the connection: the agent ends it only to
        // save Windows to disk or shut it down. The one a newer connection
        // starts ends the one before, so they never pile up.
        static void KeepConnection()
        {
            string file = Path.Combine(Path.GetDirectoryName(SessionLog), "connection-keeper");
            uint self = (uint)Process.GetCurrentProcess().Id;
            try
            {
                // "pid created", the creation time telling the keeper apart
                // from a later process given the same number.
                string[] old = File.ReadAllText(file).Trim().Split(new[] { ' ' });
                int pid;
                if (old.Length == 2 && Int32.TryParse(old[0], NumberStyles.Integer, CultureInfo.InvariantCulture, out pid)
                    && pid > 0 && (uint)pid != self)
                    EndKeeper((uint)pid, old[1]);
            }
            catch (Exception)
            {
            }
            try
            {
                File.WriteAllText(file, ((int)self).ToString("D", CultureInfo.InvariantCulture) + " "
                    + Created(self).ToString(CultureInfo.InvariantCulture));
            }
            catch (Exception e)
            {
                Log.Write("keeper: " + e.Message);
            }
            Thread.Sleep(Timeout.Infinite);
        }

        // Whether this start ("once", from the agent) hasn't been seen: the
        // last few are kept beside the session's log. A start without one
        // (an older Loomra OS) always runs.
        static bool FirstTime(string once)
        {
            if (string.IsNullOrEmpty(once)) return true;
            string file = Path.Combine(Path.GetDirectoryName(SessionLog), "started-once");
            var seen = new List<string>();
            try
            {
                foreach (var line in File.ReadAllText(file).Split(new[] { '\n' }))
                    if (line.Trim().Length > 0) seen.Add(line.Trim());
            }
            catch (Exception)
            {
            }
            if (seen.Contains(once)) return false;
            seen.Add(once);
            var text = new StringBuilder();
            for (int i = Math.Max(0, seen.Count - 50); i < seen.Count; i++)
                text.Append(seen[i]).Append('\n');
            try
            {
                File.WriteAllText(file, text.ToString());
            }
            catch (Exception e)
            {
                Log.Write("start: " + e.Message);
            }
            return true;
        }

        internal static long Created(uint pid)
        {
            IntPtr h = Native.OpenProcess(Native.PROCESS_QUERY_LIMITED_INFORMATION, false, pid);
            if (h == IntPtr.Zero) return 0;
            try
            {
                long created, exit, kernel, user;
                return Native.GetProcessTimes(h, out created, out exit, out kernel, out user) ? created : 0;
            }
            finally
            {
                Native.CloseHandle(h);
            }
        }

        static void EndKeeper(uint pid, string created)
        {
            IntPtr h = Native.OpenProcess(Native.PROCESS_TERMINATE | Native.PROCESS_QUERY_LIMITED_INFORMATION, false, pid);
            if (h == IntPtr.Zero) return;
            try
            {
                var name = new StringBuilder(1024);
                uint size = (uint)name.Capacity;
                long started, exit, kernel, user;
                // Only that keeper: after a restart of Windows the number can
                // belong to another program, even the session helper.
                if (created != "0" && Native.GetProcessTimes(h, out started, out exit, out kernel, out user)
                    && started.ToString(CultureInfo.InvariantCulture) == created
                    && Native.QueryFullProcessImageName(h, 0, name, ref size)
                    && name.ToString().EndsWith("\\wild-guest.exe", StringComparison.OrdinalIgnoreCase))
                    Native.TerminateProcess(h, 0);
            }
            finally
            {
                Native.CloseHandle(h);
            }
        }

        // When each program was last started, kept beside the session's log:
        // a program started through Remote Desktop's own request (StartOnce,
        // a process of its own) and one started here both leave it, so
        // "running" can say a program started and has already ended.
        static string StartedFile(string path)
        {
            return Path.Combine(Path.GetDirectoryName(SessionLog), "started-" + Key(path));
        }

        // A program's name for its file here: the file name without its
        // extension, or a packaged app's AUMID, with anything a file name
        // can't hold left out.
        static string Key(string path)
        {
            path = path ?? "";
            string id = path.StartsWith(Packages.AppsFolder, StringComparison.OrdinalIgnoreCase) ? path.Substring(Packages.AppsFolder.Length) : null;
            string name = id ?? path.Substring(Math.Max(path.LastIndexOf('\\'), path.LastIndexOf('/')) + 1);
            if (id == null && name.LastIndexOf('.') > 0) name = name.Substring(0, name.LastIndexOf('.'));
            var sb = new StringBuilder();
            foreach (char c in name.ToLowerInvariant())
            {
                sb.Append(char.IsLetterOrDigit(c) || c == '.' || c == '-' || c == '_' ? c : '-');
                if (sb.Length >= 100) break;
            }
            return sb.ToString().Trim(new[] { '.' });
        }

        // "ticks pid": when, and the process it started (0 when unknown).
        static void Started(string path, uint pid)
        {
            try { File.WriteAllText(StartedFile(path), DateTime.UtcNow.Ticks.ToString() + " " + ((long)pid).ToString()); }
            catch (Exception) { }
        }

        static bool StartedSince(string path, DateTime since)
        {
            return StartedPid(path, since) >= 0;
        }

        // The process the last start since a moment began with: 0 when it
        // isn't known, -1 when nothing started since.
        static long StartedPid(string path, DateTime since)
        {
            try
            {
                string[] parts = File.ReadAllText(StartedFile(path)).Trim().Split(new[] { ' ' });
                if (new DateTime(long.Parse(parts[0]), DateTimeKind.Utc) < since) return -1;
                return parts.Length > 1 ? long.Parse(parts[1]) : 0;
            }
            catch (Exception) { return -1; }
        }

        // Every process seen descending from a start, by its file's key: pid
        // and creation time, the first being the start's own (time 0). A
        // program that hands over to another and ends (an installer's first
        // stage relaunching itself as administrator from Temp, a setup.exe
        // starting Update.exe) is still running as far as Loomra OS is
        // concerned, or it said the app closed before it opened while the
        // installer was still coming. Kept between asks, since a middle
        // stage can be gone by the time its child is seen.
        static readonly Dictionary<string, Dictionary<long, long>> families = new Dictionary<string, Dictionary<long, long>>();

        // FILETIME counts from 1601, DateTime ticks from year 1.
        const long FileTimeOrigin = 504911232000000000L;

        static long DescendantsRunning(string path, DateTime since)
        {
            long root = StartedPid(path, since);
            if (root <= 0) return 0;
            uint session = (uint)Process.GetCurrentProcess().SessionId;
            long after = since.Ticks - FileTimeOrigin;
            string key = Key(path);
            lock (families)
            {
                Dictionary<long, long> family;
                if (!families.TryGetValue(key, out family) || !family.ContainsKey(root) || family[root] != 0)
                {
                    family = new Dictionary<long, long>();
                    family[root] = 0;
                    families[key] = family;
                }
                var parents = Snapshot();
                bool grew = true;
                while (grew)
                {
                    grew = false;
                    foreach (var p in parents)
                    {
                        long parentCreated;
                        if (family.ContainsKey(p.Key) || !family.TryGetValue(p.Value, out parentCreated)) continue;
                        uint s;
                        if (!Native.ProcessIdToSessionId((uint)p.Key, out s) || s != session) continue;
                        // A child is younger than the start and than its
                        // parent: an older process holding a number again
                        // isn't one.
                        long created = Created((uint)p.Key);
                        if (created == 0 || created < after || created < parentCreated) continue;
                        family[p.Key] = created;
                        grew = true;
                    }
                }
                long count = 0;
                foreach (var p in parents)
                {
                    long created;
                    if (p.Key != root && family.TryGetValue(p.Key, out created) && Created((uint)p.Key) == created) count++;
                }
                return count;
            }
        }

        // Every process now: pid to parent pid.
        internal static Dictionary<long, long> Snapshot()
        {
            var list = new Dictionary<long, long>();
            IntPtr snap = Native.CreateToolhelp32Snapshot(Native.TH32CS_SNAPPROCESS, 0);
            if (snap == IntPtr.Zero || snap == new IntPtr(-1)) return list;
            try
            {
                var e = new Native.PROCESSENTRY32 { dwSize = Marshal.SizeOf(typeof(Native.PROCESSENTRY32)) };
                for (bool ok = Native.Process32First(snap, ref e); ok; ok = Native.Process32Next(snap, ref e))
                    list[e.th32ProcessID] = e.th32ParentProcessID;
            }
            finally { Native.CloseHandle(snap); }
            return list;
        }

        static uint StartConhost(string conhost, string client, string title, string folder)
        {
            var startup = new Native.STARTUPINFO { cb = Marshal.SizeOf(typeof(Native.STARTUPINFO)), lpTitle = title };
            Native.PROCESS_INFORMATION info;
            if (!Native.CreateProcess(conhost, new StringBuilder(Quote(conhost) + " " + client), IntPtr.Zero, IntPtr.Zero, false, 0,
                IntPtr.Zero, string.IsNullOrEmpty(folder) ? null : folder, ref startup, out info))
            {
                Log.Write("console: conhost didn't start, error " + Marshal.GetLastWin32Error());
                return 0;
            }
            Native.CloseHandle(info.hThread);
            Native.CloseHandle(info.hProcess);
            return (uint)info.dwProcessId;
        }

        // Whether a program started since a moment (milliseconds since 1970,
        // UTC) is still running in this session: by its file name, so a
        // launcher that hands over to the real program of the same name
        // (System32's notepad.exe, an app alias) still counts.
        // An app's main window that Windows keeps hidden while nothing else
        // of the app is on screen (Firefox's real window, 16 Dec 2026, after
        // its first one went): wildos-rdp names it once its launch has
        // waited long enough, and it is shown. Only a window that exists, is
        // hidden, has no owner, belongs to this session and is the named
        // program's, so nothing of Windows' own or another app's appears.
        static Dictionary<string, object> Show(Dictionary<string, object> m)
        {
            var hwnd = new IntPtr(Json.Num(m, "hwnd", 0));
            if (hwnd == IntPtr.Zero || !Native.IsWindow(hwnd)) return Message("show", "shown", false, "why", "gone");
            if (Native.IsWindowVisible(hwnd)) return Message("show", "shown", false, "why", "visible");
            if (Native.GetWindow(hwnd, Native.GW_OWNER) != IntPtr.Zero) return Message("show", "shown", false, "why", "owned");
            uint pid;
            Native.GetWindowThreadProcessId(hwnd, out pid);
            uint session;
            if (!Native.ProcessIdToSessionId(pid, out session) || (int)session != Process.GetCurrentProcess().SessionId)
                return Message("show", "shown", false, "why", "session");
            string image = Windows.ImagePath(pid) ?? "";
            string want = Json.Str(m, "program") ?? "";
            string stem = "", wantStem = "";
            try
            {
                stem = Path.GetFileNameWithoutExtension(image);
                wantStem = Path.GetFileNameWithoutExtension(want);
            }
            catch (ArgumentException) { }
            if (wantStem.Length == 0 || !string.Equals(stem, wantStem, StringComparison.OrdinalIgnoreCase))
                return Message("show", "shown", false, "why", "program");
            Native.ShowWindow(hwnd, Native.SW_SHOW);
            Log.Write("show: " + stem + ": a hidden window shown, " + hwnd.ToInt64().ToString(CultureInfo.InvariantCulture));
            return Message("show", "shown", Native.IsWindowVisible(hwnd));
        }

        // A window of the app being opened that Windows has on screen but
        // that never reached Loomra OS (#253: Affinity, listed 38 s in, never
        // shown): asked for by Windows mode a few seconds after it was
        // listed. Whatever could keep RemoteApp from showing it is undone:
        // cloaked, hidden, minimised, or off every monitor (a position kept
        // from another screen layout). Its frame is then refreshed, which
        // makes RemoteApp send the window again, and it is brought to the
        // front. Only a window of this session whose program, or a program
        // that started it, is the one opened.
        static Dictionary<string, object> Surface(Dictionary<string, object> m)
        {
            var hwnd = new IntPtr(Json.Num(m, "hwnd", 0));
            if (hwnd == IntPtr.Zero || !Native.IsWindow(hwnd)) return Message("show", "shown", false, "why", "gone");
            uint pid;
            Native.GetWindowThreadProcessId(hwnd, out pid);
            uint session;
            if (!Native.ProcessIdToSessionId(pid, out session) || (int)session != Process.GetCurrentProcess().SessionId)
                return Message("show", "shown", false, "why", "session");
            if (!OfProgram(pid, Json.Str(m, "program") ?? "")) return Message("show", "shown", false, "why", "program");

            var before = Windows.Describe(hwnd, false);
            var done = new List<object>();
            int cloaked = 0;
            try { Native.DwmGetWindowAttribute(hwnd, Native.DWMWA_CLOAKED, out cloaked, 4); } catch (DllNotFoundException) { }
            if (cloaked != 0)
            {
                // Windows only lets a window's own program uncloak it; the
                // refusal is recorded.
                int off = 0;
                done.Add(Native.DwmSetWindowAttribute(hwnd, Native.DWMWA_CLOAK, ref off, 4) == 0 ? "uncloaked" : "uncloak refused");
            }
            if (!Native.IsWindowVisible(hwnd))
            {
                Native.ShowWindow(hwnd, Native.SW_SHOW);
                done.Add("shown");
            }
            if (Native.IsIconic(hwnd))
            {
                Native.ShowWindow(hwnd, Native.SW_RESTORE);
                done.Add("restored");
            }
            Native.RECT rect, area;
            if (Native.GetWindowRect(hwnd, out rect) && Native.MonitorFromRect(ref rect, Native.MONITOR_DEFAULTTONULL) == IntPtr.Zero
                && Native.SystemParametersInfo(Native.SPI_GETWORKAREA, 0, out area, 0))
            {
                // Onto the primary monitor's work area, as large as fits.
                int width = Math.Min(rect.Right - rect.Left, area.Right - area.Left);
                int height = Math.Min(rect.Bottom - rect.Top, area.Bottom - area.Top);
                int x = area.Left + (area.Right - area.Left - width) / 2;
                int y = area.Top + (area.Bottom - area.Top - height) / 2;
                done.Add(Native.SetWindowPos(hwnd, IntPtr.Zero, x, y, width, height, Native.SWP_NOZORDER | Native.SWP_NOACTIVATE)
                    ? "moved onto the screen" : "move refused");
            }
            Native.SetWindowPos(hwnd, IntPtr.Zero, 0, 0, 0, 0,
                Native.SWP_NOMOVE | Native.SWP_NOSIZE | Native.SWP_NOZORDER | Native.SWP_NOACTIVATE | Native.SWP_FRAMECHANGED);
            done.Add("frame refreshed");
            Native.BringWindowToTop(hwnd);
            done.Add(Native.SetForegroundWindow(hwnd) ? "activated" : "activation refused");
            string said = "";
            foreach (object d in done) said = said.Length == 0 ? (string)d : said + ", " + (string)d;
            string which = Path.GetFileName(Windows.ImagePath(pid) ?? "") + ", " + hwnd.ToInt64().ToString(CultureInfo.InvariantCulture);
            Log.Write("surface: " + which + ": " + said);
            return Message("show", "shown", Native.IsWindowVisible(hwnd), "done", done, "before", before, "after", Windows.Describe(hwnd, false));
        }

        // Whether a process is the named program or was started by it (a
        // launcher handing over to the real program, up to eight levels).
        static bool OfProgram(uint pid, string program)
        {
            string want = "";
            try { want = Path.GetFileNameWithoutExtension(program); }
            catch (ArgumentException) { }
            if (want.Length == 0) return false;
            var parents = Snapshot();
            long at = pid;
            for (int depth = 0; depth < 8 && at > 0; depth++)
            {
                string stem = "";
                try { stem = Path.GetFileNameWithoutExtension(Windows.ImagePath((uint)at) ?? ""); }
                catch (ArgumentException) { }
                if (string.Equals(stem, want, StringComparison.OrdinalIgnoreCase)) return true;
                long parent;
                if (!parents.TryGetValue(at, out parent) || parent == at) break;
                at = parent;
            }
            return false;
        }

        static Dictionary<string, object> Running(Dictionary<string, object> m)
        {
            string path = Json.Str(m, "path") ?? "";
            string stem = "";
            try { stem = Path.GetFileNameWithoutExtension(path); }
            catch (ArgumentException) { }
            long ms = Math.Max(0, Math.Min(Json.Num(m, "since", 0), MaxUnixMs));
            DateTime since = new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Utc).AddMilliseconds(ms).AddSeconds(-2);
            int session = Process.GetCurrentProcess().SessionId;
            long count = 0;
            string app = path.StartsWith(Packages.AppsFolder, StringComparison.OrdinalIgnoreCase) ? Packages.AumidFor(path) : null;
            if (app != null)
            {
                count = Packages.Running(app, since);
            }
            else if (stem.Length > 0)
            {
                foreach (var p in Process.GetProcessesByName(stem))
                {
                    try
                    {
                        if (p.SessionId == session && p.StartTime.ToUniversalTime() >= since) count++;
                    }
                    catch (Exception) { }
                }
                if (count == 0)
                {
                    try { count = DescendantsRunning(path, since); }
                    catch (Exception e) { Log.Write("running: " + e.Message); }
                }
            }
            return Message("running", "running", count > 0, "count", count, "started", StartedSince(Json.Str(m, "path"), since));
        }

        static Dictionary<string, object> Launch(Dictionary<string, object> m, bool waited = false)
        {
            string path = Json.Str(m, "path");
            if (string.IsNullOrEmpty(path)) return Message("error", "error", "no program given");
            if (!waited) WaitForDrive(m);
            var args = new StringBuilder();
            var list = Json.List(m, "args");
            if (list != null)
            {
                foreach (object a in list)
                {
                    if (args.Length > 0) args.Append(' ');
                    args.Append(Quote(a as string ?? ""));
                }
            }
            string raw = Json.Str(m, "arguments");
            if (!string.IsNullOrEmpty(raw)) args.Insert(0, raw + (args.Length > 0 ? " " : ""));

            string app = Packages.AumidFor(path);
            if (app != null)
            {
                try
                {
                    uint pid = Packages.Activate(app, args.ToString());
                    Started(path, 0);
                    return Message("launched", "pid", (long)pid, "warm", false);
                }
                catch (Exception e)
                {
                    return Message("error", "error", e.Message, "code", (long)Marshal.GetHRForException(e));
                }
            }
            // ShellExecute takes far more than programs: \\server\share
            // paths, which Windows fetches and signs in to with the account's
            // credentials, URLs and every protocol handler (search-ms:,
            // ms-msdt: and the like). A launch names a program on one of
            // the session's drives, Z: included, or a bare program name.
            string program = Paths.Local(path);
            if (program == null && !Paths.BareName(path))
                return Message("error", "error", "not a program Windows mode starts");
            string cwd = Json.Str(m, "cwd");
            if (cwd != null && (cwd = Paths.Local(cwd)) == null) return Message("error", "error", "not a folder Windows mode starts programs in");
            string target = program ?? Consoles.Resolve(path);
            string[] conhost = target == null ? null : Consoles.ThroughConhost(target, args.ToString());
            if (conhost != null)
            {
                // A bare name ("cmd") opens where Run would open it, in the
                // account's own folder.
                string folder = cwd ?? (program == null
                    ? Environment.GetFolderPath(Environment.SpecialFolder.UserProfile)
                    : Path.GetDirectoryName(program));
                uint pid = StartConhost(conhost[0], conhost[1], target, folder);
                if (pid != 0)
                {
                    Started(path, pid);
                    return Message("launched", "pid", (long)pid, "warm", false);
                }
            }
            string folderToRun = cwd ?? (program == null ? "" : Path.GetDirectoryName(program) ?? "");
            string argsToRun = args.ToString();
            // A program that runs as administrator can't see the shared
            // drive's letter (see Elevation), so it is given the drive by its
            // share name: an installer that asks for the rights itself, or
            // that Windows may take for one, finds its own file again, and
            // one that needs them but doesn't ask gets Windows' prompt.
            bool installer = program != null && Elevation.LooksLikeInstaller(program);
            if (installer || (program != null && Elevation.MayElevate(program)))
            {
                string drive = SharedDrive();
                program = Elevation.ByShare(program, drive);
                folderToRun = Elevation.ByShare(folderToRun, drive);
                argsToRun = Elevation.CommandLineByShare(argsToRun, drive);
            }
            var start = new ProcessStartInfo(program ?? path, argsToRun)
            {
                UseShellExecute = true,
                WorkingDirectory = folderToRun,
            };
            if (installer) start.Verb = "runas";
            try
            {
                var p = Process.Start(start);
                Started(path, p == null ? 0 : (uint)p.Id);
                return Message("launched", "pid", p == null ? 0L : (long)p.Id, "warm", false);
            }
            catch (Win32Exception e)
            {
                return Message("error", "error", e.Message, "code", (long)e.NativeErrorCode);
            }
        }

        // The quoting CommandLineToArgvW undoes, so each argument reaches
        // the program as one, spaces and all.
        public static string Quote(string arg)
        {
            if (arg.Length > 0 && arg.IndexOfAny(new[] { ' ', '\t', '"' }) < 0) return arg;
            var sb = new StringBuilder("\"");
            int slashes = 0;
            foreach (char c in arg)
            {
                if (c == '\\') { slashes++; continue; }
                if (c == '"') sb.Append('\\', slashes * 2 + 1).Append('"');
                else sb.Append('\\', slashes).Append(c);
                slashes = 0;
            }
            sb.Append('\\', slashes * 2).Append('"');
            return sb.ToString();
        }
    }
}
