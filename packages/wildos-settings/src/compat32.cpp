#include "compat32.h"

#include <QFile>
#include <algorithm>
#include <QFileInfo>
#include <QDir>
#include <QFileSystemWatcher>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

#include <KConfigGroup>
#include <KSharedConfig>

namespace
{
const QString wildosDir = QStringLiteral("/etc/wildos");
const QString choiceFile = QStringLiteral("/etc/wildos/32bit");
const QString helper = QStringLiteral("/usr/libexec/wildos/settings-32bit");
const QString overlayHelper = QStringLiteral("/usr/libexec/wildos/settings-game-overlay");
const QString gamescopeHelper = QStringLiteral("/usr/libexec/wildos/settings-gamescope");
const QString steamId = QStringLiteral("com.valvesoftware.Steam");
// Valve's package (steam-launcher) puts Steam in /usr/bin, Debian's
// steam-installer in /usr/games.
const QStringList steamDebPaths{QStringLiteral("/usr/bin/steam"), QStringLiteral("/usr/games/steam")};

QString userFlatpak()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/flatpak");
}

// Where what the Steam and games page shows can change while it is open:
// the choices root helpers write, Steam's packages, Steam and the layers
// from Flathub in either installation, and Debian's mangohud and gamescope.
// A folder not there yet is watched through the nearest one that is.
QStringList watchedFolders()
{
    return {wildosDir,
            QStringLiteral("/usr/bin"),
            QStringLiteral("/usr/games"),
            QStringLiteral("/usr/share/vulkan/implicit_layer.d"),
            userFlatpak() + QStringLiteral("/app"),
            userFlatpak() + QStringLiteral("/runtime"),
            QStringLiteral("/var/lib/flatpak/app"),
            QStringLiteral("/var/lib/flatpak/runtime")};
}

const QStringList corners{QStringLiteral("top-left"), QStringLiteral("top-right"),
                          QStringLiteral("bottom-left"), QStringLiteral("bottom-right")};

// Steam's Flatpak sees ~/.config/MangoHud read-only at the same path; the
// helper points MangoHud at these files there.
QString mangoHudDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/MangoHud");
}

KConfigGroup overlayGroup()
{
    return KSharedConfig::openConfig(QStringLiteral("wildosrc"), KConfig::SimpleConfig)->group(QStringLiteral("GameOverlay"));
}

// The readings for each detail level, in the order they show. Every level
// lists its own: MangoHud puts a preset's lines first and the main file's
// after, so the main file holds only the look and the keys. The bar is only
// as wide as its readings: MangoHud stretches it across the screen unless
// told not to.
const char *const presets = R"([preset 1]
fps_only

[preset 2]
horizontal
horizontal_stretch=0
hud_compact
fps
frametime
gpu_stats
gpu_temp
cpu_stats
cpu_temp
vram
ram

[preset 3]
fps
fps_metrics=0.01
frame_timing
frametime
gpu_stats
gpu_temp
cpu_stats
cpu_temp
vram
ram
show_fps_limit

[preset 4]
fps
fps_metrics=0.01
frame_timing
frametime
gpu_stats
gpu_temp
gpu_power
gpu_core_clock
gpu_fan
cpu_stats
cpu_temp
cpu_power
cpu_mhz
vram
ram
battery
battery_time
show_fps_limit
gamemode
resolution
wine
)";

// The theme's accent for the frame time graph. kdeglobals keeps it as
// "r,g,b"; a "#rrggbb" written by hand works too.
QString accentHex()
{
    const QString value = KSharedConfig::openConfig(QStringLiteral("kdeglobals"))
                              ->group(QStringLiteral("General")).readEntry("AccentColor", QString()).trimmed();
    const QStringList parts = value.split(QLatin1Char(','));
    if (parts.size() >= 3) {
        QString hex;
        for (int i = 0; i < 3; ++i) {
            bool ok = false;
            const int channel = parts.at(i).trimmed().toInt(&ok);
            if (!ok || channel < 0 || channel > 255) {
                return QStringLiteral("8FA8FF");
            }
            hex += QStringLiteral("%1").arg(channel, 2, 16, QLatin1Char('0'));
        }
        return hex.toUpper();
    }
    if (value.startsWith(QLatin1Char('#')) && value.size() == 7) {
        return value.mid(1).toUpper();
    }
    return QStringLiteral("8FA8FF");
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}
}

