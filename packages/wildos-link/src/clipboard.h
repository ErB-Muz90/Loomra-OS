#pragma once

#include <QObject>

class QTimer;
class Service;

// The shared clipboard, through Plasma's clipboard (org.kde.klipper),
// which the desktop session runs anyway, so the daemon needs no display
// connection of its own. Copy on one linked device and Paste gives it on
// the others; a copy that arrives shows a small "Copied on <device>" by
// the clock.
//
// Passwords and one-time codes stay on the device they were copied on.
// Klipper leaves out what is marked x-kde-passwordManagerHint=secret (what
// password managers and Loomra OS's own password boxes, UI.SecretCopy, put
// on the clipboard), so it should never hand one over; this does not rely
// on that alone. Before anything is sent, the clipboard panel
// (org.wildos.clipboard, which sees the real clipboard with its types) is
// asked whether that text was copied as a secret; if it says yes, or does
// not answer, nothing is sent. Codes put here by copyLocalSecret, and text
// a device sends marked "sensitive", are never sent on either. Those are
// cleared from the clipboard 30 seconds later, unless something else was
// copied since.
//
// Klipper's history has no room for where an entry came from, so only
// the notification says which device it was.
class Clipboard : public QObject
{
    Q_OBJECT

public:
    explicit Clipboard(Service *service);

    // Puts text on this computer's clipboard without sending it to any
    // phone, cleared after 30 seconds unless something else was copied:
    // for a one-time code copied from a text.
    void copyLocalSecret(const QString &text);

private Q_SLOTS:
    void onLocalChange();

private:
    void onPacket(const QString &type, const QString &deviceId, const QString &body);
    void onNear(const QString &deviceId);
    QString current() const;
    void set(const QString &text);
    void sendAll(const QString &type, const QString &deviceId, qint64 timestamp);
    void shareLocal(const QString &text);
    void showCopiedOn(const QString &deviceId);

    Service *m_service;
    QString m_last;
    qint64 m_lastChanged = 0;
    QString m_sensitive;
    // Texts that must not leave this PC, as hashes: codes and the like.
    QList<QByteArray> m_keepHere;
    QTimer *m_expiry;
    uint m_toast = 0;
};
