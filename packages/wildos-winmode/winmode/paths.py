"""Host paths and the paths Windows sees for them (brief 5.7).

Windows sees one drive with each shared folder at <drive>:\\<Name>, so
/home/alex/Documents/Budget.xlsx is Z:\\Documents\\Budget.xlsx.
"""

import datetime
import ntpath
import os
import pwd
import re
import shutil
import urllib.parse

XDG_KEYS = {"Documents": "XDG_DOCUMENTS_DIR", "Downloads": "XDG_DOWNLOAD_DIR",
            "Pictures": "XDG_PICTURES_DIR", "Desktop": "XDG_DESKTOP_DIR",
            "Music": "XDG_MUSIC_DIR", "Videos": "XDG_VIDEOS_DIR"}


def user_dirs(home=None, config_home=None):
    if home is None:
        home = os.path.expanduser("~")
        config_home = config_home or os.environ.get("XDG_CONFIG_HOME")
    path = os.path.join(config_home or os.path.join(home, ".config"), "user-dirs.dirs")
    found = {}
    try:
        with open(path, encoding="utf-8") as f:
            for line in f:
                key, sep, value = line.strip().partition("=")
                if sep and key.startswith("XDG_"):
                    found[key] = value.strip('"').replace("$HOME", home)
    except OSError:
        pass
    return {name: found.get(key, os.path.join(home, name)) for name, key in XDG_KEYS.items()}


# The shared-folder entry for every drive plugged into this PC: the folder
# Files mounts them in, so a drive is there in Windows whenever it is
# plugged in here.
DRIVES = "Drives"


def media_folder(user=None):
    try:
        user = user or pwd.getpwuid(os.getuid()).pw_name
    except KeyError:
        user = os.environ.get("USER", "")
    return os.path.join("/media", user)


def windows_name(path):
    """A folder's name as Windows can show it: no characters Windows
    refuses, no trailing dots or spaces."""
    name = re.sub(r'[\\/:*?"<>|]', "", os.path.basename(os.path.normpath(path))).rstrip(". ")
    return name or "Folder"


def folder_map(folders, share_root, home=None, config_home=None, media=None):
    """Each shared folder's place on this PC: the person's own folders by
    name (Documents...), every plugged-in drive (DRIVES), or any folder by
    its full path, shown in Windows by its own name. A share root inside
    the home folder (a test rig) holds the named folders themselves."""
    home = home or os.path.expanduser("~")
    test_rig = share_root and os.path.realpath(share_root).startswith(os.path.realpath(home) + os.sep)
    dirs = user_dirs(home, config_home)
    out = {}
    for entry in folders:
        if entry == DRIVES:
            name, target = DRIVES, media or media_folder()
        elif entry.startswith("/"):
            name, target = windows_name(entry), entry
        else:
            name, target = entry, (os.path.join(share_root, entry) if test_rig else dirs.get(entry, os.path.join(home, entry)))
        taken = {k.lower() for k in out}
        base, n = name, 2
        while name.lower() in taken:
            name = f"{base} ({n})"
            n += 1
        out[name] = target
    return out


def to_guest(host_path, mapping, drive="Z"):
    """The Windows path for a file in a shared folder, or None."""
    path = os.path.realpath(host_path)
    for name, root in mapping.items():
        root = os.path.realpath(root)
        if path == root or path.startswith(root + os.sep):
            rest = path[len(root):].replace("/", "\\")
            return f"{drive}:\\{name}{rest}"
    return None


def copy_into(host_path, folder):
    """Copies a file into a shared folder under a name that is free there,
    and returns the copy's path."""
    os.makedirs(folder, exist_ok=True)
    base = os.path.basename(host_path)
    stem, ext = os.path.splitext(base)
    target = os.path.join(folder, base)
    n = 2
    while os.path.exists(target):
        target = os.path.join(folder, f"{stem} ({n}){ext}")
        n += 1
    shutil.copy2(host_path, target)
    return target


def used_bytes(path):
    """What a file really takes on disk (Windows' disk image is sparse), or 0
    when it isn't there."""
    try:
        return os.stat(path).st_blocks * 512
    except OSError:
        return 0


def drive_folder(folders, data_dir, home=None, config_home=None):
    """The folder FreeRDP shares into Windows as the "wildos" redirected
    drive (Z: in Windows): one link per shared folder to the folder itself, kept in step
    with user-dirs.dirs. Shared by the user's own RemoteApp connection, so
    Windows reaches exactly what the user can, with no mounts and nothing
    running as root."""
    root = os.path.join(data_dir, "drive")
    os.makedirs(root, mode=0o700, exist_ok=True)
    mapping = folder_map(folders, None, home, config_home)
    for name in os.listdir(root):
        if name not in mapping and os.path.islink(os.path.join(root, name)):
            os.unlink(os.path.join(root, name))
    for name, target in mapping.items():
        if not target.startswith("/media/"):
            hide_windows_clutter(target)
        if name in REDIRECTED and name in folders:
            try:
                recycle_bin_to_trash(target, name, home)
            except OSError:
                # Never in the way of the app being opened; tried again
                # with the next one.
                pass
        link = os.path.join(root, name)
        if os.path.islink(link) and os.readlink(link) == target:
            continue
        if os.path.lexists(link):
            os.unlink(link)
        os.symlink(target, link)
    return root


# What Windows keeps in folders it can see (its recycle bin on a redirected
# Desktop, folder settings, thumbnail caches). Windows hides them from its
# own users; .hidden does the same in Files and on the desktop.
WINDOWS_CLUTTER = ("$RECYCLE.BIN", "desktop.ini", "Thumbs.db")


