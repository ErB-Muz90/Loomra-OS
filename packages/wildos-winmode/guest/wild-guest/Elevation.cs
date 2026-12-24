using System;
using System.IO;
using System.Text;
using Microsoft.Win32;

namespace WildOS.Guest
{
    // A program run as administrator gets a sign-in token of its own, and
    // Windows keeps drive letters per token: Z:, mapped in the account's
    // everyday token, isn't there for it. An installer started from
    // Z:\Downloads then said its own file didn't exist, and one that asked
    // where the Desktop is (ShareX's "userdesktop") got Z:\Desktop and
    // stopped. \\tsclient\wildos, the same folders by their Remote Desktop
    // name, is there for every program in the session, elevated or not.
    static class Elevation
    {
        public const string Share = @"\\tsclient\wildos";

        // A path on the shared drive by its share name; any other path as
        // it is.
        public static string ByShare(string path, string drive)
        {
            if (string.IsNullOrEmpty(path)) return path;
            string prefix = drive + "\\";
            if (path.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)) return Share + "\\" + path.Substring(prefix.Length);
            if (string.Equals(path, drive, StringComparison.OrdinalIgnoreCase)) return Share;
            return path;
        }

        // The same for every path that starts an argument in a command line:
        // at its start, after a space or a quote, or after = as in
        // /DIR=Z:\Apps.
        public static string CommandLineByShare(string line, string drive)
        {
            if (string.IsNullOrEmpty(line)) return line;
            string prefix = drive + "\\";
            var sb = new StringBuilder();
            int from = 0;
            while (true)
            {
                int at = line.Substring(from).IndexOf(prefix, StringComparison.OrdinalIgnoreCase);
                if (at < 0) break;
                at += from;
                bool starts = at == 0 || line[at - 1] == ' ' || line[at - 1] == '\t' || line[at - 1] == '"' || line[at - 1] == '=';
                sb.Append(line.Substring(from, at - from));
                sb.Append(starts ? Share + "\\" : line.Substring(at, prefix.Length));
                from = at + prefix.Length;
            }
            sb.Append(line.Substring(from));
            return sb.ToString();
        }

        // An installer that needs administrator rights but doesn't ask for
        // them itself (FL Studio's NSIS setup said "requires admin
        // privileges, aborting!"): one by its name, or one made with NSIS,
        // Inno Setup or InstallShield, which their manifests name. These
        // start with Windows' own administrator prompt, as a double-click
        // on most setups would show. A .msi needs nothing: Windows
        // Installer asks by itself.
        public static bool LooksLikeInstaller(string program)
        {
            if (string.IsNullOrEmpty(program) || !program.EndsWith(".exe", StringComparison.OrdinalIgnoreCase)) return false;
            string name = Path.GetFileNameWithoutExtension(program).ToLowerInvariant();
            if (name.IndexOf("uninst", StringComparison.Ordinal) >= 0) return false;
            if (name.IndexOf("setup", StringComparison.Ordinal) >= 0 || name.IndexOf("install", StringComparison.Ordinal) >= 0) return true;
            string manifest = Consoles.Manifest(program);
            if (manifest == null) return false;
            foreach (string maker in new[] { "Nullsoft.NSIS", "JR.Inno.Setup", "InstallShield" })
            {
                if (manifest.IndexOf(maker, StringComparison.OrdinalIgnoreCase) >= 0) return true;
            }
            return false;
        }

        // Whether Windows may start the program as administrator: it asks
        // for that in its manifest or compatibility settings, or Windows may
        // take it for an installer by itself. Windows looks for installers
        // among 32-bit programs whose manifest doesn't say how they run, by
        // their name, version details, text and bytes, in ways it doesn't
        // fully publish, so every such program counts. GoldWave's older
        // installer (goldwave512.exe) has no name or version details to go
        // by: started from Z: it got Windows' prompt, then "The system
        // cannot find the path specified".
        public static bool MayElevate(string program)
        {
            if (string.IsNullOrEmpty(program)) return false;
            if (Consoles.WantsAdmin(program)) return true;
            if (!program.EndsWith(".exe", StringComparison.OrdinalIgnoreCase)) return false;
            string manifest = Consoles.Manifest(program);
            if (manifest != null && manifest.IndexOf("requestedExecutionLevel", StringComparison.OrdinalIgnoreCase) >= 0) return false;
            return Is32Bit(program);
        }

