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
use std::os::fd::RawFd;
use std::os::unix::ffi::OsStrExt;
use std::os::unix::fs::MetadataExt;
use std::path::PathBuf;
use std::time::{Duration, Instant};

use dbus::arg::PropMap;
use dbus::channel::{BusType, Channel};
use dbus::message::MessageType;
use dbus::Message;

const POLL: Duration = Duration::from_secs(3);
const TIMEOUT: Duration = Duration::from_millis(5000);
const HOLD_TIMEOUT: Duration = Duration::from_secs(60);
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

/// A HoldProfile call whose reply hasn't come yet: its serial and when to
/// stop waiting for it.
struct Pending {
    serial: u32,
    until: Instant,
}

enum Wake {
    Check,
    Stop,
}

struct GameMode {
    system: Channel,
    session: Channel,
    app: Option<String>,
    profile: Option<u32>,
    hold: Option<Pending>,
    quiet: Option<u32>,
}

fn call(bus: &Channel, target: (&str, &str), method: &str, args: impl FnOnce(Message) -> Message) -> Result<Message, dbus::Error> {
    let msg = Message::new_method_call(target.0, target.1, target.0, method).expect("valid D-Bus names");
    bus.send_with_reply_and_block(args(msg), TIMEOUT)
}

impl GameMode {
    fn take(&mut self, app: &str) {
        if self.app.is_some() {
            return;
        }
        self.app = Some(app.to_owned());
        // power-profiles-daemon can take many seconds to answer while it
        // switches profile, so the reply is waited for alongside the checks
        // instead of given up on: a hold it grants after a caller stops
        // listening would never be let go. A call still out covers this game.
        if self.hold.is_none() {
            let reason = format!("Steam game {app}");
            let msg = Message::new_method_call(PPD.0, PPD.1, PPD.0, "HoldProfile")
                .expect("valid D-Bus names")
                .append3("performance", reason, "org.wildos.proton");
            if let Ok(serial) = self.system.send(msg) {
                self.hold = Some(Pending { serial, until: Instant::now() + HOLD_TIMEOUT });
            }
        }
        let _ = fs::write(marker(), format!("{app}\n"));
    }

    /// The answer to HoldProfile. With no power-profiles-daemon, or no
    /// Performance profile on this PC, the profile is left alone. A hold
    /// granted once the game has closed, or while stopping, goes straight back.
    fn held(&mut self, reply: Message) {
        self.hold = None;
        if reply.msg_type() != MessageType::MethodReturn {
            return;
        }
        let Ok(cookie) = reply.read1::<u32>() else { return };
        if self.app.is_some() && self.profile.is_none() {
            self.profile = Some(cookie);
        } else {
            self.release(cookie);
        }
    }

    fn release(&self, cookie: u32) {
        let _ = call(&self.system, PPD, "ReleaseProfile", |m| m.append1(cookie));
    }

    fn drop(&mut self) {
        if self.app.take().is_none() {
            return;
        }
        if let Some(cookie) = self.profile.take() {
            self.release(cookie);
        }
        self.unhush();
        let _ = fs::remove_file(marker());
    }

    fn hush(&mut self) {
        let Some(app) = &self.app else { return };
        if self.quiet.is_some() {
            return;
        }
        let reason = format!("Steam game {app}");
        self.quiet = call(&self.session, NOTIFY, "Inhibit", |m| m.append3("steam", reason, PropMap::new()))
            .ok()
            .and_then(|reply| reply.read1::<u32>().ok());
    }

    fn unhush(&mut self) {
        if let Some(cookie) = self.quiet.take() {
            let _ = call(&self.session, NOTIFY, "UnInhibit", |m| m.append1(cookie));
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

    /// Reads what the system bus has sent, taking in the HoldProfile reply if
    /// it is there; false once the bus is gone.
    fn read_system(&mut self) -> bool {
        let alive = self.system.read_write(Some(Duration::ZERO)).is_ok();
        while let Some(msg) = self.system.pop_message() {
            if self.hold.as_ref().is_some_and(|p| msg.get_reply_serial() == Some(p.serial)) {
                self.held(msg);
            }
        }
        if self.hold.as_ref().is_some_and(|p| Instant::now() >= p.until) {
            self.hold = None;
        }
        alive && self.system.is_connected()
    }

    /// Whether both buses are still there. Nothing else is listened for, but
    /// whatever a bus sends is read off so it doesn't pile up in memory.
    fn connected(&mut self) -> bool {
        let system = self.read_system();
        let session = self.session.read_write(Some(Duration::ZERO)).is_ok() && self.session.is_connected();
        while self.session.pop_message().is_some() {}
        system && session
    }

    /// Waits until `until`, or until SIGTERM or SIGINT (`signals`, a
    /// signalfd) or the system bus going away asks to stop, taking in a
    /// HoldProfile reply whenever it comes. With no `signals`, waits only
    /// for a reply still out.
    fn wait(&mut self, signals: Option<RawFd>, until: Instant) -> Wake {
        let bus = self.system.watch().fd;
        loop {
            if !self.read_system() {
                return Wake::Stop;
            }
            let now = Instant::now();
            let end = match (signals, &self.hold) {
                (Some(_), _) => until,
                (None, Some(p)) => p.until,
                (None, None) => return Wake::Check,
            };
            if now >= end {
                return Wake::Check;
            }
            let end = self.hold.as_ref().map_or(end, |p| end.min(p.until));
            let left = (end.saturating_duration_since(now).as_nanos().div_ceil(1_000_000)).clamp(1, i32::MAX as u128) as i32;
            let mut fds = [
                libc::pollfd { fd: bus, events: libc::POLLIN, revents: 0 },
                libc::pollfd { fd: signals.unwrap_or(-1), events: libc::POLLIN, revents: 0 },
            ];
            unsafe { libc::poll(fds.as_mut_ptr(), fds.len() as libc::nfds_t, left) };
            if fds[1].revents & libc::POLLIN != 0 {
                let mut info = [0u8; std::mem::size_of::<libc::signalfd_siginfo>()];
                unsafe { libc::read(fds[1].fd, info.as_mut_ptr().cast(), info.len()) };
                return Wake::Stop;
            }
        }
    }
}

fn connect(bus: BusType) -> Channel {
    match Channel::get_private(bus) {
        Ok(mut channel) => {
            channel.set_watch_enabled(true);
            channel
        }
        Err(e) => {
            eprintln!("wildos-game-performance: {}", e.message().unwrap_or("could not connect to D-Bus"));
            std::process::exit(1);
        }
    }
}

fn main() {
    // Blocked and read from a signalfd, so a stop always runs the release
    // below rather than killing the process mid-call.
    let signals = unsafe {
        let mut set: libc::sigset_t = std::mem::zeroed();
        libc::sigemptyset(&mut set);
        libc::sigaddset(&mut set, libc::SIGTERM);
        libc::sigaddset(&mut set, libc::SIGINT);
        libc::sigprocmask(libc::SIG_BLOCK, &set, std::ptr::null_mut());
        libc::signalfd(-1, &set, libc::SFD_CLOEXEC)
    };

    let mut hold = GameMode {
        system: connect(BusType::System),
        session: connect(BusType::Session),
        app: None,
        profile: None,
        hold: None,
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
        if let Wake::Stop = hold.wait(Some(signals), next) {
            break;
        }
    }
    hold.drop();
    // A hold granted after this point would outlive the game, so a reply
    // still out is waited for and handed back.
    hold.wait(None, Instant::now());
}
