#include "storageusage.h"

#include "storagescan.h"

#include <QCoreApplication>
#include <QPointer>
#include <QStorageInfo>
#include <QThread>

#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace
{
// Long enough that going into a category and back, or closing Settings and
// opening it again, shows the breakdown at once; short enough that it
// does not go stale.
constexpr int keepSeconds = 5 * 60;
}

StorageUsage::StorageUsage(QObject *parent)
    : QObject(parent)
{
    m_tick.setInterval(250);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        if (!m_done || !m_expected) {
            return;
        }
        const qint64 expected = m_expected->load();
        // Never quite full until it is done: the guess can fall short.
        const double p = expected > 0 ? std::min(0.97, double(m_done->load()) / double(expected)) : 0;
        if (p != m_progress) {
            m_progress = p;
            Q_EMIT progressChanged();
        }
    });
}

StorageUsage::~StorageUsage()
{
    if (m_thread) {
        m_cancel->store(true);
        m_thread->wait();
    }
}

void StorageUsage::scan(const QString &mount, bool systemDrive, bool again)
{
    if (mount.isEmpty()) {
        return;
    }
    if (!again && m_when.contains(mount) && m_when.value(mount).secsTo(QDateTime::currentDateTimeUtc()) < keepSeconds) {
        return;
    }
    if (m_thread) {
        if (m_scanning == mount && !again) {
            return;
        }
        // One drive at a time: the one asked for last.
        m_next = mount;
        m_nextSystem = systemDrive;
        m_nextAgain = again;
        m_cancel->store(true);
        return;
    }

    m_scanning = mount;
    m_progress = 0;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_done = std::make_shared<std::atomic<qint64>>(0);
    m_expected = std::make_shared<std::atomic<qint64>>(0);
    Q_EMIT scanningChanged();
    Q_EMIT progressChanged();

    // Read here: QStandardPaths and the like belong to the main thread.
    StorageScan::Places places = StorageScan::placesFor(mount, systemDrive);
    QPointer<StorageUsage> self(this);
    m_thread = QThread::create([self, places, cancel = m_cancel, done = m_done, expected = m_expected] {
        // Only this thread is made nice and idle for the disk, so measuring
        // gives way to everything else the PC is doing.
        ::setpriority(PRIO_PROCESS, ::gettid(), 19);
        ::syscall(SYS_ioprio_set, 1 /* IOPRIO_WHO_PROCESS */, ::gettid(), 3 << 13 /* IOPRIO_CLASS_IDLE */);
        const StorageScan::Places &p = places;
        // What the walks will reach, roughly: the used space less what is
        // read from dpkg's list instead of walked.
        qint64 guess = 0;
        {
            QStorageInfo info(p.mount);
            guess = info.bytesTotal() - info.bytesFree();
            if (p.systemDrive) {
                guess -= StorageScan::dpkgInstalledBytes(p.dpkgStatus);
            }
        }
        expected->store(std::max<qint64>(guess, 1));
        const QVariantMap result = StorageScan::scan(p, cancel.get(), done.get());
        QMetaObject::invokeMethod(qApp, [self, mount = p.mount, result] {
            if (self) {
                self->finish(mount, result);
            }
        });
    });
    m_thread->setObjectName(QStringLiteral("storage-scan"));
    connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
    m_thread->start();
    m_tick.start();
}

void StorageUsage::finish(const QString &mount, const QVariantMap &result)
{
    m_thread = nullptr;
    m_tick.stop();
    if (!result.value(QStringLiteral("cancelled")).toBool()) {
        m_results[mount] = result;
        m_when[mount] = QDateTime::currentDateTimeUtc();
        Q_EMIT resultsChanged();
    }
    m_scanning.clear();
    m_progress = 0;
    Q_EMIT scanningChanged();
    Q_EMIT progressChanged();
    if (!m_next.isEmpty()) {
        const QString next = m_next;
        m_next.clear();
        scan(next, m_nextSystem, m_nextAgain);
    }
}

void StorageUsage::stop()
{
    m_next.clear();
    if (m_thread) {
        m_cancel->store(true);
    }
}
