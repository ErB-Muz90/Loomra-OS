#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class QProcess;

// Settings > Gaming > Anti-cheat: whether this PC passes the five checks
// Easy Anti-Cheat for Linux, version 2, makes before a game may start, and
// the one fix Loomra OS can make itself: signing the drivers built on this PC
// (NVIDIA's above all) with a key made for it, which the firmware's MOK
// Manager is then asked to trust at the next start-up.
//
// anticheat-check reads the PC as the person signed in and prints JSON;
// settings-anticheat signs and queues the key as root through pkexec. The
// one-time code for the blue screen is kept in the person's own state folder
// until the restart shows whether the key was approved, then forgotten.
class AntiCheat : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // A first check has finished.
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)
    // checking, cant (hardware missing), legacy (installed without UEFI),
    // waiting (key queued, restart to approve), ready or needs.
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // secure_boot, tpm, iommu, lockdown, cpu, nvidia, unsigned, bitlocker:
    // as anticheat-check prints them.
    Q_PROPERTY(QVariantMap found READ found NOTIFY changed)
    // Drivers dkms built here that are not yet signed with a key the
    // firmware trusts; NVIDIA's is among them when nvidiaUnsigned.
    Q_PROPERTY(bool needsSigning READ needsSigning NOTIFY changed)
    Q_PROPERTY(bool nvidiaUnsigned READ nvidiaUnsigned NOTIFY changed)
    // How many built drivers the key does not cover yet.
    Q_PROPERTY(int unsignedBuilt READ unsignedBuilt NOTIFY changed)
    // Every built driver already carries this PC's key; only the approval
    // is missing, so signing can start at the code.
    Q_PROPERTY(bool signedNotApproved READ signedNotApproved NOTIFY changed)
    // Things to fix before the games will start.
    // The start-up line settings are the thing left to fix.
    Q_PROPERTY(bool startupDue READ startupDue NOTIFY changed)
    Q_PROPERTY(int fixCount READ fixCount NOTIFY changed)
    // The code queued for the blue screen, while it waits.
    Q_PROPERTY(QString code READ code NOTIFY changed)
    // After a restart: the key was approved, or the blue screen went by.
    Q_PROPERTY(bool approved READ approved NOTIFY changed)
    Q_PROPERTY(bool skipped READ skipped NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit AntiCheat(QObject *parent = nullptr);
    ~AntiCheat() override;

    bool loaded() const { return m_loaded; }
    bool checking() const { return m_check != nullptr; }
    QString state() const;
    QVariantMap found() const { return m_found; }
    bool needsSigning() const;
    bool nvidiaUnsigned() const;
    int unsignedBuilt() const;
    bool signedNotApproved() const;
    int fixCount() const;
    bool startupDue() const;
    QString code() const { return m_code; }
    bool approved() const { return m_approved; }
    bool skipped() const { return m_skipped; }
    bool busy() const { return m_helper != nullptr; }
    QString step() const { return m_step; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    // Eight random digits for the blue screen.
    Q_INVOKABLE QString newCode() const;
    // Make the key and build the drivers again with it (asks for the
    // password). finished("sign", ok) follows.
    Q_INVOKABLE void sign();
    // Queue the key with this code. finished("enrol", ok) follows.
    Q_INVOKABLE void enrol(const QString &code);
    // Epic's start-up line settings (lockdown, IOMMU translation, kexec
    // off), the last thing to fix; needs a restart.
    Q_INVOKABLE void setUpStartup();
    // Easy Anti-Cheat's own service, with Epic's setup.
    Q_INVOKABLE void installService();
    // Lets a program watch the ones it started (ptrace), which Easy
    // Anti-Cheat needs; from the next start-up.
    Q_INVOKABLE void allowWatching();
    // Open Settings on Anti-cheat after the next restart, on that view
    // ("" for the page itself).
    Q_INVOKABLE void resumeAfterRestart(const QString &view);
    Q_INVOKABLE void cancelResume();
    // The view to open on when Settings was started after a restart for
    // it, once; empty otherwise.
    Q_INVOKABLE QString takeResume();
    Q_INVOKABLE void dismissResult();
    Q_INVOKABLE void copy(const QString &text) const;

Q_SIGNALS:
    void changed();
    void finished(const QString &what, bool ok);

private:
    int otherFixes() const;
    void readState();
    void writeState(const QVariantMap &state) const;
    void settle();
    void runHelper(const QString &what, const QByteArray &input);

    QProcess *m_check = nullptr;
    QProcess *m_helper = nullptr;
    bool m_loaded = false;
    QVariantMap m_found;
    QString m_code;
    bool m_approved = false;
    bool m_skipped = false;
    QString m_step;
    QString m_error;
};
