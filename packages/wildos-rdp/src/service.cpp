#include "service.h"
#include "client.h"
#include "rail.h"
#include "railwindow.h"

#include <QDBusConnection>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

#include <freerdp/rail.h>

Service::Service(Rail *rail, Client *client, QObject *parent)
    : QObject(parent)
    , m_rail(rail)
    , m_client(client)
{
    connect(rail, &Rail::windowShown, this, [this](quint32 id, const QString &title) { Q_EMIT WindowAdded(id, title); });
    connect(rail, &Rail::windowGone, this, [this](quint32 id) { Q_EMIT WindowRemoved(id); });
    connect(rail, &Rail::loadingVisible, this, [this](quint32 token, qint64 ms) { Q_EMIT LoadingShown(token, uint(ms)); });
    connect(rail, &Rail::closeStalled, this, [this](quint32 id, quint32 pid, const QString &program) { Q_EMIT CloseStalled(id, pid, program); });
    connect(rail, &Rail::loadingDetails, this, [this](quint32 token) { Q_EMIT DetailsRequested(token); });
    connect(rail, &Rail::loadingRetry, this, [this](quint32 token) { Q_EMIT RetryRequested(token); });
    connect(rail, &Rail::loadingFinished, this, [this](quint32 token, const QString &reason, quint32 id) { Q_EMIT LoadingFinished(token, reason, id); });
    connect(rail, &Rail::launchResult, this, [this](const QString &launch, const QString &result, const QString &reason, quint32 id, double seconds) {
        Q_EMIT LaunchResult(launch, result, reason, id, seconds);
    });
    connect(rail, &Rail::loadingDone, this, [this](quint64 key) { Q_EMIT LoadingWindowDone(key); });
    connect(rail, &Rail::launchAction, this, [this](const QString &launch, const QString &action) { Q_EMIT LaunchAction(launch, action); });
    connect(client, &Client::connected, this, [this] {
        m_connected = true;
        Q_EMIT Connected();
    });
    connect(client, &Client::finished, this, [this](const QString &error, bool authFailed) {
        m_connected = false;
        Q_EMIT Disconnected(error, authFailed);
    });
}

bool Service::registerOnBus()
{
    qDBusRegisterMetaType<StageTimes>();
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return false;
    }
    if (!bus.registerObject(QStringLiteral("/org/wildos/RemoteApp"), this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)) {
        return false;
    }
    // A second session (Windows' whole desktop, say) leaves the name to the
    // first; the agent talks to the one that has it.
    return bus.registerService(QStringLiteral("org.wildos.RemoteApp"));
}

uint Service::Prepare(const QString &appId, const QString &title, const QString &icon, const QString &program, uint delayMs)
{
    return m_rail->prepare(appId, title, icon, program, int(std::min(delayMs, 5000u)), QString(), LaunchProgress::Opening);
}

uint Service::PrepareLaunch(const QString &appId, const QString &title, const QString &icon, const QString &program, uint delayMs, const QString &launchId)
{
    // Asked for through a connection that is open: Windows is running and
    // signed in, and the app is being started.
    return m_rail->prepare(appId, title, icon, program, int(std::min(delayMs, 5000u)), launchId, LaunchProgress::Opening);
}

bool Service::LaunchStage(const QString &launchId, const QString &stage, double elapsed, double remaining, const StageTimes &expected)
{
    QHash<QString, double> times;
    for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
        times.insert(it.key(), it.value());
    }
    return m_rail->launchStage(launchId, LaunchProgress::stageOf(stage), elapsed, remaining, times);
}

bool Service::CancelLaunch(const QString &launchId)
{
    const quint32 token = m_rail->tokenOf(launchId);
    return token && m_rail->cancel(token, QStringLiteral("cancelled"));
}

void Service::SetWindowsState(const QString &state)
{
    m_rail->setWindowsState(state);
}

bool Service::Update(uint token, const QString &stage, const QString &reason, int percent, const QString &progress)
{
    return m_rail->update(token, stage, reason, std::clamp(percent, -1, 100), progress);
}

bool Service::Cancel(uint token)
{
    return m_rail->cancel(token, QStringLiteral("cancelled"));
}

void Service::SetWindowApp(qulonglong windowId, const QString &appId)
{
    m_rail->setWindowApp(quint32(windowId), appId);
}

void Service::CloseWindow(qulonglong windowId)
{
    m_client->sysCommand(quint32(windowId), SC_CLOSE);
}

QString Service::ShowListed(const QString &launchId, qulonglong windowId, const QString &guest)
{
    const QJsonObject view = m_rail->showListed(launchId, quint32(windowId), QJsonDocument::fromJson(guest.toUtf8()).object());
    return QString::fromUtf8(QJsonDocument(view).toJson(QJsonDocument::Compact));
}

bool Service::LaunchStuck(const QString &launchId, const QString &state)
{
    return m_rail->launchStuck(launchId, state);
}

void Service::Disconnect()
{
    m_client->stop();
}

QString Service::Status()
{
    QJsonArray windows;
    for (quint32 id : m_rail->windowIds()) {
        RailWindow *w = m_rail->window(id);
        windows.append(QJsonObject{{QStringLiteral("id"), qint64(id)}, {QStringLiteral("app"), w ? w->appId() : QString()},
                                   {QStringLiteral("visible"), w && w->isVisible()}});
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("connected"), m_connected},
                                                       {QStringLiteral("windows"), windows},
                                                       {QStringLiteral("launches"), m_rail->launchesJson()},
                                                       {QStringLiteral("idleMs"), m_rail->idleMs()},
                                                       {QStringLiteral("silentMs"), m_client->msSinceHeard()}})
                                 .toJson(QJsonDocument::Compact));
}

QString Service::Placements()
{
    return QString::fromUtf8(QJsonDocument(Rail::placements()).toJson(QJsonDocument::Compact));
}

void Service::SavePlacement(const QString &appId, double x, double y)
{
    m_rail->placementFrom(appId, QPoint(qRound(x), qRound(y)));
}

QString Service::TakePlacement(const QString &appId, double width, double height)
{
    return m_rail->takePlace(appId, qRound(width), qRound(height));
}

qulonglong Service::LoadingWindow(const QString &appId, int width, int height)
{
    return m_rail->loadingKey(appId, width, height);
}

void Service::Placed(const QString &key, double x, double y)
{
    bool ok = false;
    const quint64 k = key.toULongLong(&ok);
    if (ok && k) {
        m_rail->placed(k, QPoint(qRound(x), qRound(y)));
    }
}
