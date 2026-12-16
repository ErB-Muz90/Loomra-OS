#pragma once

#include <QByteArray>
#include <QString>
#include <QtGlobal>

// wildos-rdp's own lines: each one on standard error (the connection log the
// agent keeps) with the time to the millisecond, and in the user's journal,
// where the agent's lines about the same launch are too. A line that names
// a launch (launch=<id>) or a window (window <hwnd>) carries it as a field,
// so one launch's whole story is one journalctl query away:
//
//   journalctl --user -t wildos-rdp LAUNCH_ID=<id>
namespace rdplog
{
// Takes over Qt's messages for the rest of the process.
void install();

// The line as it goes to the log: "2026-12-16T17:00:29.123 <text>".
QByteArray stamped(const QString &text, qint64 msecsSinceEpoch);

// The journal entry for a line, in journald's native datagram format.
QByteArray journalEntry(QtMsgType type, const QString &text);
}