Compat32::Compat32(QObject *parent)
    : QObject(parent)
    , m_watcher(new QFileSystemWatcher(this))
    , m_settle(new QTimer(this))
{
    // The choice and the protection level both live in /etc/wildos, written
    // by root helpers (the 32-bit prompt can turn it on too), and Steam may
    // be installed while Settings is open, so the page follows them without
    // being opened again. An install touches these folders many times, so
    // the page looks again once they have been quiet for a moment.
    watch();
    m_settle->setSingleShot(true);
    m_settle->setInterval(500);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, m_settle, qOverload<>(&QTimer::start));
    connect(m_settle, &QTimer::timeout, this, &Compat32::refresh);
    // The overlay lives only while 32-bit apps are on: turned off here, or
    // at Strict and Maximum, it goes too, the next time Settings sees it.
    connect(this, &Compat32::changed, this, [this] {
        if (!enabled() && overlay() && !m_overlayBusy) {
            setOverlay(false);
        }
    });
    if (!enabled() && overlay()) {
        setOverlay(false);
    } else if (overlay()) {
        // The accent may have changed since, and an overlay turned on by an
        // earlier version still has its whole look in MANGOHUD_CONFIG, which
        // stops MangoHud reading the files.
        writeOverlayConfig();
        QFile overrides(userFlatpak() + QStringLiteral("/overrides/") + steamId);
        if (overrides.open(QIODevice::ReadOnly) && !overrides.readAll().contains("MANGOHUD_CONFIGFILE=")) {
            QProcess::startDetached(overlayHelper, {QStringLiteral("config")});
        }
    }
}

void Compat32::watch()
{
    QStringList wanted;
    for (QString folder : watchedFolders()) {
        while (folder.size() > 1 && !QFileInfo(folder).isDir()) {
            folder = QFileInfo(folder).path();
        }
        if (folder.size() > 1 && !wanted.contains(folder)) {
            wanted << folder;
        }
    }
    const QStringList watched = m_watcher->directories();
    for (const QString &folder : watched) {
        if (!wanted.contains(folder)) {
            m_watcher->removePath(folder);
        }
    }
    for (const QString &folder : std::as_const(wanted)) {
        if (!watched.contains(folder)) {
            m_watcher->addPath(folder);
        }
    }
}

void Compat32::refresh()
{
    watch();
    Q_EMIT changed();
}

int Compat32::overlayLevel() const
{
    return std::clamp(overlayGroup().readEntry("Level", 3), 1, 4);
}

QString Compat32::overlayCorner() const
{
    const QString corner = overlayGroup().readEntry("Corner", QString());
    return corners.contains(corner) ? corner : corners.first();
}

int Compat32::overlayTransparency() const
{
    return std::clamp(overlayGroup().readEntry("Transparency", 40), 0, 80);
}

int Compat32::overlayCap() const
{
    return std::max(0, overlayGroup().readEntry("Cap", 0));
}

void Compat32::saveOverlayStyle(const char *key, const QVariant &value)
{
    KConfigGroup group = overlayGroup();
    group.writeEntry(key, value);
    group.sync();
    writeOverlayConfig();
    Q_EMIT overlayStyleChanged();
}

void Compat32::setOverlayLevel(int level)
{
    if (level >= 1 && level <= 4 && level != overlayLevel()) {
        saveOverlayStyle("Level", level);
    }
}

void Compat32::setOverlayCorner(const QString &corner)
{
    if (corners.contains(corner) && corner != overlayCorner()) {
        saveOverlayStyle("Corner", corner);
    }
}

void Compat32::setOverlayTransparency(int percent)
{
    percent = std::clamp(percent / 5 * 5, 0, 80);
    if (percent != overlayTransparency()) {
        saveOverlayStyle("Transparency", percent);
    }
}

void Compat32::setOverlayCap(int fps)
{
    if (fps >= 0 && fps != overlayCap()) {
        saveOverlayStyle("Cap", fps);
    }
}

