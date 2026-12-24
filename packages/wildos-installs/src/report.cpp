// wildos-installs-report: how Loomra OS's shell helpers (graphics driver,
// 32-bit support, printer drivers, codecs) put an install on the card.
// It never fails the script calling it: with the service missing it warns
// and exits 0 (except ask, which has no answer to give).

#include "types.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QProcess>
#include <QTextStream>

#include <cstdio>
#include <limits>
#include <unistd.h>

namespace
{
const QString service = QStringLiteral("org.wildos.Installs");
const QString path = QStringLiteral("/org/wildos/Installs");
const QString iface = QStringLiteral("org.wildos.Installs1");

int usage()
{
    QTextStream(stderr) << "Usage:\n"
                           "  wildos-installs-report begin [OPTIONS]          prints the new install's id\n"
                           "  wildos-installs-report update ID [OPTIONS]\n"
                           "  wildos-installs-report log ID TEXT\n"
                           "  wildos-installs-report log ID -                 copies standard input to the log and to standard output\n"
                           "  wildos-installs-report finish ID ok|failed [MESSAGE]\n"
                           "  wildos-installs-report ask ID QUESTION          waits for the answer typed in the card and prints it\n"
                           "Options:\n"
                           "  --app NAME  --icon ICON  --desktop-id ID  --package PACKAGE (names the app from it)\n"
                           "  --owner UID (default: the account pkexec or sudo ran this for, else everyone)\n"
                           "  --state queued|downloading|installing|setup|waiting-input|waiting-password\n"
                           "  --progress 0..1, 0%..100% or -1  --left TEXT  --right TEXT  --note TEXT\n"
                           "  --stage 'TITLE=pending|active|done|failed' (repeat; replaces the list)  --stage-hint TEXT\n"
                           "  --retry-command 'COMMAND ARGS' (run as root when the person presses Retry)\n"
                           "  --retryable yes|no  --queued-behind ID\n";
    return 2;
}

QDBusMessage call(const QString &method, const QVariantList &args, int timeout = 5000)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(service, path, iface, method);
    msg.setArguments(args);
    return QDBusConnection::systemBus().call(msg, QDBus::Block, timeout);
}

bool failed(const QDBusMessage &reply)
{
    if (reply.type() == QDBusMessage::ErrorMessage) {
        QTextStream(stderr) << "wildos-installs-report: " << reply.errorMessage() << "\n";
        return true;
    }
    return false;
}

