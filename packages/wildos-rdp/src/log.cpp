#include "log.h"

#include <QDateTime>
#include <QRegularExpression>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace
{
std::mutex lock;
int journal = -1;
sockaddr_un journalAddress = {};

void field(QByteArray &out, const char *name, const QByteArray &value)
{
    // The datagram format's simple form is one KEY=value per line; a value
    // with a line break in it would need the binary form, and nothing here
    // needs more than one line.
    QByteArray v = value;
    v.replace('\n', ' ');
    out += name;
    out += '=';
    out += v;
    out += '\n';
}

void handler(QtMsgType type, const QMessageLogContext &, const QString &text)
{
    const QByteArray line = rdplog::stamped(text, QDateTime::currentMSecsSinceEpoch());
    std::lock_guard guard(lock);
    fwrite(line.constData(), 1, size_t(line.size()), stderr);
    fflush(stderr);
    // FreeRDP's own lines and the per-order debug lines stay in the
    // connection log; the journal gets wildos-rdp's decisions.
    if (journal >= 0 && text.startsWith(QLatin1String("wildos-rdp"))) {
        const QByteArray entry = rdplog::journalEntry(type, text);
        (void)sendto(journal, entry.constData(), size_t(entry.size()), MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&journalAddress),
                     sizeof journalAddress);
    }
    if (type == QtFatalMsg) {
        abort();
    }
}
}

namespace rdplog
{
QByteArray stamped(const QString &text, qint64 msecsSinceEpoch)
{
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(msecsSinceEpoch);
    return at.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz ")).toUtf8() + text.toUtf8() + '\n';
}

QByteArray journalEntry(QtMsgType type, const QString &text)
{
    static const QRegularExpression launch(QStringLiteral("\\blaunch=([A-Za-z0-9_-]+)"));
    static const QRegularExpression window(QStringLiteral("\\bwindow ([0-9a-f]{8})\\b"));
    int priority = 6;
    switch (type) {
    case QtDebugMsg: priority = 7; break;
    case QtInfoMsg: priority = 6; break;
    case QtWarningMsg: priority = 4; break;
    case QtCriticalMsg: priority = 3; break;
    case QtFatalMsg: priority = 2; break;
    }
    QByteArray out;
    field(out, "MESSAGE", text.toUtf8());
    field(out, "PRIORITY", QByteArray::number(priority));
    field(out, "SYSLOG_IDENTIFIER", "wildos-rdp");
    if (const auto m = launch.match(text); m.hasMatch()) {
        field(out, "LAUNCH_ID", m.captured(1).toUtf8());
    }
    if (const auto m = window.match(text); m.hasMatch()) {
        field(out, "WINDOW", m.captured(1).toUtf8());
    }
    return out;
}

void install()
{
    journal = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (journal >= 0) {
        journalAddress.sun_family = AF_UNIX;
        const char path[] = "/run/systemd/journal/socket";
        static_assert(sizeof path <= sizeof journalAddress.sun_path);
        std::copy(std::begin(path), std::end(path), journalAddress.sun_path);
    }
    qInstallMessageHandler(handler);
}
}
