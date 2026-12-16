#pragma once

#include "searchquery.h"

#include <KFileItem>
#include <QAbstractListModel>
#include <QCollator>
#include <QFont>
#include <KIO/ListJob>
#include <QPointer>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QUrl>

class GalleryScan;
class KCoreDirLister;
class SearchJob;
struct SearchHit;
class KJob;
namespace KIO
{
class Job;
class ListJob;
class UDSEntry;
}

// One tab's worth of Files: the folder it shows, its history, what is
// selected and the search running in it. Folders are listed with KIO, so
// local folders, the Recycle Bin and network places all behave the same way.
class FolderModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QUrl url READ url NOTIFY urlChanged)
    Q_PROPERTY(QString title READ title NOTIFY urlChanged)
    Q_PROPERTY(QString iconName READ iconName NOTIFY urlChanged)
    Q_PROPERTY(QString editText READ editText NOTIFY urlChanged)
    Q_PROPERTY(QVariantList crumbs READ crumbs NOTIFY urlChanged)
    Q_PROPERTY(QString kind READ kind NOTIFY urlChanged)
    Q_PROPERTY(bool writable READ writable NOTIFY urlChanged)
    Q_PROPERTY(QString scope READ scope NOTIFY urlChanged)
    Q_PROPERTY(QString scopeDetail READ scopeDetail NOTIFY urlChanged)
    Q_PROPERTY(QStringList columnTitles READ columnTitles NOTIFY columnsChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY errorChanged)
    // What the system reported, when errorText is only a general sentence.
    Q_PROPERTY(QString errorDetail READ errorDetail NOTIFY errorChanged)
    // A system folder the account may not read, which an administrator can
    // open after typing their password, as Continue does on Windows.
    Q_PROPERTY(bool canOpenAsAdmin READ canOpenAsAdmin NOTIFY errorChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY historyChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY historyChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY urlChanged)
    Q_PROPERTY(QVariantList recent READ recent NOTIFY historyChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(QString selectionSize READ selectionSize NOTIFY selectionChanged)
    Q_PROPERTY(int selectionRevision READ selectionRevision NOTIFY selectionChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(int sortColumn READ sortColumn WRITE setSortColumn NOTIFY sortChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending WRITE setSortDescending NOTIFY sortChanged)
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY searchTextChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)
    // The last search walked the folders and stopped at searchLimit
    // results rather than run on.
    Q_PROPERTY(bool searchLimited READ searchLimited NOTIFY searchingChanged)
    Q_PROPERTY(int searchLimit READ searchLimit CONSTANT)
    Q_PROPERTY(QString viewMode READ viewMode WRITE setViewMode NOTIFY viewModeChanged)
    // Group by, as in File Explorer: 0 none, 1 name, 2 date modified, 3 type,
    // 4 size, 5 rating, 6 tags. Groups show in Details, so choosing one there switches to it.
    Q_PROPERTY(int groupBy READ groupBy WRITE setGroupBy NOTIFY groupChanged)
    Q_PROPERTY(bool groupDescending READ groupDescending WRITE setGroupDescending NOTIFY groupChanged)
    // Whether the rows are in groups right now, with a header for each.
    Q_PROPERTY(bool grouped READ grouped NOTIFY groupChanged)
    Q_PROPERTY(QStringList collapsedGroups READ collapsedGroups NOTIFY groupChanged)
    // The columns added after the four Details always has.
    Q_PROPERTY(QStringList extraColumns READ extraColumns NOTIFY columnsChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        FileNameRole,
        IconRole,
        UrlRole,
        IsDirRole,
        IsDriveRole,
        Col2Role,
        Col3Role,
        SizeRole,
        SelectedRole,
        PreviewRole,
        ModifiedRole,
        FadedRole,
        SubtitleRole,
        UsageRole,
        MimeRole,
        ChipRole,
        RemovableRole,
        GroupRole,
        CollapsedRole,
        ExtraRole,
    };
    Q_ENUM(Roles)

    explicit FolderModel(QObject *parent = nullptr);
    ~FolderModel() override;

    static QUrl computerUrl();
    static QUrl binUrl();
    static QUrl homeUrl();

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QUrl url() const { return m_url; }
    QString title() const;
    QString iconName() const;
    QString editText() const;
    QVariantList crumbs() const;
    QString kind() const;
    bool writable() const;
    QString scope() const;
    QString scopeDetail() const;
    QStringList columnTitles() const;
    bool loading() const { return m_loading; }
    QString errorText() const { return m_error; }
    QString errorDetail() const { return m_errorDetail; }
    bool canOpenAsAdmin() const { return m_denied; }
    bool canGoBack() const { return !m_back.isEmpty(); }
    bool canGoForward() const { return !m_forward.isEmpty(); }
    bool canGoUp() const;
    QVariantList recent() const;
    int count() const { return int(m_rows.size()); }
    int selectedCount() const;
    QString selectionSize() const;
    int selectionRevision() const { return m_selectionRevision; }
    int currentIndex() const { return m_current; }
    void setCurrentIndex(int row);
    int sortColumn() const { return m_sortColumn; }
    void setSortColumn(int column);
    bool sortDescending() const { return m_descending; }
    void setSortDescending(bool descending);
    QString searchText() const { return m_searchText; }
    void setSearchText(const QString &text);
    bool searching() const;
    bool searchLimited() const { return m_searchLimited; }
    int searchLimit() const;
    QString viewMode() const;
    void setViewMode(const QString &mode);
    int groupBy() const { return m_groupBy; }
    void setGroupBy(int by);
    bool groupDescending() const { return m_groupDescending; }
    void setGroupDescending(bool descending);
    bool grouped() const { return m_grouping; }
    QStringList collapsedGroups() const { return QStringList(m_collapsed.cbegin(), m_collapsed.cend()); }
    QStringList extraColumns() const;

    Q_INVOKABLE void openUrl(const QUrl &url);
    Q_INVOKABLE void openAsAdmin();
    // Address bar input: a path, ~, a place name or a URL. False when
    // nothing by that name exists.
    Q_INVOKABLE bool openText(const QString &text);
    // The folders a half-typed address could be going to, written the way
    // it is being typed, for the list under the address bar.
    Q_INVOKABLE QStringList completions(const QString &text) const;
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void goToRecent(int index);
    Q_INVOKABLE void activate(int row);
    // Opens a drive that may not be mounted yet, once it is.
    Q_INVOKABLE void openDrive(const QString &udi);

    Q_INVOKABLE void select(int row, int modifiers);
    Q_INVOKABLE void moveCurrent(int row, int modifiers);
    Q_INVOKABLE void selectRows(const QList<int> &rows, bool additive);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void invertSelection();
    Q_INVOKABLE bool isSelected(int row) const;
    Q_INVOKABLE QList<QUrl> selectedUrls() const;
    Q_INVOKABLE bool selectionHasFolders() const;
    Q_INVOKABLE QUrl urlAt(int row) const;
    Q_INVOKABLE bool isDirAt(int row) const;
    Q_INVOKABLE bool isDriveAt(int row) const;
    Q_INVOKABLE bool isDiscImageAt(int row) const;
    Q_INVOKABLE QString fileNameAt(int row) const;
    Q_INVOKABLE QString nameAt(int row) const;
    Q_INVOKABLE QString udiAt(int row) const;
    Q_INVOKABLE bool isRemovableAt(int row) const;
    Q_INVOKABLE QString iconAt(int row) const;
    Q_INVOKABLE QString mimeAt(int row) const;
    Q_INVOKABLE int rowForUrl(const QUrl &url) const;
    Q_INVOKABLE int findPrefix(const QString &prefix, int from) const;
    // Selects these as soon as they appear in the listing; with rename set,
    // the first one is opened for renaming, as after New folder.
    Q_INVOKABLE void selectWhenListed(const QList<QUrl> &urls, bool rename);
    Q_INVOKABLE QVariantList subfolders(const QUrl &url) const;
    // The column header's menu: { id, title, checked, fixed } for each
    // column Details can show.
    Q_INVOKABLE QVariantList columnChoices() const;
    Q_INVOKABLE void toggleColumn(const QString &id);
    // How wide the longest text in a column is in this font, for sizing
    // the column to fit as File Explorer does. Rows folded away count too,
    // so opening a group never shows cut-off text.
    Q_INVOKABLE qreal widestText(int column, const QFont &font) const;
    // Folds a group away under its header, or opens it again.
    Q_INVOKABLE void toggleGroup(const QString &group);
    Q_INVOKABLE int groupSize(const QString &group) const;
    // Orders the groups; in Gallery, the year times 12 plus the month.
    int groupRankAt(int row) const;

Q_SIGNALS:
    void urlChanged();
    void columnsChanged();
    void loadingChanged();
    void errorChanged();
    void historyChanged();
    void countChanged();
    void selectionChanged();
    void currentIndexChanged();
    void sortChanged();
    void searchTextChanged();
    void searchingChanged();
    void viewModeChanged();
    void groupChanged();
    void renameRequested(int row);
    void openInNewTab(const QUrl &url);
    void failed(const QString &message);

private:
    struct Entry {
        KFileItem item;
        QUrl url;
        QString fileName;
        QString name;
        QString icon;
        QString col2;
        qint64 col2Key = 0;
        QString col3;
        QString sizeText;
        qint64 sizeKey = -1;
        QString subtitle;
        QString udi;
        QString mime;
        QString chip;
        bool removable = false;
        qint64 modified = 0;
        qint64 created = 0;
        QString typeName;
        QString group;
        int groupRank = 0;
        // Read in the background for the columns that need the file opened.
        QString dimensions;
        qint64 pixels = -1;
        qint64 seconds = -1;
        QString authors;
        // Read from the item's attributes once Tags or Rating is shown,
        // grouped by or searched; stars stays -1 until then.
        QStringList tags;
        int stars = -1;
        qreal usage = -1;
        bool isDir = false;
        bool isDrive = false;
        bool hidden = false;
        bool preview = false;
        bool selected = false;
    };

    void navigate(const QUrl &url, bool record);
    Entry makeEntry(const KFileItem &item, const QString &relativeDir = QString()) const;
    QList<Entry> driveEntries() const;
    void applyName(Entry &entry) const;
    QList<Entry> homeEntries() const;
    void assignGroup(Entry &entry) const;
    bool groupingWanted() const;
    QString extraText(const Entry &entry, const QString &id) const;
    int compareExtra(const Entry &a, const Entry &b, const QString &id) const;
    bool hiddenAt(int row) const;
    void loadDetails();
    bool userMetaWanted() const;
    void loadUserMeta();
    void readUserMeta(Entry &entry) const;
    void onUserMetaWritten(const QList<QUrl> &urls);
    bool lessThan(const Entry &a, const Entry &b) const;
    bool matchesSearch(const Entry &entry) const;
    void rebuild();
    void insertEntry(Entry entry);
    void removeUrl(const QUrl &url);
    void resetCurrent(const QUrl &url);
    void takePending(int row);
    void notifySelection(int first = -1, int last = -1);
    void startSearch();
    void stopSearch();
    void setLoading(bool on);
    void setError(const QString &text, const QString &detail = QString(), bool denied = false);

    void onNewItems(const KFileItemList &items);
    void onItemsDeleted(const KFileItemList &items);
    void onRefreshItems(const QList<QPair<KFileItem, KFileItem>> &items);
    void onCompleted();
    void onJobError(KIO::Job *job);
    void onSearchFound(const QList<SearchHit> &hits);

    // Gallery (foldermodelgallery.cpp).
    void startGallery();
    void addGalleryItems(const KFileItemList &items);
    void applyTaken(const QHash<QUrl, qint64> &dates);
    void galleryRows(QList<Entry> &rows) const;
    void watchGallery();
    void galleryRemoved(const QStringList &urls);
    void galleryRenamed(const QString &from, const QString &to);
    void galleryAdded(const QString &folder);

    KCoreDirLister *m_lister;
    QUrl m_url;
    QList<QUrl> m_back;
    QList<QUrl> m_forward;
    QList<Entry> m_base;
    QList<Entry> m_deep;
    QList<Entry> m_rows;
    QCollator m_collator;
    int m_current = -1;
    int m_anchor = -1;
    int m_sortColumn = 0;
    bool m_descending = false;
    bool m_loading = false;
    bool m_listed = false;
    QString m_error;
    QString m_errorDetail;
    bool m_denied = false;
    QString m_searchText;
    SearchQuery m_query;
    QPointer<SearchJob> m_searchJob;
    bool m_searchLimited = false;
    // Files straight inside the folder that only the search could match
    // (by what they say inside, or through the index).
    QSet<QUrl> m_searchHits;
    // Whether a name that does not match could still match by what the
    // file says inside, so the search has to answer for it.
    bool m_searchReadsContents = false;
    QTimer m_searchDelay;
    QSet<QUrl> m_pending;
    QUrl m_pendingRename;
    QString m_pendingUdi;
    int m_selectionRevision = 0;
    int m_groupBy = 0;
    bool m_groupDescending = false;
    bool m_grouping = false;
    QSet<QString> m_collapsed;
    QStringList m_extra;
    int m_detailsGeneration = 0;
    QPointer<GalleryScan> m_gallery;
    QTimer m_galleryFlush;
    bool m_galleryWatched = false;
    int m_userMetaGeneration = 0;
};
