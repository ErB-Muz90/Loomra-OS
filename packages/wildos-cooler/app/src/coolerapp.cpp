#include "coolerapp.h"

#include "settings.h"

#include <KConfig>
#include <KConfigGroup>
#include <KWindowSystem>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QQmlComponent>
#include <QStandardPaths>
#include <QTextStream>

#include <algorithm>

namespace Settings = Cooler::Settings;
using Cooler::Channel;
using Cooler::Curve;
using Cooler::CurvePoint;

namespace
{
CoolerApp *s_instance = nullptr;

const QString configName = QLatin1String(Settings::file);
using Settings::coolingGroup;
using Settings::screenGroup;
constexpr int coldest = 20;
constexpr int hottest = 60;

// The bold faces, then the classic ones (faces/Faces.qml). A picture of
// the person's own is "picture:FILE" (validFace).
const QStringList faces{
    QStringLiteral("tide"), QStringLiteral("dial"), QStringLiteral("pair"), QStringLiteral("trio"),
    QStringLiteral("plain"), QStringLiteral("pulse"), QStringLiteral("bars"), QStringLiteral("big-clock"),
    QStringLiteral("hands"), QStringLiteral("stack"),
    QStringLiteral("liquid"), QStringLiteral("clock"), QStringLiteral("last-minute"), QStringLiteral("both"),
    QStringLiteral("cores"), QStringLiteral("warp"), QStringLiteral("tunnel"), QStringLiteral("reactor"),
    QStringLiteral("hive"), QStringLiteral("matrix"), QStringLiteral("neon"), QStringLiteral("rgb-ring"),
};
const QStringList fits{QStringLiteral("fill"), QStringLiteral("fit")};
const QStringList overlays{QStringLiteral("none"), QStringLiteral("one"), QStringLiteral("both")};
const QString pictureTool = QStringLiteral(WILDOS_COOLER_PICTURE_TOOL);

QString picturesPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QLatin1Char('/')
        + QLatin1String(Settings::picturesFolder);
}

QColor colourOr(const QString &text, const char *fallback)
{
    const QColor colour = QColor::fromString(text);
    return colour.isValid() ? colour : QColor::fromString(QLatin1String(fallback));
}

const QStringList temperatures{QStringLiteral("cpu"), QStringLiteral("gpu"), QStringLiteral("both")};

const QStringList modes{
    QStringLiteral("quiet"), QStringLiteral("balanced"), QStringLiteral("performance"), QStringLiteral("custom"),
};

// "20:25,30:30": short enough to read in the file.
QString curveText(const Curve &curve)
{
    QStringList parts;
    for (const CurvePoint &point : curve) {
        parts << QStringLiteral("%1:%2").arg(point.temperature).arg(point.percent);
    }
    return parts.join(QLatin1Char(','));
}

// The ends pinned to the chart's ends, temperatures rising, speeds never
// falling: what a hand-edited file or a careless caller might not give.
Curve tidied(Curve curve)
{
    if (curve.size() < 2 || curve.size() > hottest - coldest) {
        return {};
    }
    curve.first().temperature = coldest;
    curve.last().temperature = hottest;
    for (qsizetype i = 0; i < curve.size(); ++i) {
        CurvePoint &point = curve[i];
        point.percent = std::clamp(point.percent, 0, 100);
        if (i > 0) {
            const qsizetype left = curve.size() - 1 - i;
            point.temperature = std::clamp(point.temperature, curve[i - 1].temperature + (i < curve.size() - 1 ? 1 : 0), hottest - int(left));
            point.percent = std::max(point.percent, curve[i - 1].percent);
        }
    }
    return curve;
}

Curve curveFromText(const QString &text)
{
    Curve curve;
    for (const QString &part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QStringList pair = part.split(QLatin1Char(':'));
        bool okTemperature = false;
        bool okPercent = false;
        const CurvePoint point{pair.value(0).toInt(&okTemperature), pair.value(1).toInt(&okPercent)};
        if (pair.size() != 2 || !okTemperature || !okPercent) {
            return {};
        }
        curve << point;
    }
    return tidied(curve);
}

