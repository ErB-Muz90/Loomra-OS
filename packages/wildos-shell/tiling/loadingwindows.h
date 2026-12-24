/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QDBusConnection>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSize>

class QDBusServiceWatcher;

namespace WildOS
{

// A Windows app opens in a loading window that wildos-rdp later hands to
// the app itself: the same window, so nothing KWin sees about it changes
// when loading ends. While it loads it is a splash in the middle of the
// screen, not a window of the layout; once the app has it, it joins like
// any other window.
//
// wildos-rdp knows which of its windows are loading. Each Windows app
// window is asked about as it maps (LoadingWindow on org.wildos.RemoteApp,
// by app id and size) and held out of the layout until the answer comes;
// a loading window stays out until LoadingWindowDone names it. Anything
// that goes wrong lets the window in: no answer, an error, an older
// wildos-rdp without the call, or wildos-rdp leaving the bus.
class LoadingWindows : public QObject
{
    Q_OBJECT

public:
    explicit LoadingWindows(const QDBusConnection &bus, QObject *parent = nullptr);
    ~LoadingWindows() override;

    // Windows mode's app ids, as wildos-rdp names its windows.
    static bool windowsApp(const QString &appId);

    // Asks about a window that has just mapped. Held from now until the
    // answer, so the layout never takes a loading window in first.
    void ask(QObject *window, const QString &appId, const QSize &size);
    bool holds(QObject *window) const;
    void forget(QObject *window);

    // How long an answer is waited for before the window is let in.
    static constexpr int answerTimeoutMs = 1500;

Q_SIGNALS:
    // A window is held or let go: the layouts need another look.
    void changed();

private Q_SLOTS:
    void done(qulonglong key);

private:
    void answered(QObject *window, quint64 serial, bool ok, quint64 key);
    void releaseAll();

    struct Hold {
        // Which question the answer is for; a window asked again ignores
        // the first answer.
        quint64 serial = 0;
        bool asking = false;
        // wildos-rdp's key for the loading window; 0 when not loading.
        quint64 key = 0;
    };

    QDBusConnection m_bus;
    QDBusServiceWatcher *m_watcher;
    QHash<QObject *, Hold> m_holds;
    // Keys already done, in case a done comes before the answer naming it.
    QList<quint64> m_done;
    quint64 m_serial = 0;
};

}
