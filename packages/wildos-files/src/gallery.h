#pragma once

#include <KFileItem>
#include <QAbstractListModel>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <atomic>
#include <memory>

class FolderModel;
namespace KIO
{
class Job;
class ListJob;
class UDSEntry;
}

// Gallery, as on File Explorer's Home: every picture and video in the
// collection's folders, newest first. The collection starts as Pictures;
// Collection > Manage collection adds and removes folders. Which folder the
// Collection button shows is kept too, as on Windows.
class Gallery : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // { url, name } for each folder in the collection.
    Q_PROPERTY(QVariantList folders READ folders NOTIFY foldersChanged)
    // The one folder shown, or empty for All collections.
    Q_PROPERTY(QUrl collection READ collection WRITE setCollection NOTIFY collectionChanged)

public:
    static Gallery *instance();
    static Gallery *create(QQmlEngine *, QJSEngine *);
    static QUrl pageUrl();

    QVariantList folders() const;
    QList<QUrl> folderUrls() const { return m_folders; }
    // The folders to look through now: the chosen one, or all of them with
    // any inside another left out, so nothing shows twice.
    QList<QUrl> scanFolders() const;
    QUrl collection() const { return m_collection; }
    void setCollection(const QUrl &url);

    // Manage collection > Add folder: the system's folder chooser.
    // Gallery's picture size, from the View menu: "xlarge", "large",
    // "icons" (medium) or "small".
    QString viewMode() const { return m_viewMode; }
    void setViewMode(const QString &mode);

    Q_INVOKABLE void chooseFolder(QObject *window);
    Q_INVOKABLE bool addFolder(const QUrl &url);
    Q_INVOKABLE void removeFolder(const QUrl &url);

    // When a picture was taken, remembered between sessions so the camera's
    // own date is read from each file once: -1 when not read yet, 0 when
    // the file has none. Only held while a Gallery is open.
    qint64 cachedTaken(const QString &path, qint64 modified) const;
    void storeTaken(const QHash<QString, QPair<qint64, qint64>> &found);
    void hold();
    void release();

Q_SIGNALS:
    void foldersChanged();
    void collectionChanged();
    void viewModeChanged();

private:
    explicit Gallery(QObject *parent = nullptr);
    void save();
    void loadDates();
    void saveDates();

    QList<QUrl> m_folders;
    QUrl m_collection;
    QString m_viewMode;
    QHash<QString, QPair<qint64, qint64>> m_dates;
    int m_users = 0;
    bool m_datesDirty = false;
    QTimer m_saveDates;
};

// One look through the collection: each folder listed with KIO all the way
// down, pictures and videos passed on in batches as they are found, then
// the date each new photo was taken read on a worker thread.
class GalleryScan : public QObject
{
    Q_OBJECT

public:
    GalleryScan(const QList<QUrl> &folders, bool hidden, QObject *parent = nullptr);
    ~GalleryScan() override;

    void start();
    bool running() const { return m_running; }

    static bool isMedia(const QString &mime);

Q_SIGNALS:
    void found(const KFileItemList &items);
    void finished();
    // Dates taken read from the files, in seconds, by address.
    void taken(const QHash<QUrl, qint64> &dates);

private:
    void next();
    void onEntries(KIO::Job *job, const QList<KIO::UDSEntry> &entries);
    void readDates();
    void letGo();

    QList<QUrl> m_folders;
    QUrl m_current;
    QPointer<KIO::ListJob> m_job;
    bool m_hidden = false;
    bool m_running = false;
    bool m_holding = true;
    // Local photos with no date remembered: path, modified, MIME type.
    struct Pending {
        QString path;
        qint64 modified = 0;
        QString mime;
    };
    QList<Pending> m_pending;
    std::shared_ptr<std::atomic_bool> m_stop;
};

// Gallery's layout for a ListView: a header for each month, then rows of
// as many pictures as fit across. Heights are fixed, so the timeline on the
// right can find any month without the rows being made.
class GalleryLayout : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(FolderModel *folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(int columns READ columns WRITE setColumns NOTIFY layoutChanged)
    Q_PROPERTY(qreal headerHeight READ headerHeight WRITE setHeaderHeight NOTIFY layoutChanged)
    Q_PROPERTY(qreal rowHeight READ rowHeight WRITE setRowHeight NOTIFY layoutChanged)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY layoutChanged)
    // { title, year, month, row, y } for each month, newest first.
    Q_PROPERTY(QVariantList timeline READ timeline NOTIFY layoutChanged)

public:
    enum Roles {
        HeaderRole = Qt::UserRole + 1,
        TitleRole,
        FirstRole,
        CountRole,
    };

    explicit GalleryLayout(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    FolderModel *folder() const { return m_folder; }
    void setFolder(FolderModel *folder);
    int columns() const { return m_columns; }
    void setColumns(int columns);
    qreal headerHeight() const { return m_headerHeight; }
    void setHeaderHeight(qreal height);
    qreal rowHeight() const { return m_rowHeight; }
    void setRowHeight(qreal height);
    qreal contentHeight() const;
    QVariantList timeline() const { return m_timeline; }

    // The layout row holding an item, and where a layout row starts.
    Q_INVOKABLE int rowForItem(int item) const;
    Q_INVOKABLE qreal yOf(int row) const;
    // The items inside a rectangle of the content, for the selection box.
    Q_INVOKABLE QList<int> itemsIn(qreal x, qreal y, qreal width, qreal height, qreal cellWidth, qreal tileWidth) const;
    // Everything a tile shows for an item, as the file views' delegates
    // get it from their model.
    Q_INVOKABLE QVariantMap item(int row) const;

Q_SIGNALS:
    void folderChanged();
    void layoutChanged();

private:
    struct Row {
        bool header = false;
        QString title;
        int first = 0;
        int count = 0;
        // Headers above it, so its y is a sum of two products.
        int headers = 0;
    };

    void relayout();

    QPointer<FolderModel> m_folder;
    QList<Row> m_rows;
    QVariantList m_timeline;
    int m_columns = 4;
    qreal m_headerHeight = 48;
    qreal m_rowHeight = 160;
    QTimer m_relayout;
};