QVariantList curveList(const Curve &curve)
{
    QVariantList list;
    for (const CurvePoint &point : curve) {
        list << QVariantMap{{QStringLiteral("temperature"), point.temperature}, {QStringLiteral("percent"), point.percent}};
    }
    return list;
}
}

CoolerApp::CoolerApp(Cooler::Backend *backend, QObject *parent)
    : QObject(parent)
    , m_backend(backend)
{
    s_instance = this;
    m_readings = backend->readings();
    load();

    connect(backend, &Cooler::Backend::presentChanged, this, [this]() {
        m_readings = m_backend->readings();
        load();
        Q_EMIT presentChanged();
        Q_EMIT deviceChanged();
        Q_EMIT readingsChanged();
    });
    connect(backend, &Cooler::Backend::deviceChanged, this, &CoolerApp::deviceChanged);
    connect(backend, &Cooler::Backend::readingsChanged, this, [this]() {
        const Cooler::Readings readings = m_backend->readings();
        if (readings != m_readings) {
            m_readings = readings;
            Q_EMIT readingsChanged();
        }
    });
    connect(backend, &Cooler::Backend::settingsChanged, this, &CoolerApp::load);
    handOver();
}

// A backend starts out knowing none of the choices made in earlier runs, so
// it is told them once, as if each had just been made. Brightness and
// rotation only where the person chose them: otherwise the cooler keeps its
// own.
void CoolerApp::handOver()
{
    const KConfig config(configName);
    const KConfigGroup screen = config.group(QLatin1String(screenGroup));
    if (screen.hasKey(Settings::brightness)) {
        m_backend->setBrightness(m_brightness);
    }
    if (screen.hasKey(Settings::rotation)) {
        m_backend->setRotation(m_rotation);
    }
    m_backend->setCustomCurve(Channel::Fans, m_customFans);
    m_backend->setCustomCurve(Channel::Pump, m_customPump);
    m_backend->setStopFansWhenCool(m_stopFansWhenCool);
    m_backend->setPumpMinimum(m_pumpMinimum);
    m_backend->setGameMode(m_gameMode);
    m_backend->setMode(m_mode);
}

CoolerApp *CoolerApp::instance()
{
    return s_instance;
}

CoolerApp *CoolerApp::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

void CoolerApp::setEngine(QQmlEngine *engine)
{
    m_engine = engine;
    QQmlComponent faceView(engine);
    faceView.loadFromModule("WildOS.Cooler.Faces", "FaceView");
    m_facesAvailable = faceView.isReady();
}

void CoolerApp::setMainWindow(QQuickWindow *window)
{
    m_window = window;
}

void CoolerApp::activate()
{
    if (!m_window) {
        return;
    }
    if (m_window->visibility() == QWindow::Minimized) {
        m_window->showNormal();
    }
    m_window->show();
    m_window->raise();
    // A start from the launcher carries an activation token, which lets the
    // window take the focus from the app in front.
    KWindowSystem::updateStartupId(m_window);
    KWindowSystem::activateWindow(m_window);
    m_window->requestActivate();
}

