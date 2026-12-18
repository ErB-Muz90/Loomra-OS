#include "runcheck.h"

#include <QFile>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QTest>

#include <sys/statvfs.h>

class RunCheckTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    QString write(const QString &name, const QByteArray &bytes)
    {
        const QString path = m_dir.filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            qFatal("cannot write %s", qPrintable(path));
        }
        file.write(bytes);
        return path;
    }

private Q_SLOTS:
    void kinds()
    {
        QCOMPARE(RunCheck::kind(write(QStringLiteral("a.sh"), "#!/bin/sh\necho hi\n")), RunCheck::Kind::Script);
        QCOMPARE(RunCheck::kind(write(QStringLiteral("install.sh"), "echo no shebang\n")), RunCheck::Kind::Script);
        QCOMPARE(RunCheck::kind(write(QStringLiteral("notes.txt"), "echo no shebang\n")), RunCheck::Kind::None);
        QCOMPARE(RunCheck::kind(write(QStringLiteral("binary.run"), QByteArray("abc\0def", 7))), RunCheck::Kind::None);
        QByteArray gog = "#!/bin/sh\n# This script was generated using Makeself 2.4.0\n";
        gog += QByteArray(30000, '#') + '\n' + QByteArray("\x1f\x8b\x08\0payload", 11);
        QCOMPARE(RunCheck::kind(write(QStringLiteral("gog_game_1.0.sh"), gog)), RunCheck::Kind::Installer);
        QCOMPARE(RunCheck::kind(write(QStringLiteral("nvidia.run"), "#!/bin/sh\n# makeself header\n")), RunCheck::Kind::Installer);
        QByteArray elf("\x7f" "ELF\x02\x01\x01", 7);
        elf += QByteArray(11, '\0') + QByteArray("\x3e\x00", 2) + QByteArray(40, '\0');
        const QString program = write(QStringLiteral("game"), elf);
        QCOMPARE(RunCheck::kind(program), RunCheck::Kind::Program);
        QCOMPARE(RunCheck::elfMachine(program), quint16(62));
        QCOMPARE(RunCheck::kind(m_dir.filePath(QStringLiteral("missing.sh"))), RunCheck::Kind::None);
    }

    void commands()
    {
        const QString plain = write(QStringLiteral("plain.sh"), "echo hi\n");
        QCOMPARE(RunCheck::scriptCommand(plain), (QStringList{QStringLiteral("/bin/sh"), plain}));
        const QString flags = write(QStringLiteral("flags.sh"), "#!/bin/sh -e  \necho hi\n");
        QCOMPARE(RunCheck::scriptCommand(flags), (QStringList{QStringLiteral("/bin/sh"), QStringLiteral("-e"), flags}));
        const QString env = write(QStringLiteral("env.sh"), "#! /usr/bin/env bash\n");
        QCOMPARE(RunCheck::scriptCommand(env), (QStringList{QStringLiteral("/usr/bin/env"), QStringLiteral("bash"), env}));
        QVERIFY(RunCheck::missingProgram(RunCheck::scriptCommand(env)).isEmpty());
        const QString odd = write(QStringLiteral("odd.sh"), "#!/opt/nowhere/bin/bash\n");
        QCOMPARE(RunCheck::scriptCommand(odd).constFirst(), QStandardPaths::findExecutable(QStringLiteral("bash")));
        const QString gone = write(QStringLiteral("gone.sh"), "#!/usr/bin/env no-such-shell-here\n");
        QCOMPARE(RunCheck::missingProgram(RunCheck::scriptCommand(gone)), QStringLiteral("no-such-shell-here"));
        const QString gone2 = write(QStringLiteral("gone2.sh"), "#!/opt/nowhere/python9\n");
        QCOMPARE(RunCheck::missingProgram(RunCheck::scriptCommand(gone2)), QStringLiteral("python9"));
    }

    void hosts()
    {
        QCOMPARE(RunCheck::hostOf(QStringLiteral("https://www.gog.com/downloads/game.sh")), QStringLiteral("gog.com"));
        QCOMPARE(RunCheck::hostOf(QStringLiteral("https://cdn.example.org:8443/x")), QStringLiteral("cdn.example.org"));
        QVERIFY(RunCheck::hostOf(QStringLiteral("file:///home/me/x.sh")).isEmpty());
        QVERIFY(RunCheck::hostOf(QString()).isEmpty());
    }

    void places()
    {
        const QString path = write(QStringLiteral("here.sh"), "#!/bin/sh\n");
        struct statvfs drive {};
        if (::statvfs(QFile::encodeName(path).constData(), &drive) != 0 || (drive.f_flag & ST_NOEXEC)) {
            QSKIP("the test folder is on a noexec drive");
        }
        QCOMPARE(RunCheck::place(path, m_dir.path()), RunCheck::Place::Runs);
    }
};

QTEST_GUILESS_MAIN(RunCheckTest)
#include "runcheck_test.moc"
