#pragma once

#include <QByteArray>
#include <QClipboard>
#include <QDBusConnection>
#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>

// Advanced protection's "Clipboard forgets passwords" (clipboard_forget in
// /etc/wildos/advanced-protection, on unless it says off). Anything put on
// the clipboard marked x-kde-passwordManagerHint=secret, as password
// managers and Loomra OS's own password boxes mark what they copy, is wiped
// 60 seconds later, if the clipboard still holds it then. Lives in the
// clipboard panel because that runs in every session from sign-in.
//
// It also answers whether a text was copied as a secret, for the shared
// clipboard between linked devices (wildos-link), which sees only text
// through Klipper and must never send a password on: IsSecret on
// org.wildos.clipboard /org/wildos/clipboard/Secrets, interface
// org.wildos.ClipboardSecrets, takes the SHA-256 of the text and says yes
// for what is on the clipboard marked secret now, or was in the last few
// secret copies, whether or not wiping is switched on.
class SecretWiper : public QObject
{
    Q_OBJECT

public:
    explicit SecretWiper(QObject *parent = nullptr);

    bool isSecret(const QByteArray &textHash) const;
    // Puts the secret check on a bus (the panel's own connection).
    void exportOn(QDBusConnection bus);

private:
    void readChoice();
    void clipboardChanged(QClipboard::Mode mode);
    void wipe();
    QByteArray fingerprint() const;

    QFileSystemWatcher m_watcher;
    QTimer m_timer;
    QByteArray m_secret;
    // SHA-256 of the text of recent secret copies, newest last.
    QList<QByteArray> m_secretTexts;
    bool m_on = true;
};