void CoolerApp::load()
{
    const KConfig config(configName);
    const KConfigGroup screen = config.group(QLatin1String(screenGroup));
    const KConfigGroup cooling = config.group(QLatin1String(coolingGroup));

    m_face = screen.readEntry(Settings::face, m_backend->face());
    if (!validFace(m_face)) {
        m_face = QLatin1String(Settings::defaultFace);
    }
    m_brightness = std::clamp(screen.readEntry(Settings::brightness, m_backend->brightness()), 0, 100);
    m_rotation = screen.readEntry(Settings::rotation, m_backend->rotation());
    if (m_rotation % 90 != 0 || m_rotation < 0 || m_rotation > 270) {
        m_rotation = 0;
    }
    m_showMark = screen.readEntry(Settings::showMark, m_backend->showMark());
    m_themeColours = screen.readEntry(Settings::themeColours, m_backend->themeColours());
    m_temperature = screen.readEntry(Settings::temperature, QString::fromLatin1(Settings::defaultTemperature));
    if (!temperatures.contains(m_temperature)) {
        m_temperature = QString::fromLatin1(Settings::defaultTemperature);
    }
    m_dimWhenIdle = screen.readEntry(Settings::dimWhenIdle, m_backend->dimWhenIdle());
    m_warnLiquidAbove = screen.readEntry(Settings::warnLiquidAbove, m_backend->warnLiquidAbove());
    m_warnCpuLimitSeconds = screen.readEntry(Settings::warnCpuLimitSeconds, m_backend->warnCpuLimitSeconds());
    m_ringFrom = colourOr(screen.readEntry(Settings::ringFrom, QString()), Settings::defaultRingFrom);
    m_ringTo = colourOr(screen.readEntry(Settings::ringTo, QString()), Settings::defaultRingTo);
    m_ringTheme = screen.readEntry(Settings::ringTheme, Settings::defaultRingTheme);
    m_turnRedWhenHot = screen.readEntry(Settings::turnRedWhenHot, Settings::defaultTurnRedWhenHot);

    m_mode = cooling.readEntry(Settings::mode, m_backend->mode());
    if (!modes.contains(m_mode)) {
        m_mode = QStringLiteral("balanced");
    }
    m_customFans = curveFromText(cooling.readEntry(Settings::fanCurve, QString()));
    if (m_customFans.isEmpty()) {
        m_customFans = m_backend->curve(QStringLiteral("custom"), Channel::Fans);
    }
    m_customPump = curveFromText(cooling.readEntry(Settings::pumpCurve, QString()));
    if (m_customPump.isEmpty()) {
        m_customPump = m_backend->curve(QStringLiteral("custom"), Channel::Pump);
    }
    m_stopFansWhenCool = cooling.readEntry(Settings::stopFansWhenCool, m_backend->stopFansWhenCool());
    m_pumpMinimum = std::clamp(cooling.readEntry(Settings::pumpMinimum, m_backend->pumpMinimum()), 0, 100);
    m_gameMode = cooling.hasKey(Settings::gameMode) || cooling.hasKey(Settings::fullSpeedInGames) ? Settings::readGameMode(cooling) : m_backend->gameMode();

    Q_EMIT faceChanged();
    Q_EMIT brightnessChanged();
    Q_EMIT rotationChanged();
    Q_EMIT showMarkChanged();
    Q_EMIT themeColoursChanged();
    Q_EMIT temperatureChanged();
    Q_EMIT dimWhenIdleChanged();
    Q_EMIT warningChanged();
    Q_EMIT modeChanged();
    Q_EMIT curvesChanged();
    Q_EMIT optionsChanged();
    Q_EMIT ringChanged();
    Q_EMIT picturesChanged();
    Q_EMIT pictureOptionsChanged();
}

void CoolerApp::store(const char *group, const char *key, const QVariant &value)
{
    KConfig config(configName);
    // With notice, so the program that draws the cooler's screen follows a
    // click here at once (it watches this file with KConfigWatcher).
    config.group(QLatin1String(group)).writeEntry(key, value, KConfig::Notify);
    config.sync();
}

