#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QVariantList>

class QProcess;

// Settings > System > Display > Graphics driver: an NVIDIA card can use the
// open driver Loomra OS ships (nouveau) or NVIDIA's driver as NVIDIA builds
// it, in a series that drives the card. NVIDIA's driver as Debian builds it
// (550) is offered only to a card none of those series drive.
// settings-graphics-driver does the switching as root and reports its steps;
// with Secure Boot on it also queues this PC's module key and prints the code
// the firmware asks for at the next restart.
class Graphics : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool hasNvidia READ hasNvidia CONSTANT)
    // The card's name, as lspci knows it.
    Q_PROPERTY(QString nvidiaName READ nvidiaName CONSTANT)
    // The kernel driver bound to the card now: nouveau, nvidia, or empty.
    Q_PROPERTY(QString driverInUse READ driverInUse NOTIFY changed)
    Q_PROPERTY(bool nvidiaInstalled READ nvidiaInstalled NOTIFY changed)
    // Which build of NVIDIA's driver is installed: "debian", "nvidia", or
    // empty for none.
    Q_PROPERTY(QString nvidiaBuild READ nvidiaBuild NOTIFY changed)
    // The series of NVIDIA's own build installed ("620"), or empty.
    Q_PROPERTY(QString nvidiaSeries READ nvidiaSeries NOTIFY changed)
    // The driver's version as installed ("620.70.10"), or empty.
    Q_PROPERTY(QString nvidiaVersion READ nvidiaVersion NOTIFY changed)
    // Some series of NVIDIA's own build on offer drives this card.
    Q_PROPERTY(bool canUseNvidiaBuild READ canUseNvidiaBuild CONSTANT)
    // The series of NVIDIA's own build on offer for this card, newest first.
    Q_PROPERTY(QStringList nvidiaSeriesList READ nvidiaSeriesList CONSTANT)
    // Debian's 550 supports this card.
    Q_PROPERTY(bool canUseDebianBuild READ canUseDebianBuild CONSTANT)
    Q_PROPERTY(bool secureBoot READ secureBoot CONSTANT)
    // What is installed and what is running differ until the next start-up.
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // The step the helper is on while busy.
    Q_PROPERTY(QString step READ step NOTIFY changed)
    // While busy, the stages the helper goes through, as the install card
    // shows them: "install" (five) or "remove" (two), each a map of title,
    // state (pending, active, done, failed) and the line under it.
    Q_PROPERTY(QString plan READ plan NOTIFY changed)
    Q_PROPERTY(QVariantList stages READ stages NOTIFY changed)
    // The stage under way, counted from 1, or 0 before the first starts.
    Q_PROPERTY(int stageNumber READ stageNumber NOTIFY changed)
    // Finished stages, and the one under way as far as apt can say, 0 to 1.
    Q_PROPERTY(qreal progress READ progress NOTIFY changed)
    // The series being installed ("620"), once known.
    Q_PROPERTY(QString installingVersion READ installingVersion NOTIFY changed)
    // What apt, dkms and dracut have said so far, for Show details.
    Q_PROPERTY(QString log READ log NOTIFY logChanged)
    // The code to type into the firmware's key enrolment screen, once queued.
    Q_PROPERTY(QString enrolCode READ enrolCode NOTIFY changed)
    // Why the last switch failed, in plain words, or empty.
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // The desktop never appeared on the first start-up with NVIDIA's driver,
    // so graphics-driver-trial put the open one back.
    Q_PROPERTY(bool trialFailed READ trialFailed NOTIFY changed)

public:
    explicit Graphics(QObject *parent = nullptr);
    ~Graphics() override;

    bool hasNvidia() const { return !m_device.isEmpty(); }
    QString nvidiaName() const { return m_name; }
    QString driverInUse() const;
    bool nvidiaInstalled() const;
    QString nvidiaBuild() const;
    QString nvidiaSeries() const;
    QString nvidiaVersion() const;
    bool canUseNvidiaBuild() const;
    QStringList nvidiaSeriesList() const;
    bool canUseDebianBuild() const;
    bool secureBoot() const;
    bool restartNeeded() const;
    bool busy() const { return m_process != nullptr; }
    QString step() const { return m_step; }
    QString plan() const { return m_plan; }
    QVariantList stages() const;
    int stageNumber() const { return m_stageNumber; }
    qreal progress() const;
    QString installingVersion() const { return m_version; }
    QString log() const { return m_log; }
    QString enrolCode() const { return m_code; }
    QString error() const { return m_error; }
    bool trialFailed() const;

    // "open", "nvidia" (Debian's build) or "nvidia-own" with a series from
    // nvidiaSeriesList.
    Q_INVOKABLE void useDriver(const QString &driver, const QString &series = QString());
    // Restart to finish a switch.
    Q_INVOKABLE void restart();

Q_SIGNALS:
    void changed();
    void logChanged();

private:
    struct Stage {
        QString state;
        QString hint;
        QString amount;
    };
    void readLine(const QString &line);

    QString m_device; // /sys/bus/pci/devices/<address>
    QString m_name;
    QStringList m_series;
    bool m_debianSupported = false;
    QProcess *m_process = nullptr;
    QString m_step;
    QString m_reason;
    QString m_code;
    QString m_error;
    QString m_plan;
    QList<Stage> m_stages;
    int m_stageNumber = 0;
    int m_stagePercent = -1;
    QString m_version;
    QString m_log;
};
