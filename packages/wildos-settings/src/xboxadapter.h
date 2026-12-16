#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>

class QProcess;

// Settings > Game controllers: the driver for Microsoft's Xbox Wireless
// Adapter (xone), which Linux doesn't have, and the adapter's firmware,
// which only Microsoft supplies. settings-xbox-adapter installs both as
// root and reports its steps; with Secure Boot on and the driver key not
// trusted yet, it also queues the key and prints the code the firmware
// asks for at the next restart.
class XboxAdapter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // An adapter is plugged in, or built into the PC.
    Q_PROPERTY(bool present READ present NOTIFY changed)
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    // The driver has the adapter: controllers can pair with it.
    Q_PROPERTY(bool working READ working NOTIFY changed)
    // Installed but not running yet: Secure Boot's key waits for a restart.
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool removing READ removing NOTIFY changed)
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(QString enrolCode READ enrolCode NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit XboxAdapter(QObject *parent = nullptr);
    ~XboxAdapter() override;

    bool present() const;
    bool installed() const;
    bool working() const;
    bool restartNeeded() const;
    bool busy() const { return m_process != nullptr; }
    bool removing() const { return m_removing; }
    QString step() const { return m_step; }
    QString enrolCode() const { return m_code; }
    QString error() const { return m_error; }

    // Plugging the adapter in or out shows on the page while it is open.
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void install();
    Q_INVOKABLE void remove();
    Q_INVOKABLE void restart();

Q_SIGNALS:
    void changed();

private:
    void run(const QString &what);

    QProcess *m_process = nullptr;
    bool m_removing = false;
    bool m_present = false;
    bool m_working = false;
    QString m_step;
    QString m_code;
    QString m_error;
};
