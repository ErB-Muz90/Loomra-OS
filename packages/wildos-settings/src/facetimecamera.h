#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>

class QProcess;

// System > Devices: the driver for the FaceTime HD camera in Macs from late
// 2013 to 2017 (facetimehd), which Linux doesn't have, and the camera's
// firmware, which only Apple supplies. settings-facetime-camera installs
// both as root and reports its steps; with Secure Boot on and the driver
// key not trusted yet, it also queues the key and prints the code the
// firmware asks for at the next restart.
class FaceTimeCamera : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // This PC has the camera.
    Q_PROPERTY(bool present READ present NOTIFY changed)
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    // The driver has the camera: apps can use it.
    Q_PROPERTY(bool working READ working NOTIFY changed)
    // Installed but not running yet: Secure Boot's key waits for a restart.
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool removing READ removing NOTIFY changed)
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(QString enrolCode READ enrolCode NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit FaceTimeCamera(QObject *parent = nullptr);
    ~FaceTimeCamera() override;

    bool present() const;
    bool installed() const;
    bool working() const;
    bool restartNeeded() const;
    bool busy() const { return m_process != nullptr; }
    bool removing() const { return m_removing; }
    QString step() const { return m_step; }
    QString enrolCode() const { return m_code; }
    QString error() const { return m_error; }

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
