#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

// Windows mode's own records for a report about it (#237): the agent's
// launches.jsonl and wildos-rdp's connection.log, both in
// ~/.local/share/wildos/winmode. Plain QtCore, so the tests use it as it is.
namespace WinmodeLog
{
// The last `count` launches, oldest first, one line each: when, the app,
// where Windows was, how it ended and why ("failed (out_of_memory at
// starting)") with the error and the sentence shown. Only the last line of
// each launch id counts, as in wildos-winmode's launchlog.read. The ids of
// the failed ones, newest first, go to `failed`.
QString launches(const QByteArray &jsonl, int count, QStringList *failed = nullptr);

// The last `count` lines of a connection log, with any password taken out.
QString tail(const QByteArray &log, int count);

// "/p:secret" and "password": "secret" with the secret replaced. Nothing
// writes a password into these files; this keeps it that way in a report.
QString withoutPasswords(const QString &text);
}
