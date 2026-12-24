#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>

// The system drive's space and the physical disks' activity, for the top
// bar. ksystemstats' "all disks" figures come out empty when the system is
// on an encrypted drive (it does not see the unlocked device as the one
// mounted), which is how Loomra OS installs by default. Space is the file
// system the system runs from; activity is read and written bytes a second
// across whole disks (/proc/diskstats), not counting partitions, the
// encryption layer, loop devices or zram, so nothing is counted twice.
// Read once a second, only while `live` is on.
class DiskStats : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool live READ live WRITE setLive NOTIFY liveChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(double readRate READ readRate NOTIFY changed)
    Q_PROPERTY(double writeRate READ writeRate NOTIFY changed)
    Q_PROPERTY(double freeBytes READ freeBytes NOTIFY changed)
    Q_PROPERTY(double totalBytes READ totalBytes NOTIFY changed)

public:
    explicit DiskStats(QObject *parent = nullptr);

    bool live() const { return m_live; }
    void setLive(bool live);
    bool ready() const { return m_ready; }
    double readRate() const { return m_readRate; }
    double writeRate() const { return m_writeRate; }
    double freeBytes() const { return m_freeBytes; }
    double totalBytes() const { return m_totalBytes; }

    // Whether a /proc/diskstats name is a whole physical disk. Public for
    // the tests.
    static bool wholeDisk(const QByteArray &name);

Q_SIGNALS:
    void liveChanged();
    void changed();

private:
    void read();

    bool m_live = false;
    bool m_ready = false;
    double m_readRate = 0;
    double m_writeRate = 0;
    double m_freeBytes = 0;
    double m_totalBytes = 0;
    qint64 m_lastRead = -1;
    qint64 m_lastWritten = -1;
    int m_spaceIn = 0;
    QElapsedTimer m_clock;
    QTimer m_timer;
};
