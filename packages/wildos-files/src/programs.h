#pragma once

#include <QtGlobal>

class QMimeType;
class QString;
class QUrl;

// Telling programs from documents, shared by Files and the safe box.

// The processor an ELF file is built for (e_machine), or 0 when it is not
// ELF. A download for another processor, such as an ARM AppImage on a PC,
// fails with "Exec format error" only after KIO has counted the launch as a
// success, so nobody would hear about it unless it is caught before then.
quint16 elfMachine(const QString &path);

#if defined(__x86_64__)
constexpr quint16 hostMachine = 62;
#elif defined(__aarch64__)
constexpr quint16 hostMachine = 183;
#else
constexpr quint16 hostMachine = 0;
#endif

// A Linux program or AppImage that a double click would run. Scripts are
// told apart by isScript, since they run in Terminal.
bool isLinuxProgram(const QUrl &url, const QMimeType &type);

// A shell script or an installer made from one (.sh, .run).
bool isScript(const QUrl &url, const QMimeType &type);