// The names the faces read (faces/FaceBase.qml). "now" is the time the
// clock faces show. A reading that is not known is left out, and a face
// then leaves it off: it never stands in a number of its own.
QVariantMap CoolerApp::readings() const
{
    const auto list = [](const QList<double> &values) {
        QVariantList out;
        out.reserve(values.size());
        for (const double value : values) {
            out << value;
        }
        return out;
    };
    QVariantMap readings{
        {QStringLiteral("cpuLoad"), m_readings.cpuLoad},
        {QStringLiteral("coreLoads"), list(m_readings.coreLoads)},
        {QStringLiteral("now"), QDateTime::currentDateTime()},
        {QStringLiteral("show"), m_temperature},
    };
    if (m_readings.cpuTemperature >= 0) {
        readings.insert(QStringLiteral("cpuTemp"), m_readings.cpuTemperature);
        readings.insert(QStringLiteral("cpuHighest"), m_readings.cpuHighestToday);
        readings.insert(QStringLiteral("cpuHistory"), list(m_readings.cpuHistory));
    }
    if (m_readings.gpuTemperature >= 0) {
        readings.insert(QStringLiteral("gpuTemp"), m_readings.gpuTemperature);
        readings.insert(QStringLiteral("gpuHistory"), list(m_readings.gpuHistory));
    }
    if (m_readings.liquidTemperature >= 0) {
        readings.insert(QStringLiteral("liquidTemp"), m_readings.liquidTemperature);
        readings.insert(QStringLiteral("pumpRpm"), m_readings.pumpRpm);
        readings.insert(QStringLiteral("pumpPercent"), m_readings.pumpPercent);
        readings.insert(QStringLiteral("fanRpm"), m_readings.fanRpm);
        readings.insert(QStringLiteral("fanPercent"), m_readings.fanPercent);
    }
    return readings;
}

bool CoolerApp::validFace(const QString &face) const
{
    if (faces.contains(face)) {
        return true;
    }
    const QString file = pictureFile(face);
    return !file.isEmpty() && QFileInfo::exists(picturesPath() + QLatin1Char('/') + file);
}

QString CoolerApp::pictureFile(const QString &id)
{
    if (!id.startsWith(QLatin1String(Settings::picturePrefix))) {
        return QString();
    }
    const QString file = id.mid(qstrlen(Settings::picturePrefix));
    // A name in the folder, never a way out of it.
    return file.isEmpty() || file.contains(QLatin1Char('/')) || file.startsWith(QLatin1Char('.')) ? QString() : file;
}

void CoolerApp::setFace(const QString &face)
{
    if (face == m_face || !validFace(face)) {
        return;
    }
    m_face = face;
    store(screenGroup, Settings::face, face);
    m_backend->setFace(face);
    Q_EMIT faceChanged();
    Q_EMIT pictureOptionsChanged();
}

void CoolerApp::setRingFrom(const QColor &colour)
{
    if (colour.isValid()) {
        setRing(colour, m_ringTo);
    }
}

void CoolerApp::setRingTo(const QColor &colour)
{
    if (colour.isValid()) {
        setRing(m_ringFrom, colour);
    }
}

void CoolerApp::setRing(const QColor &from, const QColor &to)
{
    if (!from.isValid() || !to.isValid() || (from == m_ringFrom && to == m_ringTo && !m_ringTheme)) {
        return;
    }
    m_ringFrom = from;
    m_ringTo = to;
    m_ringTheme = false;
    KConfig config(configName);
    KConfigGroup screen = config.group(QLatin1String(screenGroup));
    screen.writeEntry(Settings::ringFrom, from.name(), KConfig::Notify);
    screen.writeEntry(Settings::ringTo, to.name(), KConfig::Notify);
    screen.writeEntry(Settings::ringTheme, false, KConfig::Notify);
    config.sync();
    Q_EMIT ringChanged();
}

void CoolerApp::setRingTheme(bool theme)
{
    if (theme == m_ringTheme) {
        return;
    }
    m_ringTheme = theme;
    store(screenGroup, Settings::ringTheme, theme);
    Q_EMIT ringChanged();
}

void CoolerApp::setTurnRedWhenHot(bool red)
{
    if (red == m_turnRedWhenHot) {
        return;
    }
    m_turnRedWhenHot = red;
    store(screenGroup, Settings::turnRedWhenHot, red);
    Q_EMIT ringChanged();
}