# The shared folders Windows mode makes Windows' own known folders
# (guest/setup.ps1), so Windows kept a recycle bin in them.
REDIRECTED = ("Desktop", "Documents", "Downloads", "Pictures")


def recycle_bin_to_trash(folder, name, home=None):
    """Moves what Windows' recycle bin in a shared folder held to Loomra OS's
    Trash, each file under its own name and with where it was deleted from,
    so Restore puts it back. Windows called that bin corrupted at every
    sign-in (issue 233) and no longer keeps one there; one left from before
    is gone the next time an app opens. Returns how many went to Trash."""
    bin_dir = os.path.join(folder, "$RECYCLE.BIN")
    if os.path.islink(bin_dir) or not os.path.isdir(bin_dir):
        return 0
    home = home or os.path.expanduser("~")
    data_home = os.environ.get("XDG_DATA_HOME") or os.path.join(home, ".local", "share")
    trash = os.path.join(data_home, "Trash")
    try:
        os.makedirs(os.path.join(trash, "files"), mode=0o700, exist_ok=True)
        os.makedirs(os.path.join(trash, "info"), mode=0o700, exist_ok=True)
    except OSError:
        return 0
    moved = 0
    for here, dirs, files in os.walk(bin_dir, topdown=True):
        entries = dirs + files
        # A deleted folder is one $R entry: trashed whole, not walked into.
        dirs[:] = [d for d in dirs if not d.upper().startswith("$R")]
        for entry in entries:
            upper = entry.upper()
            path = os.path.join(here, entry)
            if upper.startswith("$I") or upper == "DESKTOP.INI" or (os.path.isdir(path) and not upper.startswith("$R")):
                continue
            info = read_recycle_info(os.path.join(here, "$I" + entry[2:])) if upper.startswith("$R") else None
            original, when = info if info else (None, None)
            target = original_path(folder, name, original) if original else os.path.join(folder, entry)
            if trash_item(path, target, when, trash):
                moved += 1
    # Anything still there (a file Trash refused) keeps the bin.
    for here, dirs, files in os.walk(bin_dir, topdown=False):
        for entry in files:
            upper = entry.upper()
            if upper == "DESKTOP.INI" or (upper.startswith("$I") and not os.path.lexists(os.path.join(here, "$R" + entry[2:]))):
                try:
                    os.unlink(os.path.join(here, entry))
                except OSError:
                    pass
        try:
            os.rmdir(here)
        except OSError:
            pass
    return moved


def read_recycle_info(path):
    """Where a file in Windows' recycle bin was deleted from and when, from
    its $I file (version 1, Windows Vista to 8; version 2, Windows 10 on),
    or None."""
    try:
        with open(path, "rb") as f:
            data = f.read(4096)
        version = int.from_bytes(data[0:8], "little")
        filetime = int.from_bytes(data[16:24], "little")
        if version == 1:
            raw = data[24:24 + 520]
        elif version == 2:
            raw = data[28:28 + 2 * int.from_bytes(data[24:28], "little")]
        else:
            return None
        original = raw.decode("utf-16-le", errors="replace").split("\0", 1)[0]
        when = datetime.datetime.fromtimestamp((filetime - 116444736000000000) / 10_000_000)
    except (OSError, ValueError, OverflowError):
        return None
    return (original, when) if original else None


def original_path(folder, name, windows_path):
    r"""A deleted file's place in the shared folder, from the Windows path
    it had there (\\tsclient\wildos\Desktop\a.txt or Z:\Desktop\a.txt).
    Anything else, or a path that would lead out of the folder, puts it at
    the folder's top under its own name."""
    m = re.match(r"^(?:\\\\tsclient\\wildos|[A-Za-z]:)\\" + re.escape(name) + r"\\(.+)$", windows_path, re.I)
    parts = [p for p in m.group(1).split("\\") if p] if m else []
    if not parts or any(p in (".", "..") or "/" in p for p in parts):
        base = ntpath.basename(windows_path).replace("/", "") or "file"
        parts = [base if base not in (".", "..") else "file"]
    return os.path.join(folder, *parts)


def trash_item(path, original, when, trash):
    """Moves one file or folder into the home Trash as if deleted from
    original (the freedesktop.org Trash layout Files reads). The record is
    written first, as the layout asks, and taken back if the move fails."""
    base = os.path.basename(original)
    stem, ext = os.path.splitext(base)
    n = 1
    while True:
        name = base if n == 1 else f"{stem}.{n}{ext}"
        info = os.path.join(trash, "info", name + ".trashinfo")
        try:
            fd = os.open(info, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        except FileExistsError:
            n += 1
            continue
        except OSError:
            return False
        if os.path.lexists(os.path.join(trash, "files", name)):
            os.close(fd)
            os.unlink(info)
            n += 1
            continue
        break
    stamp = (when or datetime.datetime.now()).strftime("%Y-%m-%dT%H:%M:%S")
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        f.write(f"[Trash Info]\nPath={urllib.parse.quote(original)}\nDeletionDate={stamp}\n")
    try:
        shutil.move(path, os.path.join(trash, "files", name))
    except OSError:
        try:
            os.unlink(info)
        except OSError:
            pass
        return False
    return True


def hide_windows_clutter(folder):
    path = os.path.join(folder, ".hidden")
    try:
        with open(path, encoding="utf-8") as f:
            text = f.read()
    except FileNotFoundError:
        text = ""
    except OSError:
        return
    missing = [n for n in WINDOWS_CLUTTER if n not in text.splitlines()]
    if not missing:
        return
    # Added to whatever the person listed there, never written over it.
    lead = "\n" if text and not text.endswith("\n") else ""
    try:
        with open(path, "a", encoding="utf-8") as f:
            f.write(lead + "".join(name + "\n" for name in missing))
    except OSError:
        pass
