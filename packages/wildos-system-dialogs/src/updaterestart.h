#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

// Browsers and an update restart nobody stopped (#232). Once the countdown
// has run out with nobody there, a browser that asks "close all tabs?" as
// the session ends must not hold the restart up. Chromium-family browsers
// shut down properly on SIGTERM, saving the session without asking, so
// they get that first; each is opened again with its tabs at the next
// sign-in, whatever its own "On startup" choice says.
namespace UpdateRestart
{
struct Browser {
    qint64 pid = 0;
    QStringList reopen;
};

// The main process of every Chromium-family browser the user uid runs,
// read from procRoot (/proc, or a copy of its layout in tests).
QList<Browser> browsers(const QString &procRoot, uint uid);

// Kept until the next sign-in after a restart: a list noted in this boot
// stays where it is (the restart has not happened yet), one from before is
// handed back and removed. An invalid bootedAt hands back any list, for
// when the restart could not happen after all.
bool saveReopen(const QString &path, const QList<QStringList> &commands);
QList<QStringList> takeReopen(const QString &path, const QDateTime &bootedAt);
}