QUrl CoolerApp::pictureFolder() const
{
    return QUrl::fromLocalFile(picturesPath());
}

QVariantList CoolerApp::pictures() const
{
    const KConfig config(configName);
    const KConfigGroup all = config.group(QLatin1String(Settings::picturesGroup));
    QVariantList out;
    // The files are named by the moment they were added, so by name is
    // oldest first.
    const QStringList files = QDir(picturesPath()).entryList(QDir::Files, QDir::Name);
    for (const QString &file : files) {
        out << QVariantMap{
            {QStringLiteral("id"), QString(QLatin1String(Settings::picturePrefix) + file)},
            {QStringLiteral("name"), all.group(file).readEntry(Settings::pictureName, QFileInfo(file).completeBaseName())},
        };
    }
    return out;
}

QVariantMap CoolerApp::pictureOptions(const QString &id) const
{
    const QString file = pictureFile(id);
    const KConfig config(configName);
    const KConfigGroup picture = config.group(QLatin1String(Settings::picturesGroup)).group(file.isEmpty() ? QStringLiteral("-") : file);
    const QString fit = picture.readEntry(Settings::pictureFit, QString::fromLatin1(Settings::defaultPictureFit));
    const QString reading = picture.readEntry(Settings::pictureReading, QString::fromLatin1(Settings::defaultPictureReading));
    return {
        {QStringLiteral("fit"), fits.contains(fit) ? fit : QString::fromLatin1(Settings::defaultPictureFit)},
        {QStringLiteral("reading"), overlays.contains(reading) ? reading : QString::fromLatin1(Settings::defaultPictureReading)},
        {QStringLiteral("dim"), picture.readEntry(Settings::pictureDim, Settings::defaultPictureDim)},
    };
}

QString CoolerApp::pictureFit() const
{
    return pictureOptions(m_face).value(QStringLiteral("fit")).toString();
}

QString CoolerApp::pictureReading() const
{
    return pictureOptions(m_face).value(QStringLiteral("reading")).toString();
}

bool CoolerApp::pictureDim() const
{
    return pictureOptions(m_face).value(QStringLiteral("dim")).toBool();
}

void CoolerApp::storePicture(const QString &file, const char *key, const QVariant &value)
{
    if (file.isEmpty()) {
        return;
    }
    KConfig config(configName);
    config.group(QLatin1String(Settings::picturesGroup)).group(file).writeEntry(key, value, KConfig::Notify);
    config.sync();
    Q_EMIT pictureOptionsChanged();
}

void CoolerApp::setPictureFit(const QString &fit)
{
    if (fits.contains(fit) && fit != pictureFit()) {
        storePicture(pictureFile(m_face), Settings::pictureFit, fit);
    }
}

void CoolerApp::setPictureReading(const QString &reading)
{
    if (overlays.contains(reading) && reading != pictureReading()) {
        storePicture(pictureFile(m_face), Settings::pictureReading, reading);
    }
}

void CoolerApp::setPictureDim(bool dim)
{
    if (dim != pictureDim()) {
        storePicture(pictureFile(m_face), Settings::pictureDim, dim);
    }
}

