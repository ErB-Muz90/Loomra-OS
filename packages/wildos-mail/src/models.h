#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <QtQml/qqmlregistration.h>

// One line of the folder pane: an account (or Favourites) heading, a folder
// under it, or the "Create new folder" link at the end of an account.
struct FolderEntry {
    enum Kind { Header, Folder, Create };
    Kind kind = Folder;
    // Empty for Favourites, which gather the same folder from every account.
    QString accountId;
    QString fullName;
    QString displayName;
    // inbox, drafts, sent, archive, trash, junk, outbox or folder
    QString role;
    int depth = 0;
    int unread = 0;
    int total = 0;
    bool expanded = true;
};

class FolderModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Mail makes these itself")

public:
    enum Roles {
        KindRole = Qt::UserRole + 1,
        AccountRole,
        FullNameRole,
        NameRole,
        FolderRoleRole,
        DepthRole,
        UnreadRole,
        ExpandedRole,
    };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void reset(const QList<FolderEntry> &entries);
    // The row of an account's heading, for keeping the keyboard on it.
    Q_INVOKABLE int headerRow(const QString &accountId) const;
    const QList<FolderEntry> &entries() const
    {
        return m_entries;
    }

private:
    QList<FolderEntry> m_entries;
};

// A message as the list shows it, read from Camel's summary so the list
// never waits for the network.
struct MessageRow {
    QString accountId;
    QString folder;
    QString uid;
    QString fromName;
    QString fromAddress;
    QString to;
    QString subject;
    QString preview;
    QDateTime date;
    bool unread = false;
    bool flagged = false;
    bool pinned = false;
    bool attachment = false;
    bool draft = false;
    // From a mailing list, which never gets an automatic reply.
    bool list = false;
    // Sent mail and drafts are listed by who they're to, as in Outlook.
    bool outgoing = false;
    QString toAddress;
    QDateTime snoozedUntil;
    // Bytes, for sorting by size and for rules that look at size.
    qint64 size = 0;
    // The message's keywords (IMAP keywords, Camel's user flags); those that
    // name a category show as coloured tags.
    QStringList keywords;
    // A dated follow-up flag (Camel's "due-by" tag, as Evolution writes it).
    QDateTime due;
    // Camel's hash of the Message-ID header, 0 when there is none: the same
    // message filed under several Gmail labels has the same one.
    quint64 messageId = 0;

    bool operator==(const MessageRow &) const = default;

    QString key() const
    {
        return accountId + QLatin1Char('\x1f') + folder + QLatin1Char('\x1f') + uid;
    }
};

class MessageModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Mail makes these itself")
    // The list's filter button: all, unread, flagged or attachments. One
    // list, newest first, no conversations: the classic Outlook view.
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int total READ total NOTIFY countChanged)
    // Settings > Mail > Group messages into conversations, off by default:
    // one row per conversation topic, showing its newest message.
    Q_PROPERTY(bool conversations READ conversations WRITE setConversations NOTIFY conversationsChanged)
    // The list header's Sort menu, as Outlook's: date, from, subject, size,
    // flagged first or unread first, newest or oldest on top. Kept for each
    // folder; sortScope names the folder on view.
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY sortChanged)
    Q_PROPERTY(bool oldestFirst READ oldestFirst WRITE setOldestFirst NOTIFY sortChanged)
    Q_PROPERTY(QString sortScope READ sortScope WRITE setSortScope NOTIFY sortChanged)
    // [{name, colour}]: the categories messages can carry, in order.
    Q_PROPERTY(QVariantList categories READ categories NOTIFY categoriesChanged)

