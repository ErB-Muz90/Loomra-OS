using System;
using Microsoft.Win32;

namespace WildOS.Guest
{
    // Windows keeps a recycle bin inside each known folder that points
    // somewhere other than C:, and on the shared folders that bin is a
    // $RECYCLE.BIN on the Remote Desktop drive, which Windows can't keep as
    // it wants. At every sign-in it said "The Recycle Bin on
    // \\tsclient\wildos\Desktop is corrupted", and while that question was
    // up Store apps such as Calculator didn't open (issue 233). Deleting
    // there now deletes for good, after Windows' own "permanently delete?"
    // question, as on a network drive. Loomra OS moves whatever an old bin
    // held to its own Trash (paths.recycle_bin_to_trash).
    static class RecycleBin
    {
        // Each known folder's id, as the BitBucket\KnownFolder keys name it,
        // then its value in User Shell Folders. The second id of each pair
        // is the other name Windows gives the same folder.
        static readonly string[] Folders =
        {
            "{B4BFCC3A-DB2C-424C-B029-7FE99A87C641}", "Desktop",
            "{754AC886-DF64-4CBA-86B5-F7FBF4FBCEF5}", "Desktop",
            "{FDD39AD0-238F-46AF-ADB4-6C85480369C7}", "Personal",
            "{F42EE2D3-909F-4907-8871-4C22FC0BF756}", "Personal",
            "{374DE290-123F-4565-9164-39C4925E467B}", "{374DE290-123F-4565-9164-39C4925E467B}",
            "{7D83EE9B-2244-4E70-B1F5-5393042AF1E4}", "{374DE290-123F-4565-9164-39C4925E467B}",
            "{33E28130-4E1E-4676-835A-98395C3BC3BB}", "My Pictures",
            "{0DDD015D-B06C-45D5-8C4C-F59713854639}", "My Pictures",
        };

        public static void OffForShare(string drive)
        {
            const string explorer = @"Software\Microsoft\Windows\CurrentVersion\Explorer\";
            int changed = 0;
            try
            {
                using (RegistryKey usf = Registry.CurrentUser.OpenSubKey(explorer + "User Shell Folders"))
                using (RegistryKey known = Registry.CurrentUser.CreateSubKey(explorer + @"BitBucket\KnownFolder"))
                {
                    if (usf == null) return;
                    for (int i = 0; i < Folders.Length; i += 2)
                    {
                        string id = Folders[i];
                        if (!OnShare(usf.GetValue(Folders[i + 1]) as string, drive)) continue;
                        // The other id only where Windows made a key for it.
                        if (i % 4 != 0)
                        {
                            using (RegistryKey there = known.OpenSubKey(id))
                            {
                                if (there == null) continue;
                            }
                        }
                        using (RegistryKey k = known.CreateSubKey(id))
                        {
                            object value = k.GetValue("NukeOnDelete");
                            if (value is int && (int)value == 1) continue;
                            k.SetValue("NukeOnDelete", 1, RegistryValueKind.DWord);
                            changed++;
                        }
                    }
                }
            }
            catch (Exception e)
            {
                Log.Write("recycle bin: " + e.Message);
                return;
            }
            if (changed > 0) Log.Write("recycle bin: off for the shared folders");
        }

        static bool OnShare(string path, string drive)
        {
            if (string.IsNullOrEmpty(path)) return false;
            return path.StartsWith(Elevation.Share + "\\", StringComparison.OrdinalIgnoreCase)
                || path.StartsWith(drive + "\\", StringComparison.OrdinalIgnoreCase);
        }
    }
}
