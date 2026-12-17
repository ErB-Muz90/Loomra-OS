#pragma once

#include <QQmlEngine>
#include <QSet>
#include <QSortFilterProxyModel>

// Start's "Pick up where you left off": Plasma's list of recent files, less
// the ones that are gone, as on Windows. The history keeps a deleted file
// with its thumbnail, and opening one showed KDE's "does not exist" box,
// which holds every plasmashell window, the Start button too, until it is
// closed.
//
// Whether each file is still there is checked off the GUI thread, so a file
// on a network share that no longer answers never holds Start up. A file
// whose folder is still there was deleted or moved, and is also taken out of
// the history; one whose folder is gone too (a drive that is not plugged
// in) is only hidden, and comes back with the drive.
//
// Files are opened here rather than by Plasma's list, so a file that cannot
// be opened says why in a notification instead of that box.
class ExistingFiles : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    explicit ExistingFiles(QObject *parent = nullptr);

    int count() const { return rowCount(); }

    // Checks every file again; Start calls it each time it opens.
    Q_INVOKABLE void recheck();
    // As the list's own trigger(): "" opens the file, anything else (open
    // the folder, remove from the list) is passed on.
    Q_INVOKABLE bool trigger(int row, const QString &actionId, const QVariant &argument);

Q_SIGNALS:
    void countChanged();

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    void watchSource();
    QString localPath(int sourceRow) const;
    void applyCheck(const QSet<QString> &missing, const QSet<QString> &deleted);
    void forget(const QString &path);
    bool triggerSource(int sourceRow, const QString &actionId, const QVariant &argument);
    void open(const QUrl &url);

    QSet<QString> m_missing;
    QSet<QString> m_forgotten;
    QList<QMetaObject::Connection> m_sourceConnections;
    mutable int m_urlRole = -1;
    bool m_checking = false;
    bool m_checkAgain = false;
};