void CoolerApp::addPicture(const QUrl &url)
{
    if (m_addingPicture) {
        return;
    }
    const QFileInfo source(url.toLocalFile());
    if (!source.isFile()) {
        Q_EMIT pictureProblem(tr("That picture could not be opened"));
        return;
    }
    if (source.size() > Settings::pictureLimit) {
        Q_EMIT pictureProblem(tr("That picture is larger than 32 MB"));
        return;
    }
    if (!QDir().mkpath(picturesPath())) {
        Q_EMIT pictureProblem(tr("Your Cooler folder could not be made"));
        return;
    }
    // Named by the moment it was added, so the pictures list oldest first.
    const QString stem = QStringLiteral("%1").arg(QDateTime::currentMSecsSinceEpoch(), 13, 10, QLatin1Char('0'));
    // Scaled for this cooler's screen, never smaller than the largest
    // screen a cooler has, so a picture still looks right on the next one.
    const int size = std::max(screenSize(), 640);
    const QString name = source.completeBaseName().left(24);

    m_addingPicture = true;
    Q_EMIT addingPictureChanged();
    auto *tool = new QProcess(this);
    connect(tool, &QProcess::finished, this, [this, tool, name](int code, QProcess::ExitStatus status) {
        tool->deleteLater();
        m_addingPicture = false;
        Q_EMIT addingPictureChanged();
        const QString file = QString::fromUtf8(tool->readAllStandardOutput()).trimmed();
        if (status != QProcess::NormalExit || code != 0 || file.isEmpty() || file.contains(QLatin1Char('/'))
            || !QFileInfo::exists(picturesPath() + QLatin1Char('/') + file)) {
            qWarning("cooler-picture: %s", tool->readAllStandardError().constData());
            Q_EMIT pictureProblem(tr("That picture could not be read"));
            return;
        }
        storePicture(file, Settings::pictureName, name);
        Q_EMIT picturesChanged();
        setFace(QLatin1String(Settings::picturePrefix) + file);
    });
    connect(tool, &QProcess::errorOccurred, this, [this, tool](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) {
            return;
        }
        tool->deleteLater();
        m_addingPicture = false;
        Q_EMIT addingPictureChanged();
        Q_EMIT pictureProblem(tr("That picture could not be read"));
    });
    tool->start(pictureTool, {source.absoluteFilePath(), picturesPath() + QLatin1Char('/') + stem, QString::number(size)});
}

void CoolerApp::removePicture(const QString &id)
{
    const QString file = pictureFile(id);
    if (file.isEmpty()) {
        return;
    }
    if (m_face == id) {
        setFace(QLatin1String(Settings::defaultFace));
    }
    QFile::remove(picturesPath() + QLatin1Char('/') + file);
    KConfig config(configName);
    config.group(QLatin1String(Settings::picturesGroup)).deleteGroup(file, KConfig::Notify);
    config.sync();
    Q_EMIT picturesChanged();
}

void CoolerApp::setBrightness(int percent)
{
    percent = std::clamp(percent, 0, 100);
    if (percent == m_brightness) {
        return;
    }
    m_brightness = percent;
    store(screenGroup, Settings::brightness, percent);
    m_backend->setBrightness(percent);
    Q_EMIT brightnessChanged();
}

void CoolerApp::setRotation(int degrees)
{
    if (degrees == m_rotation || degrees % 90 != 0 || degrees < 0 || degrees > 270) {
        return;
    }
    m_rotation = degrees;
    store(screenGroup, Settings::rotation, degrees);
    m_backend->setRotation(degrees);
    Q_EMIT rotationChanged();
}

void CoolerApp::setShowMark(bool show)
{
    if (show == m_showMark) {
        return;
    }
    m_showMark = show;
    store(screenGroup, Settings::showMark, show);
    m_backend->setShowMark(show);
    Q_EMIT showMarkChanged();
}

void CoolerApp::setThemeColours(bool use)
{
    if (use == m_themeColours) {
        return;
    }
    m_themeColours = use;
    store(screenGroup, Settings::themeColours, use);
    m_backend->setThemeColours(use);
    Q_EMIT themeColoursChanged();
}

void CoolerApp::setTemperature(const QString &temperature)
{
    if (temperature == m_temperature || !temperatures.contains(temperature)) {
        return;
    }
    m_temperature = temperature;
    store(screenGroup, Settings::temperature, temperature);
    Q_EMIT temperatureChanged();
    // The previews draw from the readings, which carry the choice.
    Q_EMIT readingsChanged();
}

