#include "regionformat.h"
#include "regionlocale.h"
#include "timeformat.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QDBusConnection>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

class RegionFormatTest : public QObject
{
    Q_OBJECT

private:
    // As Settings writes it, then as the watcher would pass it on.
    static void write(const char *key, const QString &value, KConfig::WriteConfigFlags flags = KConfig::Normal)
    {
        auto config = KSharedConfig::openConfig(QStringLiteral("plasma-localerc"), KConfig::NoGlobals);
        KConfigGroup formats(config, QStringLiteral("Formats"));
        if (value.isEmpty()) {
            formats.deleteEntry(key);
        } else {
            formats.writeEntry(key, value, flags);
        }
        config->sync();
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        qunsetenv("LC_ALL");
        qunsetenv("LC_TIME");
        qunsetenv("LC_NUMERIC");
        qunsetenv("LC_MEASUREMENT");
        qputenv("LANG", "en_GB.UTF-8");
    }

    // RegionFormat passes a change on to this process's environment, so
    // each test starts from the session's own again.
    void init()
    {
        for (const char *key : {"LANG", "LC_TIME", "LC_NUMERIC", "LC_MONETARY", "LC_MEASUREMENT", "LC_PAPER"}) {
            write(key, {});
            qunsetenv(key);
        }
        qputenv("LANG", "en_GB.UTF-8");
    }

    void names()
    {
        QCOMPARE(RegionLocale::name(QStringLiteral("en_US.UTF-8")), QStringLiteral("en_US"));
        QCOMPARE(RegionLocale::name(QStringLiteral("de_DE.utf8@euro")), QStringLiteral("de_DE"));
        QCOMPARE(RegionLocale::name(QStringLiteral(" vi_VN ")), QStringLiteral("vi_VN"));
        QCOMPARE(RegionLocale::name(QStringLiteral("POSIX")), QStringLiteral("C"));
        QCOMPARE(RegionLocale::name(QString()), QString());
    }

    void systems_data()
    {
        QTest::addColumn<QString>("locale");
        QTest::addColumn<int>("system");
        QTest::newRow("US") << QStringLiteral("en_US.UTF-8") << int(QLocale::ImperialUSSystem);
        QTest::newRow("UK") << QStringLiteral("en_GB.UTF-8") << int(QLocale::ImperialUKSystem);
        QTest::newRow("Germany") << QStringLiteral("de_DE.UTF-8") << int(QLocale::MetricSystem);
        QTest::newRow("C") << QStringLiteral("C.UTF-8") << int(QLocale::MetricSystem);
        QTest::newRow("empty") << QString() << int(QLocale::MetricSystem);
    }

    void systems()
    {
        QFETCH(QString, locale);
        QFETCH(int, system);
        QCOMPARE(int(RegionLocale::systemFor(locale)), system);
    }

    void ranking()
    {
        const QString us = QStringLiteral("en_US.UTF-8");
        const QString uk = QStringLiteral("en_GB.UTF-8");
        QCOMPARE(RegionLocale::pick(us, uk, uk, uk, uk), QStringLiteral("en_US"));
        // Settings' choice wins over the one this session started with.
        QCOMPARE(RegionLocale::pick({}, us, uk, uk, uk), QStringLiteral("en_US"));
        QCOMPARE(RegionLocale::pick({}, {}, us, uk, uk), QStringLiteral("en_US"));
        QCOMPARE(RegionLocale::pick({}, {}, {}, us, uk), QStringLiteral("en_US"));
        QCOMPARE(RegionLocale::pick({}, QStringLiteral(" "), {}, {}, us), QStringLiteral("en_US"));
        QCOMPARE(RegionLocale::pick({}, {}, {}, {}, {}), QString());
    }