        const ushort MachineI386 = 0x14c;

        static bool Is32Bit(string program)
        {
            try
            {
                using (var f = File.OpenRead(program))
                {
                    var header = new byte[0x40];
                    if (f.Read(header, 0, header.Length) != header.Length || header[0] != 'M' || header[1] != 'Z') return false;
                    int pe = header[0x3C] | header[0x3D] << 8 | header[0x3E] << 16 | header[0x3F] << 24;
                    if (pe <= 0 || pe > 0x10000000) return false;
                    f.Position = pe;
                    var nt = new byte[6];
                    if (f.Read(nt, 0, nt.Length) != nt.Length || nt[0] != 'P' || nt[1] != 'E' || nt[2] != 0 || nt[3] != 0) return false;
                    return BitConverter.ToUInt16(nt, 4) == MachineI386;
                }
            }
            catch (Exception)
            {
                return false;
            }
        }

        // The account's Desktop, Documents, Downloads and Pictures, which
        // setup pointed at the shared drive, point at its share name
        // instead, so an installer run as administrator finds them too.
        // Only values on the shared drive change; a PC's own Windows keeps
        // its folders where they are.
        static readonly string[] Folders =
        {
            "Desktop", "{754AC886-DF64-4CBA-86B5-F7FBF4FBCEF5}",
            "Personal", "{F42EE2D3-909F-4907-8871-4C22FC0BF756}",
            "{374DE290-123F-4565-9164-39C4925E467B}", "{7D83EE9B-2244-4E70-B1F5-5393042AF1E4}",
            "My Pictures", "{0DDD015D-B06C-45D5-8C4C-F59713854639}",
        };

        public static void FoldersByShare(string drive)
        {
            const string explorer = @"Software\Microsoft\Windows\CurrentVersion\Explorer\";
            int moved = 0;
            foreach (string keyName in new[] { "User Shell Folders", "Shell Folders" })
            {
                try
                {
                    using (RegistryKey key = Registry.CurrentUser.CreateSubKey(explorer + keyName))
                    {
                        foreach (string value in Folders)
                        {
                            var current = key.GetValue(value) as string;
                            string next = ByShare(current, drive);
                            if (current == null || next == current) continue;
                            // User Shell Folders holds expandable paths;
                            // Shell Folders is Windows' plain copy of them.
                            key.SetValue(value, next, keyName == "Shell Folders" ? RegistryValueKind.String : RegistryValueKind.ExpandString);
                            moved++;
                        }
                    }
                }
                catch (Exception e)
                {
                    Log.Write("folders: " + e.Message);
                }
            }
            if (moved > 0) Log.Write("folders: Desktop, Documents, Downloads and Pictures point at " + Share);
            TrustShare();
        }

        // Windows takes a network share it doesn't know for the internet,
        // so every program started from Z: first got "Open File - Security
        // Warning". The shared folders are the user's own Loomra OS files:
        // listed as Local intranet, they open like files on C:.
        static void TrustShare()
        {
            try
            {
                using (RegistryKey key = Registry.CurrentUser.CreateSubKey(@"Software\Microsoft\Windows\CurrentVersion\Internet Settings\ZoneMap\Domains\tsclient"))
                {
                    object value = key.GetValue("file");
                    if (value is int && (int)value == 1) return;
                    key.SetValue("file", 1, RegistryValueKind.DWord);
                    Log.Write("folders: " + Share + " is a trusted local place");
                }
            }
            catch (Exception e)
            {
                Log.Write("folders: couldn't trust " + Share + ": " + e.Message);
            }
        }
    }
}