void CoolerApp::setDimWhenIdle(bool dim)
{
    if (dim == m_dimWhenIdle) {
        return;
    }
    m_dimWhenIdle = dim;
    store(screenGroup, Settings::dimWhenIdle, dim);
    m_backend->setDimWhenIdle(dim);
    Q_EMIT dimWhenIdleChanged();
}

void CoolerApp::setWarnLiquidAbove(int temperature)
{
    if (temperature == m_warnLiquidAbove) {
        return;
    }
    m_warnLiquidAbove = temperature;
    store(screenGroup, Settings::warnLiquidAbove, temperature);
    m_backend->setWarnLiquidAbove(temperature);
    Q_EMIT warningChanged();
}

void CoolerApp::setWarnCpuLimitSeconds(int seconds)
{
    if (seconds == m_warnCpuLimitSeconds) {
        return;
    }
    m_warnCpuLimitSeconds = seconds;
    store(screenGroup, Settings::warnCpuLimitSeconds, seconds);
    m_backend->setWarnCpuLimitSeconds(seconds);
    Q_EMIT warningChanged();
}

void CoolerApp::setMode(const QString &mode)
{
    if (mode == m_mode || !modes.contains(mode)) {
        return;
    }
    m_mode = mode;
    store(coolingGroup, Settings::mode, mode);
    m_backend->setMode(mode);
    Q_EMIT modeChanged();
    Q_EMIT curvesChanged();
}

Curve CoolerApp::shownCurve(Channel channel) const
{
    if (m_mode == QLatin1String("custom")) {
        return channel == Channel::Fans ? m_customFans : m_customPump;
    }
    return m_backend->curve(m_mode, channel);
}

QVariantList CoolerApp::fanCurve() const
{
    return curveList(shownCurve(Channel::Fans));
}

QVariantList CoolerApp::pumpCurve() const
{
    return curveList(shownCurve(Channel::Pump));
}

void CoolerApp::setCurve(const QString &channel, const QVariantList &points)
{
    Curve curve;
    for (const QVariant &value : points) {
        const QVariantMap point = value.toMap();
        curve << CurvePoint{qRound(point.value(QStringLiteral("temperature")).toDouble()),
                            qRound(point.value(QStringLiteral("percent")).toDouble())};
    }
    curve = tidied(curve);
    if (curve.isEmpty()) {
        return;
    }
    const bool fans = channel == QLatin1String("fans");
    // Moving a point of a built-in mode starts "Your own" from that mode,
    // so the other curve stays where it was.
    if (m_mode != QLatin1String("custom")) {
        m_customFans = shownCurve(Channel::Fans);
        m_customPump = shownCurve(Channel::Pump);
    }
    (fans ? m_customFans : m_customPump) = curve;

    KConfig config(configName);
    KConfigGroup cooling = config.group(QLatin1String(coolingGroup));
    cooling.writeEntry(Settings::fanCurve, curveText(m_customFans));
    cooling.writeEntry(Settings::pumpCurve, curveText(m_customPump));
    cooling.writeEntry(Settings::mode, QStringLiteral("custom"));
    config.sync();

    m_backend->setCustomCurve(Channel::Fans, m_customFans);
    m_backend->setCustomCurve(Channel::Pump, m_customPump);
    if (m_mode != QLatin1String("custom")) {
        m_mode = QStringLiteral("custom");
        m_backend->setMode(m_mode);
        Q_EMIT modeChanged();
    }
    Q_EMIT curvesChanged();
}

void CoolerApp::setStopFansWhenCool(bool stop)
{
    if (stop == m_stopFansWhenCool) {
        return;
    }
    m_stopFansWhenCool = stop;
    store(coolingGroup, Settings::stopFansWhenCool, stop);
    m_backend->setStopFansWhenCool(stop);
    Q_EMIT optionsChanged();
}

