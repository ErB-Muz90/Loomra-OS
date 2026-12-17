#include "extractjob.h"

#include <archive.h>
#include <archive_entry.h>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QtConcurrentRun>


namespace
{
struct Outcome {
    QString error;
    QString detail;
    bool password = false;
    bool cancelled = false;
};

// raw: a single compressed file (notes.txt.gz), which no archive format
// claims.
archive *openReader(const QString &path, bool raw)
{
    archive *a = archive_read_new();
    archive_read_support_filter_all(a);
    if (raw) {
        archive_read_support_format_raw(a);
    } else {
        archive_read_support_format_zip(a);
        archive_read_support_format_7zip(a);
        archive_read_support_format_rar(a);
        archive_read_support_format_rar5(a);
        archive_read_support_format_tar(a);
        archive_read_support_format_cpio(a);
        archive_read_support_format_cab(a);
        archive_read_support_format_lha(a);
        archive_read_support_format_empty(a);
    }
    if (archive_read_open_filename(a, QFile::encodeName(path).constData(), 64 * 1024) != ARCHIVE_OK) {
        archive_read_free(a);
        return nullptr;
    }
    return a;
}

QString text(const char *utf8, const char *local)
{
    return utf8 ? QString::fromUtf8(utf8) : QString::fromLocal8Bit(local);
}

// A path inside the archive that stays inside the folder it goes to, made
// relative and tidied; empty when it would leave it.
QString safePath(QString path, bool backslashes)
{
    if (backslashes) {
        path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    }
    if (path.startsWith(QLatin1Char('/'))) {
        return QString();
    }
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QStringList kept;
    for (const QString &part : parts) {
        if (part == QLatin1String("..")) {
            return QString();
        }
        if (part != QLatin1String(".")) {
            kept.append(part);
        }
    }
    return kept.join(QLatin1Char('/'));
}

// A link inside the archive may point at its neighbours, not out of it.
bool linkStaysInside(const QString &path, const QString &target)
{
    if (target.isEmpty() || target.startsWith(QLatin1Char('/'))) {
        return false;
    }
    const QString parent = QFileInfo(path).path();
    const QString resolved = QDir::cleanPath((parent == QLatin1String(".") ? QString() : parent + QLatin1Char('/')) + target);
    return !resolved.isEmpty() && resolved != QLatin1String("..") && !resolved.startsWith(QLatin1String("../"));
}

// libarchive has no error code for a missing password, only its words.
bool wantsPassword(archive *a)
{
    const QString error = QString::fromLocal8Bit(archive_error_string(a));
    return error.contains(QLatin1String("assphrase"), Qt::CaseInsensitive) || error.contains(QLatin1String("encrypt"), Qt::CaseInsensitive);
}

QString plainName(const QString &archivePath)
{
    const QFileInfo info(archivePath);
    const QString name = info.completeBaseName();
    return name.isEmpty() ? info.fileName() + QStringLiteral(".out") : name;
}

template<typename Report>
Outcome extract(const QString &archivePath, const QString &into, const std::shared_ptr<std::atomic_bool> &cancel, Report report)
{
    Outcome out;
    const QString name = QFileInfo(archivePath).fileName();
    const auto unreadable = [&](archive *a) {
        out.error = QCoreApplication::translate("ExtractJob", "%1 could not be opened. It may be damaged, or not finished downloading.").arg(name);
        out.detail = a ? QString::fromLocal8Bit(archive_error_string(a)) : QString();
    };

    // No archive format recognised it: perhaps one compressed file to
    // uncompress.
    bool raw = false;
    archive *a = openReader(archivePath, false);
    if (!a) {
        raw = true;
        a = openReader(archivePath, true);
    }
    if (!a) {
        unreadable(nullptr);
        return out;
    }
    archive_entry *e = nullptr;
    int r = archive_read_next_header(a, &e);
    if (raw && r >= ARCHIVE_WARN && archive_filter_count(a) <= 1) {
        // Not compressed either: nothing to extract.
        unreadable(nullptr);
        archive_read_free(a);
        return out;
    }

    archive *w = archive_write_disk_new();
    archive_write_disk_set_options(w, ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_SECURE_NODOTDOT | ARCHIVE_EXTRACT_SECURE_SYMLINKS);

    QElapsedTimer since;
    since.start();
    qulonglong files = 0;
    for (; r != ARCHIVE_EOF; r = archive_read_next_header(a, &e)) {
        if (*cancel) {
            out.cancelled = true;
            break;
        }
        if (r < ARCHIVE_WARN) {
            if (wantsPassword(a)) {
                out.password = true;
            } else {
                unreadable(a);
            }
            break;
        }
        if (archive_entry_is_encrypted(e)) {
            out.password = true;
            break;
        }
        const bool zip = (archive_format(a) & ARCHIVE_FORMAT_BASE_MASK) == ARCHIVE_FORMAT_ZIP;
        const QString path = raw ? plainName(archivePath) : safePath(text(archive_entry_pathname_utf8(e), archive_entry_pathname(e)), zip);
        const mode_t type = archive_entry_filetype(e);
        bool skip = path.isEmpty() || (type != AE_IFREG && type != AE_IFDIR && type != AE_IFLNK);
        if (!skip && type == AE_IFLNK) {
            skip = !linkStaysInside(path, text(archive_entry_symlink_utf8(e), archive_entry_symlink(e)));
        }
        if (!skip && archive_entry_hardlink(e)) {
            const QString other = safePath(text(archive_entry_hardlink_utf8(e), archive_entry_hardlink(e)), zip);
            skip = other.isEmpty();
            if (!skip) {
                archive_entry_update_hardlink_utf8(e, QString(into + QLatin1Char('/') + other).toUtf8().constData());
            }
        }
        if (skip) {
            archive_read_data_skip(a);
            continue;
        }
        archive_entry_update_pathname_utf8(e, QString(into + QLatin1Char('/') + path).toUtf8().constData());
        // Yours to open and delete, and never set-user-ID.
        const mode_t perm = archive_entry_perm(e) & 0777;
        archive_entry_set_perm(e, type == AE_IFDIR ? (perm | 0700) : (perm | 0600));

        if (archive_write_header(w, e) < ARCHIVE_WARN) {
            out.error = QCoreApplication::translate("ExtractJob", "%1 could not be saved. Check there is enough space and you can save in this folder.").arg(QFileInfo(path).fileName());
            out.detail = QString::fromLocal8Bit(archive_error_string(w));
            break;
        }
        const void *buffer = nullptr;
        size_t size = 0;
        la_int64_t offset = 0;
        while (true) {
            const int d = archive_read_data_block(a, &buffer, &size, &offset);
            if (d == ARCHIVE_EOF) {
                break;
            }
            if (d < ARCHIVE_WARN) {
                if (archive_entry_is_encrypted(e) || wantsPassword(a)) {
                    out.password = true;
                } else {
                    unreadable(a);
                }
                break;
            }
            if (archive_write_data_block(w, buffer, size, offset) < ARCHIVE_WARN) {
                out.error = QCoreApplication::translate("ExtractJob", "%1 could not be saved. Check there is enough space and you can save in this folder.").arg(QFileInfo(path).fileName());
                out.detail = QString::fromLocal8Bit(archive_error_string(w));
                break;
            }
            if (*cancel) {
                out.cancelled = true;
                break;
            }
            if (since.elapsed() > 100) {
                since.restart();
                report(archive_filter_bytes(a, -1), files);
            }
        }
        if (!out.error.isEmpty() || out.password || out.cancelled) {
            break;
        }
        archive_write_finish_entry(w);
        ++files;
    }
    // Folders get their dates and permissions last, once nothing more is
    // written into them.
    archive_write_close(w);
    archive_write_free(w);
    report(archive_filter_bytes(a, -1), files);
    archive_read_free(a);
    return out;
}
}

