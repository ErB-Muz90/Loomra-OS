#pragma once

#include <KJob>
#include <QString>

#include <atomic>
#include <memory>

// Extract all and Extract here, built into Files as File Explorer has them,
// so a ZIP opens with or without the Archive app. libarchive unpacks
// everything into a folder of its own (normally an empty, hidden one that
// FileOps then moves into place) on a worker thread; progress and Cancel go
// through KIO's job tracker like a long copy. Nothing is written outside
// that folder: absolute paths, "..", links pointing out and set-user-ID
// bits are refused.
class ExtractJob : public KJob
{
    Q_OBJECT

public:
    enum { PasswordNeeded = KJob::UserDefinedError + 1 };

    ExtractJob(const QString &archive, const QString &into, QObject *parent = nullptr);

    void start() override;
    QString archive() const { return m_archive; }
    QString into() const { return m_into; }
    // What libarchive said went wrong, for Details.
    QString detail() const { return m_detail; }

protected:
    bool doKill() override;

private:
    QString m_archive;
    QString m_into;
    QString m_detail;
    std::shared_ptr<std::atomic_bool> m_cancel = std::make_shared<std::atomic_bool>(false);
};
