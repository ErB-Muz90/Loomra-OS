#include "launchprogress.h"
#include "log.h"

#include <QDateTime>
#include <QTest>

namespace
{
QHash<QString, QByteArray> fields(const QByteArray &entry)
{
    QHash<QString, QByteArray> out;
    for (const QByteArray &line : entry.split('\n')) {
        const qsizetype eq = line.indexOf('=');
        if (eq > 0) {
            out.insert(QString::fromLatin1(line.left(eq)), line.mid(eq + 1));
        }
    }
    return out;
}
}

class LaunchTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void stageIds()
    {
        for (int i = LaunchProgress::Starting; i <= LaunchProgress::Almost; ++i) {
            const auto stage = LaunchProgress::Stage(i);
            QCOMPARE(LaunchProgress::stageOf(LaunchProgress::idOf(stage)), stage);
        }
        QCOMPARE(LaunchProgress::stageOf(QStringLiteral("nonsense")), LaunchProgress::Unknown);
        QCOMPARE(LaunchProgress::stageOf(QStringLiteral("signing_in")), LaunchProgress::SigningIn);
    }

    void neverBack()
    {
        LaunchProgress p;
        p.begin(0);
        QCOMPARE(p.stage(), LaunchProgress::Unknown);
        QVERIFY(p.advance(LaunchProgress::SigningIn, 100));
        QVERIFY(!p.advance(LaunchProgress::Starting, 200));
        p.update(LaunchProgress::Preparing, 3, -1, {}, 300);
        QCOMPARE(p.stage(), LaunchProgress::SigningIn);
        QCOMPARE(p.inStage(1100), 1.0);
        // An app hiding its first window is the one way back.
        QVERIFY(p.advance(LaunchProgress::Almost, 2000));
        p.reopen(2500);
        QCOMPARE(p.stage(), LaunchProgress::Opening);
        QCOMPARE(p.inStage(2500), 0.0);
        // Started afresh (a stuck copy ended first): opening's clock starts
        // again even when it was opening already.
        p.startAgain(4000);
        QCOMPARE(p.stage(), LaunchProgress::Opening);
        QCOMPARE(p.inStage(4500), 0.5);
    }

    void slowOnlyPastUsual()
    {
        LaunchProgress p;
        p.begin(0, LaunchProgress::Starting);
        // Nothing learned: a cold start is not slow at 60 s.
        QVERIFY(!p.slow(60000));
        QVERIFY(p.slow(90000));
        // Learned 40 s: slow from 1.5 x 40 + 3 = 63 s in the stage.
        p.update(LaunchProgress::Starting, 0, 45, {{QStringLiteral("starting"), 40}}, 0);
        QVERIFY(!p.slow(62000));
        QVERIFY(p.slow(63000));
        // A new stage starts its own clock.
        p.update(LaunchProgress::SigningIn, 64, 2, {{QStringLiteral("signing_in"), 1.7}}, 64000);
        QVERIFY(!p.slow(64000 + 5000));
        QVERIFY(p.slow(64000 + 5600));
    }

    void clickFromAgent()
    {
        LaunchProgress p;
        // wildos-rdp heard of the launch 0.3 s after the click.
        p.begin(10000);
        p.update(LaunchProgress::Starting, 0.5, -1, {}, 10200);
        QCOMPARE(p.sinceClick(10200), 0.5);
        // Later updates do not move the click.
        p.update(LaunchProgress::Preparing, 99, -1, {}, 11000);
        QCOMPARE(p.sinceClick(11000), 1.3);
    }

    void remainingNeverBelowZero()
    {
        LaunchProgress p;
        p.begin(0);
        QCOMPARE(p.remaining(0), -1);
        QCOMPARE(p.percent(0), -1);
        p.update(LaunchProgress::Starting, 0, 10, {}, 0);
        QCOMPARE(p.remaining(0), 10);
        QCOMPARE(p.remaining(4500), 6);
        QCOMPARE(p.percent(5000), 50);
        QCOMPARE(p.remaining(9500), -1);
        QCOMPARE(p.remaining(30000), -1);
        // Past the estimate it holds short of done.
        QCOMPARE(p.percent(30000), 95);
    }

    void deadlines()
    {
        LaunchProgress p;
        p.begin(0, LaunchProgress::Opening);
        // Nothing learned: a minute for an app to start.
        QCOMPARE(p.deadline(), qint64(60000));
        // Usually 4 s in all: half a minute past it.
        p.update(LaunchProgress::Opening, 0, 4, {}, 0);
        QCOMPARE(p.deadline(), qint64(34000));
        // A cold boot usually 50 s: twice that.
        LaunchProgress cold;
        cold.begin(0, LaunchProgress::Starting);
        cold.update(LaunchProgress::Starting, 0, 50, {{QStringLiteral("opening"), 3}}, 0);
        QCOMPARE(cold.deadline(), qint64(100000));
        // Reaching the app late still leaves the app its own time.
        cold.update(LaunchProgress::Opening, 95, -1, {}, 95000);
        QCOMPARE(cold.deadline(), qint64(95000 + 33000));
    }

    void stampedLine()
    {
        const qint64 at = QDateTime(QDate(2026, 12, 16), QTime(17, 0, 29, 123)).toMSecsSinceEpoch();
        QCOMPARE(rdplog::stamped(QStringLiteral("wildos-rdp: hello"), at), QByteArray("2026-12-16T17:00:29.123 wildos-rdp: hello\n"));
    }

    void journalFields()
    {
        const auto f = fields(rdplog::journalEntry(QtInfoMsg, QStringLiteral("wildos-rdp: window 0008004e [firefox.exe] is hidden; launch=a1b2c3")));
        QCOMPARE(f.value(QStringLiteral("SYSLOG_IDENTIFIER")), QByteArray("wildos-rdp"));
        QCOMPARE(f.value(QStringLiteral("LAUNCH_ID")), QByteArray("a1b2c3"));
        QCOMPARE(f.value(QStringLiteral("WINDOW")), QByteArray("0008004e"));
        QCOMPARE(f.value(QStringLiteral("PRIORITY")), QByteArray("6"));
        const auto w = fields(rdplog::journalEntry(QtWarningMsg, QStringLiteral("wildos-rdp: two\nlines")));
        QCOMPARE(w.value(QStringLiteral("MESSAGE")), QByteArray("wildos-rdp: two lines"));
        QCOMPARE(w.value(QStringLiteral("PRIORITY")), QByteArray("4"));
        QVERIFY(!w.contains(QStringLiteral("LAUNCH_ID")));
    }
};

QTEST_GUILESS_MAIN(LaunchTest)
#include "launch-test.moc"
