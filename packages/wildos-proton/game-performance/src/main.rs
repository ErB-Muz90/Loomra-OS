//! Wild OS's game mode: while a Steam game runs, the processor stays on
//! Performance and nothing pops up over the game, as Windows does.
//!
//! Windows gives a running game the processor's full speed; on Linux the
//! power profile stays on Balanced, which on a hybrid chip such as a 12th gen
//! Core costs frame rate in busy scenes. GameMode can't help here: games under
//! Proton run inside Steam's container, where its launcher and library don't
//! reach.
//!
//! Steam starts every game through its "reaper" process, outside the
//! container, with "SteamLaunch AppId=<id>" on its command line. While one
//! exists this holds the Performance profile through power-profiles-daemon,
//! the same hold a video call or a game asking for it would take; it is let
//! go when the last game closes, or by the daemon itself if this process ever
//! dies.
//!
//! While a game runs it also holds back notifications (the notification
//! server's own inhibit, as a full-screen video does, let go the same way),
//! unless Settings > Notifications has "When playing a game" off (wildosrc
//! [DoNotDisturb] WhenGaming, read on every check so the switch counts at
//! once), and leaves $XDG_RUNTIME_DIR/wildos-gaming in place, which the shell
//! checks before the Sticky Keys prompt (wildos-shell) and the Caps Lock and
//! Num Lock card (wildos-overlays) show anything.
//!
//! It runs all session on every PC, so it is a small native program that
//! sleeps between checks rather than an interpreter with a main loop.

use std::ffi::OsStr;
use std::fs;
use std::os::unix::ffi::OsStrExt;
use std::os::unix::fs::MetadataExt;
use std::path::PathBuf;
use std::time::{Duration, Instant};

use dbus::arg::PropMap;
use dbus::blocking::Connection;

const POLL: Duration = Duration::from_secs(3);
const TIMEOUT: Duration = Duration::from_millis(5000);
const PPD: (&str, &str) = ("org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles");
const NOTIFY: (&str, &str) = ("org.freedesktop.Notifications", "/org/freedesktop/Notifications");

fn uid() -> u32 {
    unsafe { libc::getuid() }
}

fn marker() -> PathBuf {
    let dir = std::env::var_os("XDG_RUNTIME_DIR").unwrap_or_else(|| format!("/run/user/{}", uid()).into());
    PathBuf::from(dir).join("wildos-gaming")
}

fn home() -> PathBuf {
    if let Some(home) = std::env::var_os("HOME") {
        return home.into();
    }
    unsafe {
        let pw = libc::getpwuid(libc::getuid());
        if !pw.is_null() && !(*pw).pw_dir.is_null() {
            let dir = std::ffi::CStr::from_ptr((*pw).pw_dir).to_bytes();
            return OsStr::from_bytes(dir).into();
        }
    }
    PathBuf::from("~")
}

fn config() -> PathBuf {
    match std::env::var_os("XDG_CONFIG_HOME") {
        Some(dir) if !dir.is_empty() => PathBuf::from(dir),
        _ => home().join(".config"),
    }
    .join("wildosrc")
}

fn running_game() -> Option<String> {
    let uid = uid();
    let entries = fs::read_dir("/proc").ok()?;
    for entry in entries.flatten() {
        let name = entry.file_name();
        let pid = name.to_string_lossy();
        if pid.is_empty() || !pid.bytes().all(|b| b.is_ascii_digit()) {
            continue;
        }
        let path = entry.path();
        match fs::metadata(&path) {
            Ok(meta) if meta.uid() == uid => {}
            _ => continue,
        }
        let Ok(cmdline) = fs::read(path.join("cmdline")) else { continue };
        let args: Vec<&[u8]> = cmdline.split(|&b| b == 0).collect();
        if args[0].ends_with(b"reaper") && args.iter().any(|a| *a == b"SteamLaunch") {
            if let Some(app) = args.iter().find_map(|a| a.strip_prefix(b"AppId=")) {
                return Some(String::from_utf8_lossy(app).into_owned());
            }
        }
    }
    None
}

/// wildosrc [DoNotDisturb] WhenGaming, on unless set to false, as Windows
/// has it.
fn quiet_while_gaming() -> bool {
    let Ok(data) = fs::read(config()) else { return true };
    let text = String::from_utf8_lossy(&data);
    let mut in_group = false;
    for line in text.split(['\n', '\r']) {
        let line = line.trim();
        if line.starts_with('[') {
            in_group = line == "[DoNotDisturb]";
        } else if in_group {
            let (key, value) = line.split_once('=').unwrap_or((line, ""));
            if key.trim() == "WhenGaming" {
                return value.trim().to_lowercase() != "false";
            }
        }
    }
    true
}

