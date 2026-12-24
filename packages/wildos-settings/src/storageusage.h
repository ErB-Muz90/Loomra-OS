#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

#include <atomic>
#include <memory>

class QThread;

// Settings > System > Storage's breakdown of each drive (StorageScan), one
// drive at a time on a worker thread. Nothing runs until the page asks,
// and stop() ends a scan as soon as the page closes. A finished breakdown
// is kept for a few minutes so coming back to the page is instant.
class StorageUsage : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // The mount being measured, or empty.
    Q_PROPERTY(QString scanning READ scanning NOTIFY scanningChanged)
    // 0 to 1, a guess from the bytes measured so far.
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    // Finished breakdowns by mount, as StorageScan::scan gives them.
    Q_PROPERTY(QVariantMap results READ results NOTIFY resultsChanged)

public:
    explicit StorageUsage(QObject *parent = nullptr);
    ~StorageUsage() override;

    QString scanning() const { return m_scanning; }
    double progress() const { return m_progress; }
    QVariantMap results() const { return m_results; }

    // Measures the drive mounted at mount, unless a breakdown of it is
    // recent enough (or again is set). systemDrive: the drive Loomra OS is
    // on, which gets apps, temporary files and system files.
    Q_INVOKABLE void scan(const QString &mount, bool systemDrive, bool again = false);
    Q_INVOKABLE void stop();

Q_SIGNALS:
    void scanningChanged();
    void progressChanged();
    void resultsChanged();

private:
    void finish(const QString &mount, const QVariantMap &result);

    QString m_scanning;
    double m_progress = 0;
    QVariantMap m_results;
    QHash<QString, QDateTime> m_when;
    QThread *m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancel;
    std::shared_ptr<std::atomic<qint64>> m_done;
    std::shared_ptr<std::atomic<qint64>> m_expected;
    QTimer m_tick;
    // A scan asked for while another was being stopped.
    QString m_next;
    bool m_nextSystem = false;
    bool m_nextAgain = false;
};