public:
    enum Roles {
        KeyRole = Qt::UserRole + 1,
        FromRole,
        FromAddressRole,
        InitialsRole,
        AvatarRole,
        SubjectRole,
        PreviewRole,
        TimeRole,
        SectionRole,
        UnreadRole,
        FlaggedRole,
        PinnedRole,
        AttachmentRole,
        DraftRole,
        FolderNameRole,
        AccountRole,
        ThreadCountRole,
        CategoriesRole,
        SizeRole,
        SelectedRole,
    };

    explicit MessageModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString filter() const
    {
        return m_filter;
    }
    void setFilter(const QString &filter);
    int total() const
    {
        return m_all.size();
    }
    bool conversations() const
    {
        return m_conversations;
    }
    void setConversations(bool on);
    static QString topic(const QString &subject);

    QString sortBy() const
    {
        return m_sortBy;
    }
    void setSortBy(const QString &by);
    bool oldestFirst() const
    {
        return m_oldestFirst;
    }
    void setOldestFirst(bool oldest);
    QString sortScope() const
    {
        return m_sortScope;
    }
    void setSortScope(const QString &scope);

    QVariantList categories() const
    {
        return m_categories;
    }
    Q_INVOKABLE void addCategory(const QString &name, const QString &colour);
    Q_INVOKABLE void removeCategory(const QString &name);
    Q_INVOKABLE void setCategoryColour(const QString &name, const QString &colour);
    // [{name, colour}] for one message, for the reading pane.
    Q_INVOKABLE QVariantList categoriesOf(const QString &key) const;
    Q_INVOKABLE bool hasCategory(const QString &key, const QString &name) const;
    // The keyword a category is stored as on the message. IMAP keywords are
    // plain ASCII words, so other names are written as a hex form that only
    // Wild OS reads back.
    static QString keywordFor(const QString &name);

    // Replaces every row; keeps the view where it was when the same rows
    // come back with a flag changed.
    void reset(const QList<MessageRow> &rows);
    const MessageRow *row(const QString &key) const;
    // Changes shown at once, before the server has done them; the next
    // reload from Camel confirms or corrects them.
    void removeKeys(const QStringList &keys);
    void updateRow(const QString &key, const std::function<void(MessageRow &)> &change);
    // The selected messages, which rows read as isSelected. Only the rows
    // whose state changed are told.
    void setSelection(const QStringList &keys);
    // When the first snoozed message still held back is due, so a timer
    // can bring it back then and not before.
    QDateTime nextSnoozeEnd() const;
    const MessageRow *rowAt(int index) const;
    Q_INVOKABLE int indexOf(const QString &key) const;
    Q_INVOKABLE QString keyAt(int index) const;
    Q_INVOKABLE bool unreadAt(int index) const
    {
        const MessageRow *r = rowAt(index);
        return r && r->unread;
    }
    Q_INVOKABLE bool flaggedAt(int index) const
    {
        const MessageRow *r = rowAt(index);
        return r && r->flagged;
    }
    // The row after (or before, at the end) the one going away, for moving
    // the selection along when a message is deleted or archived.
    // The message the selection moves to when this one leaves the list:
    // the one below it, or above when previousFirst (Settings > Layout >
    // After deleting or archiving).
    QString neighbour(const QString &key, bool previousFirst = false) const;

    // How a folder is named in search results.
    std::function<QString(const QString &accountId, const QString &folder)> folderName;

    static QString initials(const QString &name);
    // The same sender gets the same colour every time Mail opens.
    static int colourOf(const QString &address);
    static QString timeLabel(const QDateTime &date);
    static QString sectionOf(const QDateTime &date, bool pinned);

Q_SIGNALS:
    void filterChanged();
    void conversationsChanged();
    void countChanged();
    void sortChanged();
    void categoriesChanged();

private:
    void applyFilter();
    // The rows of `rows` the list shows, in order, with the conversation
    // sizes when conversations are on.
    QList<int> filterRows(const QList<MessageRow> &rows, QHash<QString, int> *threadCounts) const;
    // m_all, with each row's key worked out once and an index from key to
    // place, so finding a row never walks the list.
    void setAll(const QList<MessageRow> &rows);
    void reindexVisible();
    void announceRows(const QList<int> &rows, const QList<int> &roles = {});
    bool before(const MessageRow &a, const MessageRow &b) const;
    QString sectionFor(const MessageRow &r) const;
    QVariantList categoriesFor(const MessageRow &r) const;
    void resort();
    void loadSort();
    void saveCategories();

    QString m_sortBy = QStringLiteral("date");
    bool m_oldestFirst = false;
    QString m_sortScope;
    QVariantList m_categories;

    QString m_filter = QStringLiteral("all");
    bool m_conversations = false;
    QHash<QString, int> m_threadCounts;
    QList<MessageRow> m_all;
    QList<QString> m_keys;
    QHash<QString, int> m_index;
    QList<int> m_visible;
    // For each row of m_all, where it is in m_visible, or -1.
    QList<int> m_shownAt;
    QSet<QString> m_selected;
};
