#include "updaterestart.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <unistd.h>

// Which browsers an update restart nobody stopped closes, how it opens
// them again, and when the list of them is handed back (#232).
class UpdateRestartTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    void process(const QString &pid, const QList<QByteArray> &args, const QByteArray &cgroup = "0::/user.slice/app-brave.scope\n")
    {
        const QString dir = m_dir.filePath(QStringLiteral("proc/") + pid);
        QVERIFY(QDir().mkpath(dir));
        QFile cmdline(dir + QStringLiteral("/cmdline"));
        QVERIFY(cmdline.open(QIODevice::WriteOnly));
        for (const QByteArray &arg : args) {
            cmdline.write(arg);
            cmdline.write("\0", 1);
        }
        QFile group(dir + QStringLiteral("/cgroup"));
        QVERIFY(group.open(QIODevice::WriteOnly));
        group.write(cgroup);
    }

private Q_SLOTS:
    void findsMainProcessesOnly()
    {
        process(QStringLiteral("100"), {"/opt/brave.com/brave/brave", "--ozone-platform=wayland", "https://example.com"});
        // A renderer that rewrote its command line into one string.
        process(QStringLiteral("101"), {"/opt/brave.com/brave/brave --type=renderer --lang=en-GB"});
        process(QStringLiteral("102"), {"/opt/brave.com/brave/brave", "--type=zygote"});
        process(QStringLiteral("103"), {"/usr/bin/kate", "notes.txt"});
        process(QStringLiteral("104"), {"/opt/google/chrome/chrome", "--profile-directory=Work", "--restore-last-session"});
        process(QStringLiteral("105"), {"/app/brave/brave"}, "0::/user.slice/user-1000.slice/user@1000.service/app.slice/app-flatpak-com.brave.Browser-4242.scope\n");
        process(QStringLiteral("self"), {"/opt/brave.com/brave/brave"});
        QVERIFY(QDir().mkpath(m_dir.filePath(QStringLiteral("proc/106"))));

        QList<UpdateRestart::Browser> found = UpdateRestart::browsers(m_dir.filePath(QStringLiteral("proc")), ::getuid());
        std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.pid < b.pid; });
        QCOMPARE(found.size(), 3);
        QCOMPARE(found.at(0).pid, 100);
        QCOMPARE(found.at(0).reopen,
                 QStringList({QStringLiteral("/opt/brave.com/brave/brave"), QStringLiteral("--ozone-platform=wayland"), QStringLiteral("--restore-last-session")}));
        QCOMPARE(found.at(1).pid, 104);
        QCOMPARE(found.at(1).reopen,
                 QStringList({QStringLiteral("/opt/google/chrome/chrome"), QStringLiteral("--profile-directory=Work"), QStringLiteral("--restore-last-session")}));
        QCOMPARE(found.at(2).pid, 105);
        QCOMPARE(found.at(2).reopen,
                 QStringList({QStringLiteral("flatpak"), QStringLiteral("run"), QStringLiteral("com.brave.Browser"), QStringLiteral("--restore-last-session")}));

        QVERIFY(UpdateRestart::browsers(m_dir.filePath(QStringLiteral("proc")), ::getuid() + 1).isEmpty());
    }

    void reopenWaitsForTheRestart()
    {
        const QString path = m_dir.filePath(QStringLiteral("state/wildos/reopen-after-update"));
        const QList<QStringList> commands{{QStringLiteral("/opt/brave.com/brave/brave"), QStringLiteral("--restore-last-session")}};
        QVERIFY(UpdateRestart::saveReopen(path, commands));

        // Noted after this boot began: the restart is still to come.
        QVERIFY(UpdateRestart::takeReopen(path, QDateTime::currentDateTime().addSecs(-60)).isEmpty());
        QVERIFY(QFile::exists(path));

        // Noted before it: handed back once.
        QCOMPARE(UpdateRestart::takeReopen(path, QDateTime::currentDateTime().addSecs(60)), commands);
        QVERIFY(!QFile::exists(path));
        QVERIFY(UpdateRestart::takeReopen(path, QDateTime::currentDateTime().addSecs(60)).isEmpty());

        // The restart failed: handed back at once.
        QVERIFY(UpdateRestart::saveReopen(path, commands));
        QCOMPARE(UpdateRestart::takeReopen(path, {}), commands);
    }

    void ignoresJunk()
    {
        const QString path = m_dir.filePath(QStringLiteral("junk"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[[\"\"], [], \"brave\", {\"a\": 1}]");
        f.close();
        QVERIFY(UpdateRestart::takeReopen(path, {}).isEmpty());
    }
};

QTEST_GUILESS_MAIN(UpdateRestartTest)
#include "updaterestart_test.moc"
