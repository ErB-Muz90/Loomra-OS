// Windows mode's launch records and connection log as a report shows them
// (#237).

#include "winmodelog.h"

#include <QTest>

class WinmodeLogTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void lastLineOfEachLaunchCounts()
    {
        const QByteArray jsonl =
            "{\"launch\": \"aa\", \"name\": \"Word\", \"from\": \"stopped\", \"via\": \"new connection\", \"result\": \"failed\", "
            "\"reason\": \"hidden\", \"ended\": 20.1, \"at\": \"2026-12-17T09:00:00\"}\n"
            "{\"launch\": \"bb\", \"name\": \"Excel\", \"from\": \"saved\", \"via\": \"new connection\", \"result\": \"failed\", "
            "\"reason\": \"out_of_memory\", \"failed_stage\": \"starting\", \"error\": \"Cannot allocate memory\", "
            "\"message\": \"Windows couldn't start.\", \"ended\": 3.5, \"at\": \"2026-12-17T09:01:00\"}\n"
            "not json\n"
            "{\"launch\": \"aa\", \"name\": \"Word\", \"from\": \"stopped\", \"via\": \"new connection\", \"result\": \"visible\", "
            "\"first_window\": 31.2, \"at\": \"2026-12-17T09:00:31\"}\n"
            "{\"launch\": \"cc\", \"name\": \"Paint\", \"from\": \"running\", \"via\": \"session\", \"result\": \"failed\", "
            "\"reason\": \"cancelled\", \"ended\": 2, \"at\": \"2026-12-17T09:02:00\"}\n";
        QStringList failed;
        const QStringList lines = WinmodeLog::launches(jsonl, 20, &failed).split(QLatin1Char('\n'));
        QCOMPARE(lines.size(), 3);
        QCOMPARE(lines.at(0), QStringLiteral("2026-12-17T09:01:00  bb  Excel  from saved via new connection  failed (out_of_memory at starting) "
                                             "after 3.5 s; error: Cannot allocate memory; said: Windows couldn't start."));
        QVERIFY(lines.at(1).endsWith(QStringLiteral("opened in 31.2 s")));
        QCOMPARE(failed, QStringList{QStringLiteral("bb")});
        QCOMPARE(WinmodeLog::launches(jsonl, 1).count(QLatin1Char('\n')), 0);
    }

    void passwordsNeverLeave()
    {
        QCOMPARE(WinmodeLog::tail("one\ntwo /p:hunter2 three\n{\"password\": \"x y\"}\n\n", 2),
                 QStringLiteral("two /p:[password] three\n{\"password\": \"[password] y\"}"));
    }
};

QTEST_GUILESS_MAIN(WinmodeLogTest)
#include "winmodelog_test.moc"