    // The reporter's two cases: UK English with US measurements, and UK
    // English with the US short date.
    void followsSettings()
    {
        write("LANG", QStringLiteral("en_GB.UTF-8"));
        RegionFormat region;
        QCOMPARE(region.time(), QStringLiteral("en_GB"));
        QVERIFY(!region.fahrenheit());
        QCOMPARE(QLocale(region.time()).dateFormat(QLocale::ShortFormat), QStringLiteral("dd/MM/yyyy"));

        QSignalSpy spy(&region, &RegionFormat::changed);
        write("LC_MEASUREMENT", QStringLiteral("en_US.UTF-8"));
        write("LC_TIME", QStringLiteral("en_US.UTF-8"));
        // What the watcher does when Settings writes.
        region.read();
        QCOMPARE(spy.count(), 1);
        QVERIFY(region.fahrenheit());
        QCOMPARE(region.measurement(), QStringLiteral("en_US"));
        QCOMPARE(QLocale(region.time()).dateFormat(QLocale::ShortFormat), QStringLiteral("M/d/yy"));
        QCOMPARE(region.numeric(), QStringLiteral("en_GB"));

        write("LC_MEASUREMENT", QStringLiteral("de_DE.UTF-8"));
        QVERIFY(!RegionFormat().fahrenheit());

        // What Settings chose reaches programs started from here.
        QCOMPARE(qEnvironmentVariable("LC_TIME"), QStringLiteral("en_US.UTF-8"));

        // Nothing in Settings: the session's own variables, LC_ before LANG.
        init();
        qputenv("LC_MEASUREMENT", "en_US.UTF-8");
        QVERIFY(RegionFormat().fahrenheit());
        qunsetenv("LC_MEASUREMENT");
        QVERIFY(!RegionFormat().fahrenheit());
    }

    // Settings' change reaches a running taskbar without signing out.
    void watcherHearsSettings()
    {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QSKIP("needs a session bus, as KConfigWatcher does");
        }
        write("LANG", QStringLiteral("en_GB.UTF-8"));
        RegionFormat region;
        TimeFormat clock;
        QVERIFY(!region.fahrenheit());
        QCOMPARE(clock.shortFormat(), QStringLiteral("HH:mm"));
        write("LC_MEASUREMENT", QStringLiteral("en_US.UTF-8"), KConfig::Notify);
        write("LC_TIME", QStringLiteral("en_US.UTF-8"), KConfig::Notify);
        QTRY_VERIFY(region.fahrenheit());
        QTRY_COMPARE(region.time(), QStringLiteral("en_US"));
        QTRY_VERIFY(clock.shortFormat().contains(QLatin1Char('a'), Qt::CaseInsensitive));
    }

    void paperAndEnvironment()
    {
        write("LANG", QStringLiteral("en_GB.UTF-8"));
        write("LC_PAPER", QStringLiteral("en_GB.UTF-8"));
        QVERIFY(!RegionLocale::letterPaper());
        write("LC_PAPER", QStringLiteral("fr_CA.UTF-8"));
        QVERIFY(RegionLocale::letterPaper());
        write("LC_PAPER", QStringLiteral("en_US.UTF-8"));
        QVERIFY(RegionLocale::letterPaper());

        // A program started from here gets what Settings chose.
        write("LC_TIME", QStringLiteral("en_US.UTF-8"));
        qputenv("LC_TIME", "en_GB.UTF-8");
        RegionLocale::applyToEnvironment();
        QCOMPARE(qEnvironmentVariable("LC_TIME"), QStringLiteral("en_US.UTF-8"));
        QCOMPARE(qEnvironmentVariable("LC_PAPER"), QStringLiteral("en_US.UTF-8"));
        qunsetenv("LC_TIME");
        qunsetenv("LC_PAPER");
        qputenv("LANG", "en_GB.UTF-8");

        qputenv("LC_ALL", "de_DE.UTF-8");
        QCOMPARE(RegionLocale::category(QStringLiteral("LC_TIME")), QStringLiteral("de_DE"));
        RegionLocale::applyToEnvironment();
        QVERIFY(qEnvironmentVariableIsEmpty("LC_TIME"));
        qunsetenv("LC_ALL");
    }

    void timeFormatFollowsRegion()
    {
        write("LANG", QStringLiteral("en_GB.UTF-8"));
        QCOMPARE(TimeFormat().shortFormat(), QStringLiteral("HH:mm"));
        write("LC_TIME", QStringLiteral("en_US.UTF-8"));
        QVERIFY(TimeFormat().shortFormat().contains(QLatin1Char('a'), Qt::CaseInsensitive));
    }
};

QTEST_GUILESS_MAIN(RegionFormatTest)
#include "regionformat_test.moc"