// MangoHud reads these when a game starts, so a change shows from the next
// game. The keys are MangoHud's own, which its guides and forums all use.
void Compat32::writeOverlayConfig() const
{
    const QString dir = mangoHudDir();
    if (!QDir().mkpath(dir)) {
        return;
    }
    // A copy beside the config: the Steam runtime inside Steam's Flatpak
    // doesn't see the system's fonts at a path that stays the same, but it
    // does see this folder.
    const QString font = dir + QStringLiteral("/AlbertSans.ttf");
    const QString systemFont = QStringLiteral("/usr/share/fonts/truetype/albert-sans/AlbertSans[wght].ttf");
    if (QFile::exists(systemFont) && QFileInfo(font).size() != QFileInfo(systemFont).size()) {
        QFile::remove(font);
        QFile::copy(systemFont, font);
    }
    const QString logs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/Game logs");

    // Starting at the chosen level, the detail key steps through all four.
    const int level = overlayLevel();
    QStringList order;
    for (int i = 0; i < 4; ++i) {
        order << QString::number((level - 1 + i) % 4 + 1);
    }
    // The cap key turns the chosen cap off and on; with none chosen it caps
    // at 60.
    const int cap = overlayCap();
    const QString limits = cap > 0 ? QStringLiteral("%1,0").arg(cap) : QStringLiteral("0,60");
    const QString label = QStringLiteral("9A9CA6");

    QStringList lines{
        QStringLiteral("legacy_layout=0"),
        QStringLiteral("preset=") + order.join(QLatin1Char(',')),
        QStringLiteral("position=") + overlayCorner(),
        QStringLiteral("offset_x=16"),
        QStringLiteral("offset_y=16"),
        QStringLiteral("round_corners=10"),
        QStringLiteral("background_color=0C0D10"),
        QStringLiteral("background_alpha=%1").arg(1.0 - overlayTransparency() / 100.0, 0, 'f', 2),
        QStringLiteral("font_size=18"),
        QStringLiteral("text_color=F2F2F4"),
        QStringLiteral("text_outline=0"),
        QStringLiteral("fps_color_change=0"),
        QStringLiteral("gpu_load_change=0"),
        QStringLiteral("cpu_load_change=0"),
        QStringLiteral("frametime_color=") + accentHex(),
        QStringLiteral("horizontal_separator_color=33353A"),
        QStringLiteral("fps_limit=") + limits,
        QStringLiteral("toggle_hud=Shift_R+F12"),
        QStringLiteral("toggle_hud_position=Shift_R+F11"),
        QStringLiteral("toggle_preset=Shift_R+F10"),
        QStringLiteral("toggle_fps_limit=Shift_L+F1"),
        QStringLiteral("toggle_logging=Shift_L+F2"),
        QStringLiteral("reload_cfg=Shift_L+F4"),
        QStringLiteral("output_folder=") + logs,
    };
    for (const char *name : {"gpu_color", "cpu_color", "vram_color", "ram_color", "engine_color", "io_color",
                             "battery_color", "wine_color", "network_color", "media_player_color"}) {
        lines << QString::fromLatin1(name) + QLatin1Char('=') + label;
    }
    if (QFile::exists(font)) {
        lines << QStringLiteral("font_file=") + font;
    }
    writeFile(dir + QStringLiteral("/wildos.conf"),
              (QStringLiteral("# Written by Loomra OS Settings > Steam and games, which replaces it on every change.\n")
               + lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
    writeFile(dir + QStringLiteral("/wildos-presets.conf"), QByteArray(presets));
}

bool Compat32::steamInstalled() const
{
    return QFile::exists(userFlatpak() + QStringLiteral("/app/") + steamId)
        || QFile::exists(QStringLiteral("/var/lib/flatpak/app/") + steamId);
}

// Debian's mangohud, which Valve's Steam package uses (see
// settings-game-overlay).
bool Compat32::hostOverlay() const
{
    return !QDir(QStringLiteral("/usr/share/vulkan/implicit_layer.d"))
                .entryList({QStringLiteral("MangoHud*.json")}, QDir::Files)
                .isEmpty();
}

// Read straight from Steam's override file, as settings-game-overlay status
// does through flatpak, without starting a process for every look.
bool Compat32::overlay() const
{
    if (steamDeb() && hostOverlay()) {
        return true;
    }
    QFile file(userFlatpak() + QStringLiteral("/overrides/") + steamId);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    for (const QByteArray &line : file.readAll().split('\n')) {
        if (line.trimmed() == "MANGOHUD=1") {
            return true;
        }
    }
    return false;
}

void Compat32::setOverlay(bool on)
{
    if (m_overlayBusy || on == overlay() || (on && (!enabled() || locked()))) {
        return;
    }
    // Valve's Steam package through pkexec, then Steam from Flathub, for
    // whichever of the two is on this PC. Off takes away both.
    QList<QStringList> steps;
    if (on ? steamDeb() : hostOverlay()) {
        steps.append({QStringLiteral("pkexec"), overlayHelper, QStringLiteral("system"), on ? QStringLiteral("on") : QStringLiteral("off")});
    }
    // Steam's menu entry starts it through steam-overlay, so every game it
    // starts has the overlay, not only the ones through Loomra OS Proton.
    if (on ? steamDeb() : true) {
        steps.append({overlayHelper, QStringLiteral("steam"), on ? QStringLiteral("on") : QStringLiteral("off")});
    }
    if (!on || steamInstalled()) {
        steps.append({overlayHelper, on ? QStringLiteral("on") : QStringLiteral("off")});
    }
    if (steps.isEmpty()) {
        Q_EMIT failed(tr("Install Steam first. The Store takes you to Valve's download."));
        Q_EMIT changed();
        return;
    }
    m_overlayBusy = true;
    if (on) {
        writeOverlayConfig();
    }
    m_overlaySteps = steps;
    Q_EMIT changed();
    nextOverlayStep();
}

void Compat32::nextOverlayStep()
{
    if (m_overlaySteps.isEmpty()) {
        m_overlayBusy = false;
        Q_EMIT changed();
        return;
    }
    const QStringList step = m_overlaySteps.takeFirst();
    auto process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process](int code) {
        process->deleteLater();
        if (code == 0) {
            nextOverlayStep();
            return;
        }
        if (code == 126 || code == 127) {
            Q_EMIT failed(tr("Nothing was changed because the password was not given."));
        } else if (code == 3) {
            Q_EMIT failed(tr("Install Steam first. The Store takes you to Valve's download."));
        } else {
            Q_EMIT failed(tr("The overlay could not be downloaded. Check you're online and try again."));
        }
        m_overlaySteps.clear();
        m_overlayBusy = false;
        Q_EMIT changed();
    });
    process->start(step.first(), step.mid(1));
}

