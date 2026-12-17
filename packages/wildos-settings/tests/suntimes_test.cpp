#include "suntimes.h"

#include <QTest>

// Night light's sunset schedule: the times KWin's sums give for known
// places and days, and time zone cities read from tzdata's tables.
class SunTimesTest : public QObject
{
    Q_OBJECT

private:
    static void near(const QDateTime &got, int hour, int minute, int slackMinutes)
    {
        QVERIFY(got.isValid());
        const int diff = std::abs(got.time().msecsSinceStartOfDay() / 60000 - (hour * 60 + minute));
        if (diff > slackMinutes) {
            QFAIL(qPrintable(QStringLiteral("%1, wanted about %2:%3").arg(got.toString(), QString::number(hour), QString::number(minute))));
        }
    }

private Q_SLOTS:
    void london()
    {
        const QTimeZone zone("Europe/London");
        // Midsummer: sunset 21:21 BST, civil dawn 03:57.
        const QDateTime june(QDate(2026, 6, 21), QTime(12, 0), zone);
        near(SunTimes::transitionStart(june, zone, 51.5, -0.12, false), 21, 0, 15);
        near(SunTimes::transitionStart(june, zone, 51.5, -0.12, true), 3, 57, 10);
        // Midwinter: sunset 15:53 GMT, civil dawn 07:25.
        const QDateTime december(QDate(2026, 12, 21), QTime(12, 0), zone);
        near(SunTimes::transitionStart(december, zone, 51.5, -0.12, false), 15, 35, 15);
        near(SunTimes::transitionStart(december, zone, 51.5, -0.12, true), 7, 25, 10);
    }

    void polarNight()
    {
        // Tromsø has no sunrise in late December, so no evening either.
        const QTimeZone zone("Europe/Oslo");
        const QDateTime december(QDate(2026, 12, 21), QTime(12, 0), zone);
        QVERIFY(!SunTimes::transitionStart(december, zone, 69.65, 18.96, false).isValid());
    }

    void zoneTable()
    {
        const QString tab = QStringLiteral(
            "# comment\n"
            "GB,GG,IM,JE\t+513030-0000731\tEurope/London\n"
            "US\t+404251-0740023\tAmerica/New_York\tEastern (most areas)\n"
            "AU\t-3352+15113\tAustralia/Sydney\tNew South Wales (most areas)\n");
        const auto london = SunTimes::zonePlace(tab, QStringLiteral("Europe/London"));
        QVERIFY(london.found);
        QVERIFY(std::abs(london.latitude - 51.5083) < 0.001);
        QVERIFY(std::abs(london.longitude + 0.1253) < 0.001);
        const auto newYork = SunTimes::zonePlace(tab, QStringLiteral("America/New_York"));
        QVERIFY(std::abs(newYork.latitude - 40.7142) < 0.001);
        QVERIFY(std::abs(newYork.longitude + 74.0064) < 0.001);
        const auto sydney = SunTimes::zonePlace(tab, QStringLiteral("Australia/Sydney"));
        QVERIFY(std::abs(sydney.latitude + 33.8667) < 0.001);
        QVERIFY(std::abs(sydney.longitude - 151.2167) < 0.001);
        QVERIFY(!SunTimes::zonePlace(tab, QStringLiteral("Etc/UTC")).found);
    }
};

QTEST_GUILESS_MAIN(SunTimesTest)
#include "suntimes_test.moc"
