using System;
using System.IO;
using System.Text;
using Microsoft.Win32;

namespace WildOS.Guest
{
    // Console programs (cmd, PowerShell, a .bat file, a command-line tool)
    // start through conhost.exe, Windows' own console window, whatever the
    // account's default terminal is. Windows 11 otherwise hands every new
    // console to Windows Terminal (the "Default terminal application"
    // setting, HKCU\Console\%%Startup), and inside a RemoteApp session that
    // handover can leave the program with no window at all; when it works,
    // the window is Windows Terminal's, so Loomra OS can't tell it belongs to
    // the program it started. conhost started with a command line hosts the
    // program itself and never hands it over.
    static class Consoles
    {
        const ushort SubsystemConsole = 3;

        // What to run instead of program: conhost and the command line it
        // takes, or null to start program as before.
        public static string[] ThroughConhost(string program, string arguments)
        {
            string conhost = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "conhost.exe");
            if (!File.Exists(conhost)) return null;
            string ext = (Path.GetExtension(program) ?? "").ToLowerInvariant();
            string client;
            if (ext == ".bat" || ext == ".cmd")
            {
                // conhost splits the command line it is given and quotes each
                // part again, so Explorer's cmd /c ""file" args" loses its
                // outer pair and cmd then drops the file's own quotes. After
                // "call" cmd keeps every quote as it is.
                string cmd = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "cmd.exe");
                client = SessionHelper.Quote(cmd) + " /c call " + SessionHelper.Quote(program) + (arguments.Length > 0 ? " " + arguments : "");
            }
            else if ((ext == ".exe" || ext == ".com") && IsConsole(program) && !WantsAdmin(program))
            {
                client = SessionHelper.Quote(program) + (arguments.Length > 0 ? " " + arguments : "");
            }
            else
            {
                return null;
            }
            return new[] { conhost, client };
        }

        // The full path Windows would start for a bare name ("cmd",
        // "powershell.exe"), from the session's PATH, or null.
        public static string Resolve(string name)
        {
            var found = new StringBuilder(1024);
            IntPtr filePart;
            uint length = Native.SearchPath(null, name, ".exe", (uint)found.Capacity, found, out filePart);
            if (length == 0 || length >= found.Capacity) return null;
            return Paths.Local(found.ToString());
        }

        // The subsystem in the program's PE header: 3 is a console program.
        static bool IsConsole(string program)
        {
            try
            {
                using (var f = File.OpenRead(program))
                {
                    var header = new byte[0x40];
                    if (f.Read(header, 0, header.Length) != header.Length || header[0] != 'M' || header[1] != 'Z') return false;
                    int pe = header[0x3C] | header[0x3D] << 8 | header[0x3E] << 16 | header[0x3F] << 24;
                    // The signature, the 20-byte file header, then the
                    // optional header, whose subsystem is at 68 in both the
                    // 32-bit and the 64-bit layout.
                    if (pe <= 0 || pe > 0x10000000) return false;
                    f.Position = pe;
                    var nt = new byte[4 + 20 + 70];
                    if (f.Read(nt, 0, nt.Length) != nt.Length || nt[0] != 'P' || nt[1] != 'E' || nt[2] != 0 || nt[3] != 0) return false;
                    return BitConverter.ToUInt16(nt, 4 + 20 + 68) == SubsystemConsole;
                }
            }
            catch (Exception)
            {
                return false;
            }
        }

        // A program that asks to run as administrator can't be started by
        // conhost, which has no way to ask for it, so it starts as before.
        internal static bool WantsAdmin(string program)
        {
            foreach (var root in new[] { Registry.CurrentUser, Registry.LocalMachine })
            {
                try
                {
                    using (var k = root.OpenSubKey(@"Software\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers"))
                    {
                        var layers = k == null ? null : k.GetValue(program) as string;
                        if (layers != null && layers.IndexOf("RUNASADMIN", StringComparison.OrdinalIgnoreCase) >= 0) return true;
                    }
                }
                catch (Exception) { }
            }
            string manifest = Manifest(program);
            return manifest != null &&
                (manifest.IndexOf("requireAdministrator", StringComparison.OrdinalIgnoreCase) >= 0 ||
                 manifest.IndexOf("highestAvailable", StringComparison.OrdinalIgnoreCase) >= 0);
        }

        static readonly IntPtr RT_MANIFEST = new IntPtr(24);

        internal static string Manifest(string program)
        {
            IntPtr module = Native.LoadLibraryEx(program, IntPtr.Zero, Native.LOAD_LIBRARY_AS_DATAFILE | Native.LOAD_LIBRARY_AS_IMAGE_RESOURCE);
            if (module == IntPtr.Zero) return null;
            try
            {
                // 1 is a program's own manifest; 2 is a DLL's, which a few
                // programs carry instead.
                foreach (int id in new[] { 1, 2 })
                {
                    IntPtr res = Native.FindResource(module, new IntPtr(id), RT_MANIFEST);
                    if (res == IntPtr.Zero) continue;
                    uint size = Native.SizeofResource(module, res);
                    IntPtr data = Native.LockResource(Native.LoadResource(module, res));
                    if (data == IntPtr.Zero || size == 0 || size > 1 << 20) continue;
                    var bytes = new byte[size];
                    System.Runtime.InteropServices.Marshal.Copy(data, bytes, 0, (int)size);
                    return Encoding.UTF8.GetString(bytes);
                }
                return null;
            }
            finally
            {
                Native.FreeLibrary(module);
            }
        }
    }
}