bool Compat32::steamDeb() const
{
    return std::any_of(steamDebPaths.cbegin(), steamDebPaths.cend(), [](const QString &path) { return QFile::exists(path); });
}

bool Compat32::gamescope() const
{
    if (QFile::exists(QStringLiteral("/usr/games/gamescope"))) {
        return true;
    }
    const QString layer = QStringLiteral("/runtime/org.freedesktop.Platform.VulkanLayer.gamescope");
    return QFile::exists(userFlatpak() + layer) || QFile::exists(QStringLiteral("/var/lib/flatpak") + layer);
}

// Debian's package for Valve's Steam (through pkexec), then the Flatpak
// layer for Steam from Flathub, for whichever of the two is on this PC. Off
// takes away both, whatever is installed now.
void Compat32::setGamescope(bool on)
{
    if (m_gamescopeBusy || on == gamescope()) {
        return;
    }
    QList<QStringList> steps;
    if (on ? steamDeb() : QFile::exists(QStringLiteral("/usr/games/gamescope"))) {
        steps.append({QStringLiteral("pkexec"), gamescopeHelper, QStringLiteral("system"), on ? QStringLiteral("on") : QStringLiteral("off")});
    }
    if (!on || steamInstalled()) {
        steps.append({gamescopeHelper, QStringLiteral("flatpak"), on ? QStringLiteral("on") : QStringLiteral("off")});
    }
    if (steps.isEmpty()) {
        Q_EMIT gamescopeFailed(tr("Install Steam first. The Store takes you to Valve's download."));
        Q_EMIT changed();
        return;
    }
    m_gamescopeBusy = true;
    m_gamescopeTurningOn = on;
    m_gamescopeSteps = steps;
    Q_EMIT changed();
    nextGamescopeStep();
}