bool parseOptions(const QStringList &args, QVariantMap &props)
{
    Stages stages;
    bool haveStages = false;
    for (int i = 0; i < args.size(); ++i) {
        const QString opt = args.at(i);
        if (i + 1 >= args.size()) {
            QTextStream(stderr) << "wildos-installs-report: " << opt << " needs a value\n";
            return false;
        }
        const QString value = args.at(++i);
        if (opt == QLatin1String("--app")) {
            props.insert(QStringLiteral("app"), value);
        } else if (opt == QLatin1String("--icon")) {
            props.insert(QStringLiteral("icon"), value);
        } else if (opt == QLatin1String("--desktop-id")) {
            props.insert(QStringLiteral("desktopId"), value);
        } else if (opt == QLatin1String("--package")) {
            props.insert(QStringLiteral("package"), value);
        } else if (opt == QLatin1String("--owner")) {
            props.insert(QStringLiteral("owner"), value.toUInt());
        } else if (opt == QLatin1String("--state")) {
            props.insert(QStringLiteral("state"), value);
        } else if (opt == QLatin1String("--progress")) {
            double p = value.endsWith(QLatin1Char('%')) ? value.chopped(1).toDouble() / 100.0 : value.toDouble();
            props.insert(QStringLiteral("progress"), p);
        } else if (opt == QLatin1String("--left")) {
            props.insert(QStringLiteral("left"), value);
        } else if (opt == QLatin1String("--right")) {
            props.insert(QStringLiteral("right"), value);
        } else if (opt == QLatin1String("--note")) {
            props.insert(QStringLiteral("note"), value);
        } else if (opt == QLatin1String("--stage")) {
            const int eq = value.lastIndexOf(QLatin1Char('='));
            stages.append({eq < 0 ? value : value.left(eq), eq < 0 ? QStringLiteral("pending") : value.mid(eq + 1)});
            haveStages = true;
        } else if (opt == QLatin1String("--stage-hint")) {
            props.insert(QStringLiteral("stageHint"), value);
        } else if (opt == QLatin1String("--retry-command")) {
            props.insert(QStringLiteral("retryCommand"), QProcess::splitCommand(value));
        } else if (opt == QLatin1String("--retryable")) {
            props.insert(QStringLiteral("retryable"), value == QLatin1String("yes") || value == QLatin1String("1") || value == QLatin1String("true"));
        } else if (opt == QLatin1String("--queued-behind")) {
            props.insert(QStringLiteral("queuedBehind"), value);
        } else {
            QTextStream(stderr) << "wildos-installs-report: unknown option " << opt << "\n";
            return false;
        }
    }
    if (haveStages) {
        props.insert(QStringLiteral("stages"), QVariant::fromValue(stages));
    }
    return true;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    registerTypes();
    const QStringList args = app.arguments().mid(1);
    if (args.isEmpty()) {
        return usage();
    }
    const QString command = args.first();

    if (command == QLatin1String("begin")) {
        QVariantMap props;
        if (!parseOptions(args.mid(1), props)) {
            return usage();
        }
        if (!props.contains(QStringLiteral("owner"))) {
            const QString runFor = qEnvironmentVariable("PKEXEC_UID", qEnvironmentVariable("SUDO_UID"));
            props.insert(QStringLiteral("owner"), runFor.toUInt());
        }
        // The script that called this: the install lasts as long as it does.
        props.insert(QStringLiteral("pid"), uint(::getppid()));
        const QDBusMessage reply = call(QStringLiteral("Begin"), {props});
        if (failed(reply)) {
            return 0;
        }
        QTextStream(stdout) << reply.arguments().value(0).toString() << "\n";
        return 0;
    }

    if (args.size() < 2) {
        return usage();
    }
    const QString id = args.at(1);
    // No service when the install began: every later call is a quiet no-op.
    if (id.isEmpty()) {
        if (command == QLatin1String("log") && args.value(2) == QLatin1String("-")) {
            char buf[4096];
            ssize_t n;
            while ((n = ::read(STDIN_FILENO, buf, sizeof buf)) > 0) {
                if (::write(STDOUT_FILENO, buf, size_t(n)) < 0) {
                    break;
                }
            }
        }
        return command == QLatin1String("ask") ? 1 : 0;
    }

    if (command == QLatin1String("update")) {
        QVariantMap props;
        if (!parseOptions(args.mid(2), props)) {
            return usage();
        }
        failed(call(QStringLiteral("Update"), {id, props}));
        return 0;
    }
    if (command == QLatin1String("log")) {
        if (args.size() < 3) {
            return usage();
        }
        if (args.at(2) != QLatin1String("-")) {
            failed(call(QStringLiteral("AppendLog"), {id, args.mid(2).join(QLatin1Char(' ')) + QLatin1Char('\n')}));
            return 0;
        }
        bool reporting = true;
        char buf[4096];
        ssize_t n;
        while ((n = ::read(STDIN_FILENO, buf, sizeof buf)) > 0) {
            if (::write(STDOUT_FILENO, buf, size_t(n)) < 0) {
                // Nobody reads the copy; the log still gets the text.
            }
            if (reporting) {
                reporting = !failed(call(QStringLiteral("AppendLog"), {id, QString::fromUtf8(buf, int(n))}));
            }
        }
        return 0;
    }
    if (command == QLatin1String("finish")) {
        if (args.size() < 3) {
            return usage();
        }
        const bool ok = args.at(2) == QLatin1String("ok") || args.at(2) == QLatin1String("done");
        failed(call(QStringLiteral("Finish"), {id, ok, args.mid(3).join(QLatin1Char(' '))}));
        return 0;
    }
    if (command == QLatin1String("ask")) {
        if (args.size() < 3) {
            return usage();
        }
        const QDBusMessage reply = call(QStringLiteral("Ask"), {id, args.mid(2).join(QLatin1Char(' '))}, std::numeric_limits<int>::max());
        if (failed(reply)) {
            return 1;
        }
        QTextStream(stdout) << reply.arguments().value(0).toString() << "\n";
        return 0;
    }
    return usage();
}
