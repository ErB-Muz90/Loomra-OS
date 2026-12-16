#pragma once

#include <KFileItem>
#include <QAbstractListModel>
#include <QCollator>
#include <QHash>
#include <QMultiHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <memory>
#include <vector>

class KCoreDirLister;
namespace KIO
{
class Job;
}

// The navigation pane's own options, from View > Show as Windows has them
// under Navigation pane: "Expand to open folder" and "Show all folders".
// Kept between sessions in wildosfilesrc.
class NavigationPane : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool expandToOpen READ expandToOpen WRITE setExpandToOpen NOTIFY changed)
    Q_PROPERTY(bool showAll READ showAll WRITE setShowAll NOTIFY changed)

public:
    static NavigationPane *instance();
    static NavigationPane *create(QQmlEngine *, QJSEngine *);

    bool expandToOpen() const { return m_expandToOpen; }
    void setExpandToOpen(bool on);
    bool showAll() const { return m_showAll; }
    void setShowAll(bool on);

Q_SIGNALS:
    void changed();

private:
    explicit NavigationPane(QObject *parent = nullptr);

    bool m_expandToOpen = false;
    bool m_showAll = false;
};

// The sidebar as File Explorer's navigation pane: the places from
// PlacesModel, each with a chevron that opens its folders underneath, as
// many levels down as wanted. Rows are flattened with a depth for a plain
// ListView. Folders are listed only once opened, through one
// KCoreDirLister, so network places work the same and every open level is
// kept up to date as folders come and go.
class FolderTree : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    // Goes up whenever rows come or go, so bindings that ask rowFor() ask
    // again.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        IconRole,
        UrlRole,
        KindRole,
        UdiRole,
        RemovableRole,
        DepthRole,
        ExpandableRole,
        ExpandedRole,
        PlaceRole,
    };

    explicit FolderTree(QObject *parent = nullptr);
    ~FolderTree() override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int revision() const { return m_revision; }

    // A row as the delegate sees it, for the keyboard and menus.
    Q_INVOKABLE QVariantMap get(int row) const;
    // The row to highlight for the open folder, or -1.
    Q_INVOKABLE int rowFor(const QUrl &url) const;
    // The PlacesModel row a tree row stands for, or -1 for a folder
    // listed under one; and the other way round.
    Q_INVOKABLE int placeAt(int row) const;
    Q_INVOKABLE int rowForPlace(int place) const;
    // The row a folder belongs under, for Left on a closed folder.
    Q_INVOKABLE int parentRow(int row) const;
    Q_INVOKABLE void expand(int row);
    Q_INVOKABLE void collapse(int row);
    Q_INVOKABLE void toggle(int row);
    // Expand to open folder: opens the levels down to a folder, as they
    // are listed, and says which row it ended on.
    Q_INVOKABLE void reveal(const QUrl &url);
    // The open folder's sort changed: its subfolders follow.
    Q_INVOKABLE void resort(const QUrl &url);

Q_SIGNALS:
    void revisionChanged();
    void revealed(int row);

private:
    enum class Subfolders { Unknown, Yes, No };

    struct Node {
        QString name;
        QString icon;
        QString kind;
        QString udi;
        QUrl url;
        // Whose expansion this is: the place it hangs from and the way
        // down, so Documents opened under Home stays apart from Documents
        // opened on its own.
        QString key;
        bool removable = false;
        int place = -1;
        int depth = 0;
        Node *parent = nullptr;
        std::vector<std::unique_ptr<Node>> children;
        // How many of the children come with the node rather than from
        // listing it: This computer's drives, Desktop's places.
        int fixed = 0;
        bool fromListing = false;
        bool listable = false;
        bool expanded = false;
        bool listening = false;
        bool listed = false;
        Subfolders subfolders = Subfolders::Unknown;
        qint64 modified = 0;
    };

    struct Sort {
        bool byDate = false;
        bool descending = false;
    };

    void rebuild();
    std::unique_ptr<Node> placeNode(int row, Node *parent) const;
    std::unique_ptr<Node> fixedNode(const QString &name, const QString &icon, const QUrl &url, const QString &kind, Node *parent) const;
    void addDrives(Node *computer) const;
    void renumberPlaces();
    void onPlacesMoved(int start, int destination);

    void flatten(Node *node, QList<Node *> &rows) const;
    int visibleCount(const Node *node) const;
    bool isVisible(const Node *node) const;
    bool expandable(const Node *node) const;
    int rowOf(const Node *node) const;
    Node *nodeAt(int row) const;
    void changed(Node *node, const QList<int> &roles);
    void bump();

    void applyExpansion(Node *node);
    void setExpanded(Node *node, bool on);
    void unload(Node *node);
    void release(Node *node);
    void release(const QUrl &url);
    void startListening(Node *node);
    void stopListening(Node *node);
    Sort sortFor(const Node *parent) const;
    bool lessThan(const Sort &sort, const Node *a, const Node *b) const;
    void insertFolder(Node *parent, const KFileItem &item);
    void removeChild(Node *parent, int index);
    void settle(Node *node);
    void queueCheck(const QUrl &url);
    void runChecks();
    void applySubfolders(const QHash<QUrl, bool> &found);

    void onItemsAdded(const QUrl &dir, const KFileItemList &items);
    void onItemsDeleted(const KFileItemList &items);
    void onRefreshItems(const QList<QPair<KFileItem, KFileItem>> &items);
    void onCompleted(const QUrl &dir);
    void onClearDir(const QUrl &dir);
    void onJobError(KIO::Job *job);
    void continueReveal();
    template<typename F>
    void forEach(F &&f) const;

    KCoreDirLister *m_lister;
    std::vector<std::unique_ptr<Node>> m_roots;
    QList<Node *> m_rows;
    // The rows showing each listed folder, and the folders the lister
    // holds.
    QMultiHash<QUrl, Node *> m_listening;
    QSet<QUrl> m_open;
    QSet<QUrl> m_complete;
    // Whether a local folder has folders inside, checked off the main
    // thread as its parent is listed.
    QHash<QUrl, bool> m_hasSubfolders;
    QSet<QUrl> m_toCheck;
    QTimer m_checkTimer;
    QCollator m_collator;
    QUrl m_reveal;
    QString m_revealedKey;
    int m_revision = 0;
    // While the whole tree is made again, nothing is announced row by row.
    bool m_quiet = false;
    bool m_showAll = false;
};