void Compat32::nextGamescopeStep()
{
    if (m_gamescopeSteps.isEmpty()) {
        m_gamescopeBusy = false;
        Q_EMIT changed();
        return;
    }
    const QStringList step = m_gamescopeSteps.takeFirst();
    auto process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process](int code) {
        process->deleteLater();
        if (code == 0) {
            nextGamescopeStep();
            return;
        }
        if (code == 126 || code == 127) {
            Q_EMIT gamescopeFailed(tr("Nothing was changed because the password was not given."));
        } else if (code == 3) {
            Q_EMIT gamescopeFailed(tr("Install Steam first. The Store takes you to Valve's download."));
        } else {
            Q_EMIT gamescopeFailed(m_gamescopeTurningOn ? tr("Gamescope could not be downloaded. Check you're online and try again.")
                                               : tr("Gamescope could not be removed."));
        }
        m_gamescopeSteps.clear();
        m_gamescopeBusy = false;
        Q_EMIT changed();
    });
    process->start(step.first(), step.mid(1));
}

bool Compat32::available() const
{
    return QFile::exists(helper);
}

bool Compat32::enabled() const
{
    return QFile::exists(choiceFile);
}

// Closing Settings while the switch is being turned on or off must not stop
// the helper halfway (it ignores the closed pipe), so it is let go.
Compat32::~Compat32()
{
    if (m_switching) {
        m_switching->disconnect(this);
        m_switching->setParent(nullptr);
        m_switching = nullptr;
    }
}

bool Compat32::bootMenuFailed() const
{
    QFile file(QStringLiteral("/var/lib/wildos/32bit-repair"));
    return enabled() && file.open(QIODevice::ReadOnly) && file.readLine().trimmed() == "failed";
}

// The kernel takes the last ia32_emulation= it was started with; without
// one, 32-bit programs run.
bool Compat32::active() const
{
    QFile file(QStringLiteral("/proc/cmdline"));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QByteArray setting;
    for (const QByteArray &word : file.readAll().simplified().split(' ')) {
        if (word.startsWith("ia32_emulation=")) {
            setting = word.mid(15);
        }
    }
    static const QList<QByteArray> off{"0", "n", "N", "no", "off", "false"};
    return !off.contains(setting);
}

bool Compat32::gameModeInstalled() const
{
    return QFile::exists(QStringLiteral("/usr/bin/gamemoded"));
}

// Off is the user unit masked: GameMode is D-Bus activated through it, so a
// game asking for it (gamemoderun, or the portal from Flatpak Steam) gets no
// answer and simply runs without the boost.
static QString gameModeMask()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/systemd/user/gamemoded.service");
}

bool Compat32::gameMode() const
{
    return gameModeInstalled() && QFileInfo(gameModeMask()).symLinkTarget() != QLatin1String("/dev/null");
}

void Compat32::setGameMode(bool on)
{
    if (on == gameMode() || !gameModeInstalled()) {
        return;
    }
    auto process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process](int code) {
        process->deleteLater();
        if (code != 0) {
            Q_EMIT failed(tr("The setting could not be changed."));
        }
        Q_EMIT changed();
    });
    // Unmasked, the next game's request starts it; masked, a running one stops.
    process->start(QStringLiteral("systemctl"), on
        ? QStringList{QStringLiteral("--user"), QStringLiteral("unmask"), QStringLiteral("gamemoded.service")}
        : QStringList{QStringLiteral("--user"), QStringLiteral("mask"), QStringLiteral("--now"), QStringLiteral("gamemoded.service")});
}

bool Compat32::locked() const
{
    QFile file(QStringLiteral("/etc/wildos/protection-level"));
    const QByteArray level = file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
    return level == "strict" || level == "maximum";
}

void Compat32::setEnabled(bool on)
{
    if (m_busy || on == enabled() || (on && locked())) {
        return;
    }
    m_busy = true;
    Q_EMIT changed();
    auto process = new QProcess(this);
    m_switching = process;
    connect(process, &QProcess::finished, this, [this, process](int code) {
        process->deleteLater();
        m_switching = nullptr;
        m_busy = false;
        if (code == 126 || code == 127) {
            Q_EMIT failed(tr("Nothing was changed because the password was not given."));
        } else if (code == 3) {
            Q_EMIT failed(tr("Strict and Maximum protection keep 32-bit apps off."));
        } else if (code == 4) {
            // A restart can't finish what the start-up menu never got (#263).
            Q_EMIT failed(tr("The start-up menu could not be updated, so nothing changes at the next restart. What went wrong is in /var/log/wildos/32bit.log."));
        } else if (code != 0) {
            Q_EMIT failed(tr("The setting could not be changed."));
        }
        Q_EMIT changed();
    });
    process->start(QStringLiteral("pkexec"), {helper, on ? QStringLiteral("on") : QStringLiteral("off")});
}
