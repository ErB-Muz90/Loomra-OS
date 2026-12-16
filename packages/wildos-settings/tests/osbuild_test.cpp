#include "osbuild.h"

#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

// About's OS build against made-up dpkg status files: the highest +r among
// installed wildos-* packages, whatever order the fields come in.
class OsBuildTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_tmp;

    QString status(const QByteArray &text)
    {
        const QString path = m_tmp.filePath(QStringLiteral("status"));
        QFile file(path);
        file.open(QIODevice::WriteOnly | QIODevice::Truncate);
        file.write(text);
        return path;
    }

private Q_SLOTS:
    void versions()
    {
        QCOMPARE(OsBuild::ofVersion(QStringLiteral("0.1.56+r1612")), 1612);
        QCOMPARE(OsBuild::ofVersion(QStringLiteral("1:2.0+r7~bpo1")), 7);
        QCOMPARE(OsBuild::ofVersion(QStringLiteral("0.1.56")), 0);
        QCOMPARE(OsBuild::ofVersion(QString()), 0);
    }

    void highestInstalled()
    {
        const QString path = status(
            "Package: wildos-files\n"
            "Status: install ok installed\n"
            "Version: 0.1.56+r1612\n"
            "Description: Files\n"
            " Package: wildos-fake\n"
            " Version: 9.9+r9999\n"
            "\n"
            "Package: firefox-esr\n"
            "Status: install ok installed\n"
            "Version: 140.0+r9000\n"
            "\n"
            "Version: 0.1.213+r1613\n"
            "Status: install ok installed\n"
            "Package: wildos-settings\n"
            "\n"
            "Package: wildos-old\n"
            "Status: deinstall ok config-files\n"
            "Version: 0.1.0+r5000\n"
            "\n"
            "Package: wildos-proton\n"
            "Status: install ok installed\n"
            "Version: 0.2.0+r844");
        QCOMPARE(OsBuild::installed(path), 1613);
    }

    void localBuildsOnly()
    {
        QCOMPARE(OsBuild::installed(status("Package: wildos-files\nStatus: install ok installed\nVersion: 0.1.56\n")), 0);
    }

    void noFile()
    {
        QCOMPARE(OsBuild::installed(m_tmp.filePath(QStringLiteral("missing"))), 0);
    }

    // The real one, when this machine has dpkg: whatever it says, it must
    // agree with dpkg-query.
    void thisComputer()
    {
        if (!QFile::exists(QStringLiteral("/var/lib/dpkg/status"))) {
            QSKIP("no dpkg here");
        }
        QProcess query;
        query.start(QStringLiteral("dpkg-query"), {QStringLiteral("-W"), QStringLiteral("-f=${Status}\t${Version}\n"), QStringLiteral("wildos-*")});
        if (!query.waitForFinished(5000)) {
            QSKIP("no dpkg-query here");
        }
        int expected = 0;
        for (const QString &line : QString::fromUtf8(query.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            if (line.section(QLatin1Char('\t'), 0, 0).endsWith(QLatin1String(" installed"))) {
                expected = std::max(expected, OsBuild::ofVersion(line.section(QLatin1Char('\t'), 1)));
            }
        }
        QCOMPARE(OsBuild::installed(), expected);
    }
};

QTEST_GUILESS_MAIN(OsBuildTest)
#include "osbuild_test.moc"
