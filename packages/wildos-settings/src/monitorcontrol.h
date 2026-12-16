#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

#include <functional>

// Contrast of external monitors over DDC/CI, for Settings > Display.
// Brightness goes through Plasma's brightness service (the quick settings
// sliders, the keyboard's brightness keys and the on-screen display all
// share it), which has no contrast, so contrast is set with ddcutil.
//
// A monitor answers DDC/CI slowly, 50 to 100 ms a command, and finding the
// monitors takes seconds, so ddcutil always runs in the background, one
// command at a time, and nothing here waits for it. ddcutil locks each bus
// against other programs using it (Plasma's brightness service among them).
class MonitorControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Looking for monitors right now.
    Q_PROPERTY(bool detecting READ detecting NOTIFY changed)
    // A search has finished at least once, so `monitors` can be trusted.
    Q_PROPERTY(bool detected READ detected NOTIFY changed)
    // The external monitors ddcutil found, each a map: connector ("DP-3",
    // as Displays names screens), model, ddc (it answered over DDC/CI) and
    // hasContrast. It only changes when the monitors do, so a list built on
    // it is not rebuilt (and a slider in it let go) as values come and go.
    Q_PROPERTY(QVariantList monitors READ monitors NOTIFY changed)
    // Goes up whenever a contrast value changes; bind to it with contrast().
    Q_PROPERTY(int revision READ revision NOTIFY valuesChanged)

public:
    explicit MonitorControl(QObject *parent = nullptr);

    bool detecting() const { return m_detecting; }
    bool detected() const { return m_detected; }
    QVariantList monitors() const;
    int revision() const { return m_revision; }

    // The contrast of the monitor on `connector` from 0 to 100, as it is
    // heading to while a drag is still being sent.
    Q_INVOKABLE int contrast(const QString &connector) const;

    // Looks for monitors again, unless it already is or did a moment ago.
    Q_INVOKABLE void detect();
    // Sets the contrast of the monitor on `connector`, from 0 to 100. A drag sends at most
    // one value every 200 ms, the latest, and always the last.
    Q_INVOKABLE void setContrast(const QString &connector, int value);

    struct Monitor {
        QString connector;
        QString model;
        int bus = -1;
        bool ddc = false;
        bool hasContrast = false;
        int contrast = 0;
        int contrastMax = 100;
        // A value still to be sent, or -1.
        int pending = -1;
        bool writing = false;
    };

    // ddcutil's own words, parsed: `detect --terse` and `getvcp --brief`.
    static QList<Monitor> parseDetect(const QString &output);
    static bool parseVcp(const QString &output, int code, int *current, int *maximum);

Q_SIGNALS:
    void changed();
    void valuesChanged();

private:
    struct Job {
        QStringList arguments;
        int timeoutMs;
        std::function<void(bool ok, const QString &output)> done;
    };

    void enqueue(const QStringList &arguments, int timeoutMs, std::function<void(bool, const QString &)> done);
    void runNext();
    void readContrast(const QString &connector);
    void writeContrast(const QString &connector);
    Monitor *find(const QString &connector);
    const Monitor *find(const QString &connector) const;
    void bump();

    QList<Monitor> m_monitors;
    QList<Job> m_queue;
    QPointer<QProcess> m_running;
    QTimer m_writeTimer;
    qint64 m_detectedAt = 0;
    int m_revision = 0;
    bool m_detecting = false;
    bool m_detected = false;
};
