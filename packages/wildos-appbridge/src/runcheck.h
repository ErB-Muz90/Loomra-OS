#pragma once

#include <QString>
#include <QStringList>

// What a Linux program or script is and how it would run, worked out
// without running any of it. Kept free of the window so the tests can use it.
namespace RunCheck
{
enum class Kind {
    // Not something that runs: a document, or a file that can't be read.
    None,
    // A compiled Linux program (ELF).
    Program,
    // A shell script.
    Script,
    // A shell script with an archive after it (Makeself), as GOG, NVIDIA
    // and many games ship their Linux installers.
    Installer,
};

Kind kind(const QString &path);

// The processor an ELF file is built for (e_machine), or 0 when it is not ELF.
quint16 elfMachine(const QString &path);
quint16 hostMachine();

// The command that runs a script, as the kernel would from its #! line:
// the interpreter, its one optional argument, then the script. A script
// without one runs in sh, as a shell would run it.
QStringList scriptCommand(const QString &path);

// The program a script's #! line asks for when this PC doesn't have it,
// such as python2; empty when everything is there.
QString missingProgram(const QStringList &command);

// Where a file sits as far as running it goes.
enum class Place {
    // Programs may run here.
    Runs,
    // The drive is mounted so nothing on it runs (noexec), and it is not
    // the one Home is on: copying into Home is the way round.
    DriveForbids,
    // Home itself is mounted noexec, which is a deliberate security
    // setting: nothing is worked round, the person is told why.
    HomeForbids,
};

Place place(const QString &path, const QString &home);

// The site a download came from, read from the address browsers and KDE
// store with it (user.xdg.origin.url), as just its host name. Empty when
// it was not downloaded, or the drive keeps no such notes.
QString origin(const QString &path);
QString hostOf(const QString &url);
}
