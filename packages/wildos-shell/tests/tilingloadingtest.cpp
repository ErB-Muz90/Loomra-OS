/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

// Arranged desktops and Windows apps' loading windows, against a stand-in
// for wildos-rdp's org.wildos.RemoteApp on a bus of the test's own
// (run under dbus-run-session). The stand-in has a connection of its own,
// so every call and signal goes through the bus as wildos-rdp's do.

#include "loadingwindows.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QSignalSpy>
#include <QTest>

using WildOS::LoadingWindows;

class FakeRemoteApp : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wildos.RemoteApp")

public:
    // App id to the key its loading window has; missing means not loading.
    QHash<QString, qulonglong> loading;
    bool silent = false;
    int asked = 0;

public Q_SLOTS:
    qulonglong LoadingWindow(const QString &appId, int width, int height)
    {
        Q_UNUSED(width)
        Q_UNUSED(height)
        ++asked;
        if (silent) {
            setDelayedReply(true);
            return 0;
        }
        return loading.value(appId);
    }

Q_SIGNALS:
    void LoadingWindowDone(qulonglong key);
};

class TilingLoadingTest : public QObject
{
    Q_OBJECT

    const QString service = QStringLiteral("org.wildos.RemoteApp");
    QDBusConnection rdpBus = QDBusConnection(QString());
    FakeRemoteApp *rdp = nullptr;

    void startRdp()
    {
        static int n = 0;
        rdpBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("rdp%1").arg(++n));
        QVERIFY(rdpBus.isConnected());
        rdp = new FakeRemoteApp;
        QVERIFY(rdpBus.registerObject(QStringLiteral("/org/wildos/RemoteApp"), rdp, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        QVERIFY(rdpBus.registerService(service));
    }

    void stopRdp()
    {
        if (!rdp) {
            return;
        }
        rdpBus.unregisterService(service);
        rdpBus.unregisterObject(QStringLiteral("/org/wildos/RemoteApp"));
        const QString name = rdpBus.name();
        rdpBus = QDBusConnection(QString());
        QDBusConnection::disconnectFromBus(name);
        delete rdp;
        rdp = nullptr;
    }

    void done(qulonglong key)
    {
        Q_EMIT rdp->LoadingWindowDone(key);
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QSKIP("no session bus; run under dbus-run-session");
        }
    }

    void init()
    {
        startRdp();
    }

    void cleanup()
    {
        stopRdp();
    }

    // The loading window stays out from the moment it shows until wildos-rdp
    // says the app has it, then joins.
    void heldUntilDone()
    {
        rdp->loading.insert(QStringLiteral("wildos-winmode-word"), 7);
        LoadingWindows lw(QDBusConnection::sessionBus());
        QSignalSpy changed(&lw, &LoadingWindows::changed);
        QObject window;
        lw.ask(&window, QStringLiteral("wildos-winmode-word"), QSize(1100, 720));
        QVERIFY(lw.holds(&window));
        QTRY_COMPARE(changed.size(), 1);
        QVERIFY(lw.holds(&window));
        done(8);
        QTest::qWait(100);
        QVERIFY(lw.holds(&window));
        done(7);
        QTRY_VERIFY(!lw.holds(&window));
        QCOMPARE(changed.size(), 2);
    }

    // A Windows app window that is not loading joins as soon as the answer
    // comes; any other window is never asked about.
    void notLoadingJoins()
    {
        LoadingWindows lw(QDBusConnection::sessionBus());
        QObject app;
        QObject other;
        lw.ask(&app, QStringLiteral("windows-app"), QSize(800, 600));
        lw.ask(&other, QStringLiteral("org.kde.dolphin"), QSize(800, 600));
        QVERIFY(lw.holds(&app));
        QVERIFY(!lw.holds(&other));
        QTRY_VERIFY(!lw.holds(&app));
        QCOMPARE(rdp->asked, 1);
    }

    // Two launches at once: each window waits for its own done.
    void twoLaunches()
    {
        rdp->loading.insert(QStringLiteral("wildos-winmode-word"), 3);
        rdp->loading.insert(QStringLiteral("wildos-winmode-excel"), 4);
        LoadingWindows lw(QDBusConnection::sessionBus());
        QObject word;
        QObject excel;
        QSignalSpy changed(&lw, &LoadingWindows::changed);
        lw.ask(&word, QStringLiteral("wildos-winmode-word"), QSize(1100, 720));
        lw.ask(&excel, QStringLiteral("wildos-winmode-excel"), QSize(1100, 720));
        QTRY_COMPARE(changed.size(), 2);
        done(4);
        QTRY_VERIFY(!lw.holds(&excel));
        QVERIFY(lw.holds(&word));
        done(3);
        QTRY_VERIFY(!lw.holds(&word));
    }

    // wildos-rdp crashing mid-load leaves nothing held.
    void rdpGoneReleases()
    {
        rdp->loading.insert(QStringLiteral("wildos-winmode-word"), 5);
        LoadingWindows lw(QDBusConnection::sessionBus());
        QSignalSpy changed(&lw, &LoadingWindows::changed);
        QObject window;
        lw.ask(&window, QStringLiteral("wildos-winmode-word"), QSize(1100, 720));
        QTRY_COMPARE(changed.size(), 1);
        QVERIFY(lw.holds(&window));
        stopRdp();
        QTRY_VERIFY(!lw.holds(&window));
    }

    // No wildos-rdp on the bus, or one that never answers: the window joins.
    void noAnswerJoins()
    {
        stopRdp();
        LoadingWindows lw(QDBusConnection::sessionBus());
        QObject window;
        lw.ask(&window, QStringLiteral("wildos-winmode-word"), QSize(1100, 720));
        QTRY_VERIFY(!lw.holds(&window));

        startRdp();
        rdp->silent = true;
        QObject hung;
        lw.ask(&hung, QStringLiteral("wildos-winmode-word"), QSize(1100, 720));
        QTest::qWait(LoadingWindows::answerTimeoutMs / 2);
        QVERIFY(lw.holds(&hung));
        QTRY_VERIFY_WITH_TIMEOUT(!lw.holds(&hung), LoadingWindows::answerTimeoutMs * 2);
    }

    // A done that overtakes its answer still counts.
    void doneBeforeAnswer()
    {
        rdp->loading.insert(QStringLiteral("wildos-winmode-word"), 9);
        LoadingWindows lw(QDBusConnection::sessionBus());
        QSignalSpy changed(&lw, &LoadingWindows::changed);
        done(9);
        QTest::qWait(100);
        QObject window;
        lw.ask(&window, QStringLiteral("wildos-winmode-word"), QSize(1100, 720));
        QTRY_COMPARE(changed.size(), 1);
        QVERIFY(!lw.holds(&window));
    }

    // A window closed while held is simply gone, its late answer ignored.
    void forgottenWhileAsking()
    {
        rdp->loading.insert(QStringLiteral("wildos-winmode-word"), 2);
        LoadingWindows lw(QDBusConnection::sessionBus());
        QSignalSpy changed(&lw, &LoadingWindows::changed);
        auto *window = new QObject;
        lw.ask(window, QStringLiteral("wildos-winmode-word"), QSize(1100, 720));
        lw.forget(window);
        delete window;
        QTest::qWait(200);
        QCOMPARE(changed.size(), 0);
        QObject other;
        QVERIFY(!lw.holds(&other));
    }
};

QTEST_GUILESS_MAIN(TilingLoadingTest)
#include "tilingloadingtest.moc"
