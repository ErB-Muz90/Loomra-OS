#include "existingfiles.h"

#include <KIO/Global>
#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenUrlJob>
#include <KJobUiDelegate>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QThreadPool>
#include <QUrl>

ExistingFiles::ExistingFiles(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    connect(this, &QAbstractItemModel::rowsInserted, this, &ExistingFiles::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &ExistingFiles::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &ExistingFiles::countChanged);
    connect(this, &QAbstractItemModel::layoutChanged, this, &ExistingFiles::countChanged);
    connect(this, &QAbstractProxyModel::sourceModelChanged, this, &ExistingFiles::watchSource);
}

void ExistingFiles::watchSource()
{
    for (const auto &connection : std::as_const(m_sourceConnections)) {
        disconnect(connection);
    }
    m_sourceConnections.clear();
    m_urlRole = -1;
    if (QAbstractItemModel *source = sourceModel()) {
        // New files in the list, or the list read again, are checked at once,
        // so the answer is in before Start next opens.
        const auto check = [this] {
            recheck();
        };
        m_sourceConnections << connect(source, &QAbstractItemModel::rowsInserted, this, check)
                            << connect(source, &QAbstractItemModel::modelReset, this, check)
                            << connect(source, &QAbstractItemModel::layoutChanged, this, check);
    }
    recheck();
}

QString ExistingFiles::localPath(int sourceRow) const
{
    QAbstractItemModel *source = sourceModel();
    if (!source) {
        return {};
    }
    if (m_urlRole < 0) {
        m_urlRole = source->roleNames().key("url", -1);
        if (m_urlRole < 0) {
            return {};
        }
    }
    const QVariant value = source->data(source->index(sourceRow, 0), m_urlRole);
    const QUrl url = value.typeId() == QMetaType::QUrl ? value.toUrl() : QUrl(value.toString());
    return url.isLocalFile() ? url.toLocalFile() : QString();
}

bool ExistingFiles::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    Q_UNUSED(sourceParent)
    if (m_missing.isEmpty()) {
        return true;
    }
    const QString path = localPath(sourceRow);
    return path.isEmpty() || !m_missing.contains(path);
}

void ExistingFiles::recheck()
{
    QAbstractItemModel *source = sourceModel();
    if (!source) {
        return;
    }
    if (m_checking) {
        m_checkAgain = true;
        return;
    }
    QStringList paths;
    for (int row = 0; row < source->rowCount(); ++row) {
        const QString path = localPath(row);
        if (!path.isEmpty()) {
            paths << path;
        }
    }
    m_checking = true;
    QPointer<ExistingFiles> self(this);
    QThreadPool::globalInstance()->start([self, paths] {
        QSet<QString> missing;
        QSet<QString> deleted;
        for (const QString &path : paths) {
            if (QFileInfo::exists(path)) {
                continue;
            }
            missing.insert(path);
            // An empty folder may be where a drive is mounted when it is
            // plugged in, so only a file whose folder still holds something
            // counts as deleted.
            const QDir folder = QFileInfo(path).absoluteDir();
            if (folder.exists() && !folder.isEmpty()) {
                deleted.insert(path);
            }
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, missing, deleted] {
                if (self) {
                    self->applyCheck(missing, deleted);
                }
            },
            Qt::QueuedConnection);
    });
}

void ExistingFiles::applyCheck(const QSet<QString> &missing, const QSet<QString> &deleted)
{
    m_checking = false;
    if (missing != m_missing) {
        m_missing = missing;
        invalidateRowsFilter();
    }
    for (const QString &path : deleted) {
        forget(path);
    }
    if (m_checkAgain) {
        m_checkAgain = false;
        recheck();
    }
}

// Taken out of the history through the list's own "Forget" action, once.
void ExistingFiles::forget(const QString &path)
{
    if (m_forgotten.contains(path)) {
        return;
    }
    QAbstractItemModel *source = sourceModel();
    if (!source) {
        return;
    }
    for (int row = 0; row < source->rowCount(); ++row) {
        if (localPath(row) == path) {
            m_forgotten.insert(path);
            triggerSource(row, QStringLiteral("forget"), QVariant());
            return;
        }
    }
}

bool ExistingFiles::triggerSource(int sourceRow, const QString &actionId, const QVariant &argument)
{
    bool done = false;
    QMetaObject::invokeMethod(sourceModel(), "trigger", Q_RETURN_ARG(bool, done), Q_ARG(int, sourceRow), Q_ARG(QString, actionId),
                              Q_ARG(QVariant, argument));
    return done;
}

bool ExistingFiles::trigger(int row, const QString &actionId, const QVariant &argument)
{
    const QModelIndex sourceIndex = mapToSource(index(row, 0));
    if (!sourceIndex.isValid()) {
        return false;
    }
    if (!actionId.isEmpty()) {
        return triggerSource(sourceIndex.row(), actionId, argument);
    }
    const QString path = localPath(sourceIndex.row());
    if (path.isEmpty()) {
        return triggerSource(sourceIndex.row(), actionId, argument);
    }
    // Gone since the list was checked: it leaves the list, Start stays open.
    if (!QFileInfo::exists(path)) {
        m_missing.insert(path);
        invalidateRowsFilter();
        const QDir folder = QFileInfo(path).absoluteDir();
        if (folder.exists() && !folder.isEmpty()) {
            forget(path);
        }
        return false;
    }
    open(QUrl::fromLocalFile(path));
    return true;
}

void ExistingFiles::open(const QUrl &url)
{
    auto *job = new KIO::OpenUrlJob(url);
    // The delegate still asks which app to use, or whether to run a
    // program; only its error box, a blocking one, is left out.
    job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingDisabled, nullptr));
    job->setShowOpenOrExecuteDialog(true);
    connect(job, &KJob::result, this, [url](KJob *job) {
        if (!job->error() || job->error() == KIO::ERR_USER_CANCELED) {
            return;
        }
        QDBusMessage notify = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"),
                                                             QStringLiteral("/org/freedesktop/Notifications"),
                                                             QStringLiteral("org.freedesktop.Notifications"),
                                                             QStringLiteral("Notify"));
        notify << tr("Start") << uint(0) << QStringLiteral("dialog-error") << tr("Couldn't open %1").arg(url.fileName())
               << job->errorString() << QStringList() << QVariantMap() << int(-1);
        QDBusConnection::sessionBus().asyncCall(notify);
    });
    job->start();
}
