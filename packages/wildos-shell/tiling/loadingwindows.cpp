/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "loadingwindows.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QPointer>

namespace WildOS
{

namespace
{
const QString rdpService = QStringLiteral("org.wildos.RemoteApp");
const QString rdpPath = QStringLiteral("/org/wildos/RemoteApp");
const QString rdpInterface = QStringLiteral("org.wildos.RemoteApp");
constexpr qsizetype doneKept = 64;
}

LoadingWindows::LoadingWindows(const QDBusConnection &bus, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
    , m_watcher(new QDBusServiceWatcher(rdpService, bus, QDBusServiceWatcher::WatchForOwnerChange, this))
{
    m_bus.connect(rdpService, rdpPath, rdpInterface, QStringLiteral("LoadingWindowDone"), this, SLOT(done(qulonglong)));
    // wildos-rdp gone (it ended, or crashed mid-load) or replaced: its
    // windows go with it, and nothing is left waiting on an answer or a
    // done that cannot come.
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &oldOwner) {
        if (!oldOwner.isEmpty()) {
            releaseAll();
        }
    });
}

LoadingWindows::~LoadingWindows()
{
    m_bus.disconnect(rdpService, rdpPath, rdpInterface, QStringLiteral("LoadingWindowDone"), this, SLOT(done(qulonglong)));
}

bool LoadingWindows::windowsApp(const QString &appId)
{
    return appId.startsWith(QLatin1String("wildos-winmode-")) || appId.startsWith(QLatin1String("windows-"));
}

void LoadingWindows::ask(QObject *window, const QString &appId, const QSize &size)
{
    if (!window || !windowsApp(appId)) {
        return;
    }
    Hold &hold = m_holds[window];
    hold.serial = ++m_serial;
    hold.asking = true;
    hold.key = 0;
    QDBusMessage call = QDBusMessage::createMethodCall(rdpService, rdpPath, rdpInterface, QStringLiteral("LoadingWindow"));
    call.setArguments({appId, size.width(), size.height()});
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call, answerTimeoutMs), this);
    const quint64 serial = hold.serial;
    QPointer<QObject> guard(window);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, guard, window, serial] {
        watcher->deleteLater();
        const QDBusPendingReply<qulonglong> reply = *watcher;
        if (guard) {
            answered(window, serial, !reply.isError(), reply.isError() ? 0 : reply.value());
        }
    });
}

void LoadingWindows::answered(QObject *window, quint64 serial, bool ok, quint64 key)
{
    const auto it = m_holds.find(window);
    if (it == m_holds.end() || it->serial != serial || !it->asking) {
        return;
    }
    it->asking = false;
    it->key = ok && !m_done.contains(key) ? key : 0;
    if (!it->key) {
        m_holds.erase(it);
    }
    Q_EMIT changed();
}

bool LoadingWindows::holds(QObject *window) const
{
    const auto it = m_holds.constFind(window);
    return it != m_holds.constEnd() && (it->asking || it->key);
}

void LoadingWindows::forget(QObject *window)
{
    m_holds.remove(window);
}

void LoadingWindows::done(qulonglong key)
{
    if (!key) {
        return;
    }
    m_done.append(key);
    if (m_done.size() > doneKept) {
        m_done.removeFirst();
    }
    bool released = false;
    for (auto it = m_holds.begin(); it != m_holds.end();) {
        if (it->key == key) {
            it = m_holds.erase(it);
            released = true;
        } else {
            ++it;
        }
    }
    if (released) {
        Q_EMIT changed();
    }
}

void LoadingWindows::releaseAll()
{
    m_done.clear();
    if (m_holds.isEmpty()) {
        return;
    }
    m_holds.clear();
    Q_EMIT changed();
}

}