void CoolerApp::setPumpMinimum(int percent)
{
    percent = std::clamp(percent, 0, 100);
    if (percent == m_pumpMinimum) {
        return;
    }
    m_pumpMinimum = percent;
    store(coolingGroup, Settings::pumpMinimum, percent);
    m_backend->setPumpMinimum(percent);
    Q_EMIT optionsChanged();
}

void CoolerApp::setGameMode(const QString &mode)
{
    if (mode == m_gameMode) {
        return;
    }
    m_gameMode = mode;
    store(coolingGroup, Settings::gameMode, mode);
    m_backend->setGameMode(mode);
    Q_EMIT optionsChanged();
}

void CoolerApp::lookAgain()
{
    m_backend->lookAgain();
}

void CoolerApp::putEverythingBack()
{
    KConfig config(configName);
    config.deleteGroup(QLatin1String(screenGroup), KConfig::Notify);
    config.deleteGroup(QLatin1String(coolingGroup), KConfig::Notify);
    config.sync();
    m_backend->putEverythingBack();
    load();
}

QUrl CoolerApp::reportFolder() const
{
    return QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
}

// In English whatever the display language: it is read by whoever answers
// the problem report.
QString CoolerApp::reportText() const
{
    QString text;
    QTextStream out(&text);
    out << "Loomra OS Cooler report\n";
    out << "Saved: " << QDateTime::currentDateTime().toString(Qt::ISODate) << "\n";
    out << "Cooler version: " << QCoreApplication::applicationVersion() << "\n\n";
    if (!present()) {
        out << "No supported cooler found.\n";
    } else {
        out << "Model: " << model() << "\n";
        out << "Screen: " << screenSize() << " by " << screenSize() << "\n";
        out << "Firmware: " << (firmware().isEmpty() ? QStringLiteral("not known") : firmware()) << "\n";
        out << "Fans on the cooler: " << fanCount() << "\n";
        out << "Lighting: " << (hasLighting() ? "yes" : "no") << "\n\n";
        out << "CPU: " << m_readings.cpuTemperature << " C, highest today " << m_readings.cpuHighestToday << " C, load "
            << m_readings.cpuLoad << " per cent\n";
        out << "Liquid: " << m_readings.liquidTemperature << " C\n";
        out << "Pump: " << m_readings.pumpRpm << " rpm, " << m_readings.pumpPercent << " per cent\n";
        out << "Fans: " << m_readings.fanRpm << " rpm, " << m_readings.fanPercent << " per cent\n";
        if (m_readings.gpuTemperature >= 0) {
            out << "GPU: " << m_readings.gpuTemperature << " C\n";
        }
    }
    out << "\nFace: " << m_face << "\n";
    out << "Brightness: " << m_brightness << "\n";
    out << "Rotation: " << m_rotation << "\n";
    out << "Loomra OS mark: " << (m_showMark ? "on" : "off") << "\n";
    out << "Theme colours: " << (m_themeColours ? "on" : "off") << "\n";
    out << "Dim when idle: " << (m_dimWhenIdle ? "on" : "off") << "\n";
    out << "Warning: liquid above " << m_warnLiquidAbove << " C, CPU at its limit for " << m_warnCpuLimitSeconds << " s\n";
    out << "Mode: " << m_mode << "\n";
    out << "Fan curve: " << curveText(shownCurve(Channel::Fans)) << "\n";
    out << "Pump curve: " << curveText(shownCurve(Channel::Pump)) << "\n";
    out << "Stop the fans when cool: " << (m_stopFansWhenCool ? "on" : "off") << "\n";
    out << "Pump never below: " << m_pumpMinimum << " per cent\n";
    out << "In games: " << m_gameMode << "\n";
    const QString device = m_backend->report();
    if (!device.isEmpty()) {
        out << "\n" << device;
    }
    return text;
}

bool CoolerApp::saveReport(const QUrl &file)
{
    QFile out(file.toLocalFile());
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    const QByteArray bytes = reportText().toUtf8();
    return out.write(bytes) == bytes.size();
}
