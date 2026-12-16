#include "osbuild.h"

#include <QFile>
#include <QRegularExpression>

#include <algorithm>

namespace OsBuild
{
int ofVersion(const QString &version)
{
    static const QRegularExpression revision(QStringLiteral("\\+r(\\d+)"));
    const auto match = revision.match(version);
    return match.hasMatch() ? match.captured(1).toInt() : 0;
}

int installed(const QString &statusFile)
{
    // Read straight from dpkg's own record rather than through dpkg-query,
    // so About opens without waiting on a process. Stanzas are separated by
    // a blank line and their fields can come in any order.
    QFile file(statusFile);
    if (!file.open(QIODevice::ReadOnly)) {
        return 0;
    }
    int build = 0;
    bool wildos = false;
    bool present = false;
    QByteArray version;
    const auto finish = [&] {
        if (wildos && present) {
            build = std::max(build, ofVersion(QString::fromLatin1(version)));
        }
        wildos = present = false;
        version.clear();
    };
    while (!file.atEnd()) {
        // Only the line break goes: a line starting with a space continues
        // the field above it (a description) and is never a field itself.
        QByteArray line = file.readLine();
        while (line.endsWith('\n') || line.endsWith('\r')) {
            line.chop(1);
        }
        if (line.isEmpty()) {
            finish();
        } else if (line.startsWith("Package: ")) {
            wildos = line.startsWith("Package: wildos-");
        } else if (line.startsWith("Status: ")) {
            // "install ok installed"; removed packages whose settings stay
            // behind read "deinstall ok config-files" and do not count.
            present = line.endsWith(" installed");
        } else if (line.startsWith("Version: ")) {
            version = line.mid(9);
        }
    }
    finish();
    return build;
}
}