struct GameMode {
    system: Connection,
    session: Connection,
    app: Option<String>,
    profile: Option<u32>,
    quiet: Option<u32>,
}

impl GameMode {
    fn take(&mut self, app: &str) {
        if self.app.is_some() {
            return;
        }
        self.app = Some(app.to_owned());
        let reason = format!("Steam game {app}");
        // No power-profiles-daemon, or no Performance profile on this PC,
        // leaves the profile alone.
        self.profile = self
            .system
            .with_proxy(PPD.0, PPD.1, TIMEOUT)
            .method_call(PPD.0, "HoldProfile", ("performance", reason.as_str(), "org.wildos.proton"))
            .ok()
            .map(|(cookie,): (u32,)| cookie);
        let _ = fs::write(marker(), format!("{app}\n"));
    }

    fn drop(&mut self) {
        if self.app.take().is_none() {
            return;
        }
        if let Some(cookie) = self.profile.take() {
            let _: Result<(), _> = self.system.with_proxy(PPD.0, PPD.1, TIMEOUT).method_call(PPD.0, "ReleaseProfile", (cookie,));
        }
        self.unhush();
        let _ = fs::remove_file(marker());
    }

    fn hush(&mut self) {
        let Some(app) = &self.app else { return };
        if self.quiet.is_some() {
            return;
        }
        self.quiet = self
            .session
            .with_proxy(NOTIFY.0, NOTIFY.1, TIMEOUT)
            .method_call(NOTIFY.0, "Inhibit", ("steam", format!("Steam game {app}"), PropMap::new()))
            .ok()
            .map(|(cookie,): (u32,)| cookie);
    }

    fn unhush(&mut self) {
        if let Some(cookie) = self.quiet.take() {
            let _: Result<(), _> = self.session.with_proxy(NOTIFY.0, NOTIFY.1, TIMEOUT).method_call(NOTIFY.0, "UnInhibit", (cookie,));
        }
    }

    fn check(&mut self) {
        match running_game() {
            Some(app) if !app.is_empty() => {
                self.take(&app);
                if quiet_while_gaming() {
                    self.hush();
                } else {
                    self.unhush();
                }
            }
            _ => self.drop(),
        }
    }

    /// Whether both buses are still there. Nothing is listened for, but
    /// whatever a bus sends is read off so it doesn't pile up in memory.
    fn connected(&self) -> bool {
        [&self.system, &self.session].iter().all(|conn| {
            let channel = conn.channel();
            let alive = channel.read_write(Some(Duration::ZERO)).is_ok() && channel.is_connected();
            while channel.pop_message().is_some() {}
            alive
        })
    }
}

fn connect(bus: fn() -> Result<Connection, dbus::Error>) -> Connection {
    bus().unwrap_or_else(|e| {
        eprintln!("wildos-game-performance: {}", e.message().unwrap_or("could not connect to D-Bus"));
        std::process::exit(1);
    })
}

/// Waits until `deadline` unless SIGTERM or SIGINT comes first; true if one
/// did. The signals are blocked and taken here, so a stop always runs the
/// release below rather than killing the process mid-call.
fn stopped_before(signals: &libc::sigset_t, deadline: Instant) -> bool {
    loop {
        let left = deadline.saturating_duration_since(Instant::now());
        if left.is_zero() {
            return false;
        }
        let ts = libc::timespec { tv_sec: left.as_secs() as libc::time_t, tv_nsec: left.subsec_nanos() as libc::c_long };
        let got = unsafe { libc::sigtimedwait(signals, std::ptr::null_mut(), &ts) };
        if got == libc::SIGTERM || got == libc::SIGINT {
            return true;
        }
        if got < 0 && std::io::Error::last_os_error().raw_os_error() == Some(libc::EAGAIN) {
            return false;
        }
    }
}

fn main() {
    let signals = unsafe {
        let mut set: libc::sigset_t = std::mem::zeroed();
        libc::sigemptyset(&mut set);
        libc::sigaddset(&mut set, libc::SIGTERM);
        libc::sigaddset(&mut set, libc::SIGINT);
        libc::sigprocmask(libc::SIG_BLOCK, &set, std::ptr::null_mut());
        set
    };

    let mut hold = GameMode {
        system: connect(Connection::new_system),
        session: connect(Connection::new_session),
        app: None,
        profile: None,
        quiet: None,
    };
    // A marker left by a crash would keep the shell quiet with no game open.
    let _ = fs::remove_file(marker());

    let mut next = Instant::now();
    loop {
        // A bus going away ends the session's hold the way a stop does.
        if !hold.connected() {
            break;
        }
        hold.check();
        next += POLL;
        let now = Instant::now();
        if next < now {
            next = now + POLL;
        }
        if stopped_before(&signals, next) {
            break;
        }
    }
    hold.drop();
}