ExtractJob::ExtractJob(const QString &archive, const QString &into, QObject *parent)
    : KJob(parent)
    , m_archive(archive)
    , m_into(into)
{
    setCapabilities(KJob::Killable);
}

void ExtractJob::start()
{
    setTotalAmount(KJob::Bytes, quint64(qMax<qint64>(QFileInfo(m_archive).size(), 1)));
    Q_EMIT description(this, QCoreApplication::translate("ExtractJob", "Extracting"),
                       qMakePair(QCoreApplication::translate("ExtractJob", "From"), QFileInfo(m_archive).fileName()));

    QPointer<ExtractJob> self(this);
    const QString archivePath = m_archive;
    const QString into = m_into;
    auto cancel = m_cancel;
    (void)QtConcurrent::run([archivePath, into, cancel, self] {
        const Outcome out = extract(archivePath, into, cancel, [self](qint64 bytes, qulonglong files) {
            QMetaObject::invokeMethod(qApp, [self, bytes, files] {
                if (self) {
                    self->setProcessedAmount(KJob::Bytes, quint64(qMax<qint64>(bytes, 0)));
                    self->setProcessedAmount(KJob::Files, files);
                }
            });
        });
        // Nothing half done is left behind.
        if (out.cancelled || out.password || !out.error.isEmpty()) {
            QDir(into).removeRecursively();
        }
        QMetaObject::invokeMethod(qApp, [self, out] {
            if (!self || self->isFinished()) {
                return;
            }
            if (out.cancelled) {
                self->setError(KJob::KilledJobError);
            } else if (out.password) {
                self->setError(PasswordNeeded);
            } else if (!out.error.isEmpty()) {
                self->setError(KJob::UserDefinedError);
                self->setErrorText(out.error);
                self->m_detail = out.detail;
            }
            self->emitResult();
        });
    });
}

bool ExtractJob::doKill()
{
    // The worker stops at its next block and removes what it wrote.
    *m_cancel = true;
    return true;
}
