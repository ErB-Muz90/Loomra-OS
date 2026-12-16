#include "models.h"
#include "formats.h"

#include <QLocale>
#include <QRegularExpression>
#include <QSettings>

#include <algorithm>

int FolderModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

QVariant FolderModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size()) {
        return {};
    }
    const FolderEntry &e = m_entries.at(index.row());
    switch (role) {
    case KindRole:
        return e.kind == FolderEntry::Header ? QStringLiteral("header") : e.kind == FolderEntry::Create ? QStringLiteral("create") : QStringLiteral("folder");
    case AccountRole:
        return e.accountId;
    case FullNameRole:
        return e.fullName;
    case NameRole:
        return e.displayName;
    case FolderRoleRole:
        return e.role;
    case DepthRole:
        return e.depth;
    case UnreadRole:
        // Drafts and the Outbox count what is in them, the way the design
        // shows "Drafts 1"; everything else counts unread mail.
        return e.role == QLatin1String("drafts") || e.role == QLatin1String("outbox") ? e.total : e.unread;
    case ExpandedRole:
        return e.expanded;
    }
    return {};
}

QHash<int, QByteArray> FolderModel::roleNames() const
{
    return {
        {KindRole, "kind"},
        {AccountRole, "accountId"},
        {FullNameRole, "fullName"},
        {NameRole, "name"},
        {FolderRoleRole, "folderRole"},
        {DepthRole, "depth"},
        {UnreadRole, "count"},
        {ExpandedRole, "expanded"},
    };
}

int FolderModel::headerRow(const QString &accountId) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).kind == FolderEntry::Header && m_entries.at(i).accountId == accountId) {
            return i;
        }
    }
    return -1;
}

namespace
{
QString entryKey(const FolderEntry &e)
{
    return QString::number(int(e.kind)) + QLatin1Char('\x1f') + e.accountId + QLatin1Char('\x1f') + e.fullName;
}
}

void FolderModel::reset(const QList<FolderEntry> &entries)
{
    QStringList oldKeys, newKeys;
    for (const FolderEntry &e : std::as_const(m_entries)) {
        oldKeys.append(entryKey(e));
    }
    for (const FolderEntry &e : entries) {
        newKeys.append(entryKey(e));
    }
    const QSet<QString> oldSet(oldKeys.cbegin(), oldKeys.cend());
    const QSet<QString> newSet(newKeys.cbegin(), newKeys.cend());
    QStringList oldCommon, newCommon;
    for (const QString &k : std::as_const(oldKeys)) {
        if (newSet.contains(k)) {
            oldCommon.append(k);
        }
    }
    for (const QString &k : std::as_const(newKeys)) {
        if (oldSet.contains(k)) {
            newCommon.append(k);
        }
    }
    // Folders shown or hidden under an account (opening or closing it, a
    // folder made or deleted) come and go in place, so the pane can slide
    // them in; anything else, such as accounts changing order, starts over.
    if (m_entries.isEmpty() || oldCommon != newCommon || oldSet.size() != oldKeys.size() || newSet.size() != newKeys.size()) {
        beginResetModel();
        m_entries = entries;
        endResetModel();
        return;
    }
    for (int i = m_entries.size() - 1; i >= 0;) {
        if (newSet.contains(oldKeys.at(i))) {
            --i;
            continue;
        }
        int first = i;
        while (first > 0 && !newSet.contains(oldKeys.at(first - 1))) {
            --first;
        }
        beginRemoveRows({}, first, i);
        m_entries.remove(first, i - first + 1);
        endRemoveRows();
        i = first - 1;
    }
    for (int j = 0; j < entries.size();) {
        if (oldSet.contains(newKeys.at(j))) {
            ++j;
            continue;
        }
        int last = j;
        while (last + 1 < entries.size() && !oldSet.contains(newKeys.at(last + 1))) {
            ++last;
        }
        beginInsertRows({}, j, last);
        for (int k = j; k <= last; ++k) {
            m_entries.insert(k, entries.at(k));
        }
        endInsertRows();
        j = last + 1;
    }
    // The rows left are the same ones in the same places: counts, names and
    // whether an account is open may have changed.
    int first = -1;
    int last = -1;
    for (int j = 0; j < entries.size(); ++j) {
        const FolderEntry &was = m_entries.at(j);
        const FolderEntry &now = entries.at(j);
        if (was.unread != now.unread || was.total != now.total || was.displayName != now.displayName || was.expanded != now.expanded
            || was.role != now.role || was.depth != now.depth) {
            first = first < 0 ? j : first;
            last = j;
        }
    }
    m_entries = entries;
    if (first >= 0) {
        Q_EMIT dataChanged(index(first), index(last));
    }
}

MessageModel::MessageModel(QObject *parent)
    : QAbstractListModel(parent)
{
    QSettings settings;
    m_conversations = settings.value(QStringLiteral("mail/conversations"), false).toBool();
    m_categories = settings.value(QStringLiteral("mail/categories")).toList();
    if (!settings.contains(QStringLiteral("mail/categories"))) {
        // Outlook's colours for a new mailbox's first few categories.
        const QList<QPair<QString, QString>> defaults = {
            {tr("Personal"), QStringLiteral("#2f5fd6")},
            {tr("Work"), QStringLiteral("#3a9d6a")},
            {tr("To do"), QStringLiteral("#c98a12")},
            {tr("Family"), QStringLiteral("#8a5bd6")},
            {tr("Bills"), QStringLiteral("#d9534f")},
        };
        for (const auto &[name, colour] : defaults) {
            m_categories.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("colour"), colour}});
        }
    }
}

QString MessageModel::keywordFor(const QString &name)
{
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9 _.-]+$"));
    if (plain.match(name).hasMatch()) {
        return QString(name).replace(QLatin1Char(' '), QLatin1Char('_'));
    }
    return QStringLiteral("wildos-cat-") + QString::fromLatin1(name.toUtf8().toHex());
}

QVariantList MessageModel::categoriesFor(const MessageRow &r) const
{
    QVariantList out;
    if (r.keywords.isEmpty()) {
        return out;
    }
    for (const QVariant &c : m_categories) {
        const QVariantMap m = c.toMap();
        if (r.keywords.contains(keywordFor(m.value(QStringLiteral("name")).toString()))) {
            out.append(m);
        }
    }
    return out;
}

QVariantList MessageModel::categoriesOf(const QString &key) const
{
    const MessageRow *r = row(key);
    return r ? categoriesFor(*r) : QVariantList();
}

bool MessageModel::hasCategory(const QString &key, const QString &name) const
{
    const MessageRow *r = row(key);
    return r && r->keywords.contains(keywordFor(name));
}

void MessageModel::saveCategories()
{
    QSettings().setValue(QStringLiteral("mail/categories"), m_categories);
    Q_EMIT categoriesChanged();
    if (!m_visible.isEmpty()) {
        Q_EMIT dataChanged(index(0), index(m_visible.size() - 1), {CategoriesRole});
    }
}

void MessageModel::addCategory(const QString &name, const QString &colour)
{
    const QString clean = name.simplified();
    if (clean.isEmpty()) {
        return;
    }
    for (const QVariant &c : std::as_const(m_categories)) {
        if (c.toMap().value(QStringLiteral("name")).toString().compare(clean, Qt::CaseInsensitive) == 0) {
            return;
        }
    }
    m_categories.append(QVariantMap{{QStringLiteral("name"), clean}, {QStringLiteral("colour"), colour}});
    saveCategories();
}

void MessageModel::removeCategory(const QString &name)
{
    for (int i = 0; i < m_categories.size(); ++i) {
        if (m_categories.at(i).toMap().value(QStringLiteral("name")).toString() == name) {
            m_categories.removeAt(i);
            if (m_filter == QStringLiteral("category:") + name) {
                setFilter(QStringLiteral("all"));
            }
            saveCategories();
            return;
        }
    }
}

void MessageModel::setCategoryColour(const QString &name, const QString &colour)
{
    for (QVariant &c : m_categories) {
        QVariantMap m = c.toMap();
        if (m.value(QStringLiteral("name")).toString() == name) {
            m.insert(QStringLiteral("colour"), colour);
            c = m;
            saveCategories();
            return;
        }
    }
}

void MessageModel::loadSort()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("mail-sort"));
    const QString id = QString::fromLatin1(m_sortScope.toUtf8().toHex());
    m_sortBy = settings.value(id + QStringLiteral("/by"), QStringLiteral("date")).toString();
    m_oldestFirst = settings.value(id + QStringLiteral("/oldest"), false).toBool();
}

void MessageModel::setSortScope(const QString &scope)
{
    if (scope == m_sortScope) {
        return;
    }
    m_sortScope = scope;
    const QString by = m_sortBy;
    const bool oldest = m_oldestFirst;
    loadSort();
    if (by != m_sortBy || oldest != m_oldestFirst) {
        resort();
    }
    Q_EMIT sortChanged();
}

void MessageModel::setSortBy(const QString &by)
{
    if (by == m_sortBy) {
        return;
    }
    m_sortBy = by;
    QSettings().setValue(QStringLiteral("mail-sort/") + QString::fromLatin1(m_sortScope.toUtf8().toHex()) + QStringLiteral("/by"), by);
    resort();
    Q_EMIT sortChanged();
}

void MessageModel::setOldestFirst(bool oldest)
{
    if (oldest == m_oldestFirst) {
        return;
    }
    m_oldestFirst = oldest;
    QSettings().setValue(QStringLiteral("mail-sort/") + QString::fromLatin1(m_sortScope.toUtf8().toHex()) + QStringLiteral("/oldest"), oldest);
    resort();
    Q_EMIT sortChanged();
}

// Pinned messages stay on top whatever the order, as in Outlook; within
// any other order the newest (or oldest) come first.
bool MessageModel::before(const MessageRow &a, const MessageRow &b) const
{
    if (a.pinned != b.pinned) {
        return a.pinned;
    }
    if (m_sortBy == QLatin1String("flagged") && a.flagged != b.flagged) {
        return a.flagged;
    }
    if (m_sortBy == QLatin1String("unread") && a.unread != b.unread) {
        return a.unread;
    }
    if (m_sortBy == QLatin1String("from")) {
        const QString x = (a.outgoing ? a.to : a.fromName.isEmpty() ? a.fromAddress : a.fromName).toLower();
        const QString y = (b.outgoing ? b.to : b.fromName.isEmpty() ? b.fromAddress : b.fromName).toLower();
        if (x != y) {
            return x.localeAwareCompare(y) < 0;
        }
    } else if (m_sortBy == QLatin1String("subject")) {
        const QString x = topic(a.subject);
        const QString y = topic(b.subject);
        if (x != y) {
            return x.localeAwareCompare(y) < 0;
        }
    } else if (m_sortBy == QLatin1String("size") && a.size != b.size) {
        return a.size > b.size;
    }
    return m_oldestFirst ? a.date < b.date : a.date > b.date;
}

// Sections follow the order: days for date, each sender for From, Flagged
// or Unread ahead of the days for those, and none for subject and size.
QString MessageModel::sectionFor(const MessageRow &r) const
{
    if (r.pinned) {
        return sectionOf(r.date, true);
    }
    if (m_sortBy == QLatin1String("from")) {
        return r.outgoing ? r.to : r.fromName.isEmpty() ? r.fromAddress : r.fromName;
    }
    if (m_sortBy == QLatin1String("subject") || m_sortBy == QLatin1String("size")) {
        return QString();
    }
    if (m_sortBy == QLatin1String("flagged") && r.flagged) {
        return tr("Flagged");
    }
    if (m_sortBy == QLatin1String("unread") && r.unread) {
        return tr("Unread");
    }
    return sectionOf(r.date, false);
}

void MessageModel::resort()
{
    QList<MessageRow> sorted = m_all;
    std::stable_sort(sorted.begin(), sorted.end(), [this](const MessageRow &a, const MessageRow &b) {
        return before(a, b);
    });
    beginResetModel();
    setAll(sorted);
    applyFilter();
    endResetModel();
}

void MessageModel::setConversations(bool on)
{
    if (on == m_conversations) {
        return;
    }
    m_conversations = on;
    QSettings().setValue(QStringLiteral("mail/conversations"), on);
    beginResetModel();
    applyFilter();
    endResetModel();
    Q_EMIT conversationsChanged();
    Q_EMIT countChanged();
}

// The subject without its Re:, Fw: and their translations, which is how
// Outlook decides two messages belong to one conversation.
QString MessageModel::topic(const QString &subject)
{
    static const QRegularExpression prefix(QStringLiteral(R"(^\s*((re|fw|fwd|aw|wg|sv|vs|antw|tr|rif|r)\s*(\[\d+\])?\s*:\s*)+)"),
                                           QRegularExpression::CaseInsensitiveOption);
    QString t = subject;
    t.remove(prefix);
    return t.simplified().toLower();
}

int MessageModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_visible.size();
}

QVariant MessageModel::data(const QModelIndex &index, int role) const
{
    const MessageRow *r = rowAt(index.row());
    if (!r) {
        return {};
    }
    switch (role) {
    case KeyRole:
        return m_keys.at(m_visible.at(index.row()));
    case FromRole:
        return r->draft || r->outgoing ? (r->to.isEmpty() ? tr("(No recipient)") : r->to) : r->fromName;
    case FromAddressRole:
        return r->outgoing ? r->toAddress : r->fromAddress;
    case InitialsRole:
        return r->outgoing ? initials(r->to.isEmpty() ? r->toAddress : r->to) : initials(r->fromName.isEmpty() ? r->fromAddress : r->fromName);
    case AvatarRole:
        return colourOf(r->outgoing ? r->toAddress : r->fromAddress);
    case SubjectRole:
        return r->subject.isEmpty() ? tr("(No subject)") : r->subject;
    case PreviewRole:
        return r->preview;
    case TimeRole:
        return timeLabel(r->date);
    case SectionRole:
        return sectionFor(*r);
    case UnreadRole:
        return r->unread;
    case FlaggedRole:
        return r->flagged;
    case PinnedRole:
        return r->pinned;
    case AttachmentRole:
        return r->attachment;
    case DraftRole:
        return r->draft;
    case FolderNameRole:
        return folderName ? folderName(r->accountId, r->folder) : r->folder;
    case AccountRole:
        return r->accountId;
    case ThreadCountRole:
        return m_conversations ? m_threadCounts.value(topic(r->subject), 1) : 1;
    case CategoriesRole:
        return categoriesFor(*r);
    case SizeRole:
        return r->size;
    case SelectedRole:
        return m_selected.contains(m_keys.at(m_visible.at(index.row())));
    }
    return {};
}

QHash<int, QByteArray> MessageModel::roleNames() const
{
    return {
        {KeyRole, "key"},
        {FromRole, "from"},
        {FromAddressRole, "fromAddress"},
        {InitialsRole, "initials"},
        {AvatarRole, "avatar"},
        {SubjectRole, "subject"},
        {PreviewRole, "preview"},
        {TimeRole, "time"},
        {SectionRole, "section"},
        {UnreadRole, "unread"},
        {FlaggedRole, "flagged"},
        {PinnedRole, "pinned"},
        {AttachmentRole, "attachment"},
        {DraftRole, "draft"},
        {FolderNameRole, "folderName"},
        {AccountRole, "accountId"},
        {ThreadCountRole, "threadCount"},
        {CategoriesRole, "categories"},
        {SizeRole, "size"},
        {SelectedRole, "isSelected"},
    };
}

void MessageModel::setFilter(const QString &filter)
{
    if (filter == m_filter) {
        return;
    }
    m_filter = filter;
    beginResetModel();
    applyFilter();
    endResetModel();
    Q_EMIT filterChanged();
    Q_EMIT countChanged();
}

void MessageModel::setAll(const QList<MessageRow> &rows)
{
    m_all = rows;
    m_keys.clear();
    m_keys.reserve(m_all.size());
    m_index.clear();
    m_index.reserve(m_all.size());
    for (int i = 0; i < m_all.size(); ++i) {
        m_keys.append(m_all.at(i).key());
        m_index.insert(m_keys.constLast(), i);
    }
}

void MessageModel::reindexVisible()
{
    m_shownAt.fill(-1, m_all.size());
    for (int j = 0; j < m_visible.size(); ++j) {
        m_shownAt[m_visible.at(j)] = j;
    }
}

// One dataChanged for a run of neighbouring rows rather than one each.
void MessageModel::announceRows(const QList<int> &rows, const QList<int> &roles)
{
    int first = -1;
    int last = -1;
    for (int j : rows) {
        if (first >= 0 && j == last + 1) {
            last = j;
            continue;
        }
        if (first >= 0) {
            Q_EMIT dataChanged(index(first), index(last), roles);
        }
        first = last = j;
    }
    if (first >= 0) {
        Q_EMIT dataChanged(index(first), index(last), roles);
    }
}

void MessageModel::reset(const QList<MessageRow> &rows)
{
    QList<MessageRow> sorted = rows;
    std::stable_sort(sorted.begin(), sorted.end(), [this](const MessageRow &a, const MessageRow &b) {
        return before(a, b);
    });
    QHash<QString, int> newThreadCounts;
    const QList<int> newVisible = filterRows(sorted, &newThreadCounts);
    QStringList newKeys;
    newKeys.reserve(newVisible.size());
    for (int v : newVisible) {
        newKeys.append(sorted.at(v).key());
    }
    QStringList oldKeys;
    oldKeys.reserve(m_visible.size());
    for (int v : std::as_const(m_visible)) {
        oldKeys.append(m_keys.at(v));
    }

    // Only rows whose shown details changed are redrawn. Telling the list
    // every row changed on every reload re-ran every delegate's bindings
    // many times a second while a big mailbox synced, which kept QML's
    // garbage collector busy enough to crash Qt 6.8.
    const auto differs = [&](const QString &key, const MessageRow &now) {
        const int was = m_index.value(key, -1);
        if (was < 0) {
            return false;
        }
        if (!(m_all.at(was) == now)) {
            return true;
        }
        if (!m_conversations) {
            return false;
        }
        const QString t = topic(now.subject);
        return m_threadCounts.value(t, 1) != newThreadCounts.value(t, 1);
    };

    if (oldKeys == newKeys) {
        QList<int> changed;
        for (int j = 0; j < newKeys.size(); ++j) {
            if (differs(newKeys.at(j), sorted.at(newVisible.at(j)))) {
                changed.append(j);
            }
        }
        setAll(sorted);
        m_visible = newVisible;
        m_threadCounts = newThreadCounts;
        reindexVisible();
        announceRows(changed);
        Q_EMIT countChanged();
        return;
    }

    // Only the rows that came or went change in the list, so what is on
    // screen stays put, keeps its place and selection, and nothing is built
    // again. Search results and new mail arriving in any number are added
    // where they belong.
    const QSet<QString> newSet(newKeys.cbegin(), newKeys.cend());
    const QSet<QString> oldSet(oldKeys.cbegin(), oldKeys.cend());
    QStringList oldCommon, newCommon;
    for (const QString &k : std::as_const(oldKeys)) {
        if (newSet.contains(k)) {
            oldCommon.append(k);
        }
    }
    QList<int> commonVisible;
    for (int j = 0; j < newKeys.size(); ++j) {
        if (oldSet.contains(newKeys.at(j))) {
            newCommon.append(newKeys.at(j));
            commonVisible.append(newVisible.at(j));
        }
    }
    // Another folder or account, a reorder (a pin, a changed date), or many
    // rows going while others come: the list is replaced outright.
    // Animating hundreds of rows out while others come in would show both
    // at once.
    const qsizetype removed = oldKeys.size() - oldCommon.size();
    const qsizetype added = newKeys.size() - newCommon.size();
    if (oldCommon != newCommon || oldCommon.isEmpty() || (removed > 20 && added > 0)) {
        beginResetModel();
        setAll(sorted);
        m_visible = newVisible;
        m_threadCounts = newThreadCounts;
        reindexVisible();
        endResetModel();
        Q_EMIT countChanged();
        return;
    }

    QList<int> changed;
    for (int j = 0; j < newKeys.size(); ++j) {
        if (oldSet.contains(newKeys.at(j)) && differs(newKeys.at(j), sorted.at(newVisible.at(j)))) {
            changed.append(j);
        }
    }

    // Removals first, against the old rows, a run at a time.
    for (int i = m_visible.size() - 1; i >= 0;) {
        if (newSet.contains(oldKeys.at(i))) {
            --i;
            continue;
        }
        int first = i;
        while (first > 0 && !newSet.contains(oldKeys.at(first - 1))) {
            --first;
        }
        beginRemoveRows({}, first, i);
        m_visible.remove(first, i - first + 1);
        endRemoveRows();
        i = first - 1;
    }
    // The rows left are the same ones in the same order: point them at the
    // new data, then insert the new rows where they belong.
    setAll(sorted);
    m_visible = commonVisible;
    m_threadCounts = newThreadCounts;
    for (int j = 0; j < newKeys.size();) {
        if (oldSet.contains(newKeys.at(j))) {
            ++j;
            continue;
        }
        int last = j;
        while (last + 1 < newKeys.size() && !oldSet.contains(newKeys.at(last + 1))) {
            ++last;
        }
        beginInsertRows({}, j, last);
        for (int k = j; k <= last; ++k) {
            m_visible.insert(k, newVisible.at(k));
        }
        endInsertRows();
        j = last + 1;
    }
    reindexVisible();
    announceRows(changed);
    Q_EMIT countChanged();
}

void MessageModel::removeKeys(const QStringList &keys)
{
    const QSet<QString> gone(keys.cbegin(), keys.cend());
    for (int i = m_visible.size() - 1; i >= 0;) {
        if (!gone.contains(m_keys.at(m_visible.at(i)))) {
            --i;
            continue;
        }
        int first = i;
        while (first > 0 && gone.contains(m_keys.at(m_visible.at(first - 1)))) {
            --first;
        }
        beginRemoveRows({}, first, i);
        m_visible.remove(first, i - first + 1);
        endRemoveRows();
        i = first - 1;
    }
    QList<MessageRow> kept;
    kept.reserve(m_all.size());
    QList<int> newIndex(m_all.size(), -1);
    for (int i = 0; i < m_all.size(); ++i) {
        if (!gone.contains(m_keys.at(i))) {
            newIndex[i] = kept.size();
            kept.append(m_all.at(i));
        }
    }
    for (int &v : m_visible) {
        v = newIndex.at(v);
    }
    setAll(kept);
    reindexVisible();
    Q_EMIT countChanged();
}

void MessageModel::updateRow(const QString &key, const std::function<void(MessageRow &)> &change)
{
    const int i = m_index.value(key, -1);
    if (i < 0) {
        return;
    }
    change(m_all[i]);
    const int shown = indexOf(key);
    if (shown >= 0) {
        Q_EMIT dataChanged(index(shown), index(shown));
    }
}

void MessageModel::setSelection(const QStringList &keys)
{
    const QSet<QString> now(keys.cbegin(), keys.cend());
    if (now == m_selected) {
        return;
    }
    QList<int> changed;
    for (const QString &k : std::as_const(m_selected)) {
        if (!now.contains(k)) {
            if (const int j = indexOf(k); j >= 0) {
                changed.append(j);
            }
        }
    }
    for (const QString &k : now) {
        if (!m_selected.contains(k)) {
            if (const int j = indexOf(k); j >= 0) {
                changed.append(j);
            }
        }
    }
    m_selected = now;
    if (changed.isEmpty()) {
        return;
    }
    // One signal for the whole span: after Select all in a big folder, a
    // signal for each row cost more than redrawing the few on screen.
    const auto [low, high] = std::minmax_element(changed.cbegin(), changed.cend());
    Q_EMIT dataChanged(index(*low), index(*high), {SelectedRole});
}

QDateTime MessageModel::nextSnoozeEnd() const
{
    const QDateTime now = QDateTime::currentDateTime();
    QDateTime next;
    for (const MessageRow &r : m_all) {
        if (r.snoozedUntil.isValid() && r.snoozedUntil > now && (!next.isValid() || r.snoozedUntil < next)) {
            next = r.snoozedUntil;
        }
    }
    return next;
}

const MessageRow *MessageModel::row(const QString &key) const
{
    const int i = m_index.value(key, -1);
    return i < 0 ? nullptr : &m_all.at(i);
}

const MessageRow *MessageModel::rowAt(int i) const
{
    if (i < 0 || i >= m_visible.size()) {
        return nullptr;
    }
    return &m_all.at(m_visible.at(i));
}

int MessageModel::indexOf(const QString &key) const
{
    const int at = m_index.value(key, -1);
    if (at < 0) {
        return -1;
    }
    const int shown = m_shownAt.value(at, -1);
    if (shown >= 0 && shown < m_visible.size() && m_visible.at(shown) == at) {
        return shown;
    }
    // Asked for while rows are being added or taken away, before the index
    // of shown rows is rebuilt.
    for (int i = 0; i < m_visible.size(); ++i) {
        if (m_visible.at(i) == at) {
            return i;
        }
    }
    return -1;
}

QString MessageModel::keyAt(int i) const
{
    if (i < 0 || i >= m_visible.size()) {
        return {};
    }
    return m_keys.at(m_visible.at(i));
}

QString MessageModel::neighbour(const QString &key, bool previousFirst) const
{
    const int i = indexOf(key);
    if (i < 0) {
        return {};
    }
    if (previousFirst && i > 0) {
        return keyAt(i - 1);
    }
    if (i + 1 < m_visible.size()) {
        return keyAt(i + 1);
    }
    return i > 0 ? keyAt(i - 1) : QString();
}

void MessageModel::applyFilter()
{
    m_visible = filterRows(m_all, &m_threadCounts);
    reindexVisible();
}

QList<int> MessageModel::filterRows(const QList<MessageRow> &rows, QHash<QString, int> *threadCounts) const
{
    QList<int> visible;
    visible.reserve(rows.size());
    threadCounts->clear();
    QSet<QString> shown;
    const QDateTime now = QDateTime::currentDateTime();
    const bool category = m_filter.startsWith(QLatin1String("category:"));
    const QString keyword = category ? keywordFor(m_filter.mid(9)) : QString();
    for (int i = 0; i < rows.size(); ++i) {
        const MessageRow &r = rows.at(i);
        if (r.snoozedUntil.isValid() && r.snoozedUntil > now) {
            continue;
        }
        if ((m_filter == QLatin1String("unread") && !r.unread) || (m_filter == QLatin1String("flagged") && !r.flagged)
            || (m_filter == QLatin1String("attachments") && !r.attachment)) {
            continue;
        }
        if (category && !r.keywords.contains(keyword)) {
            continue;
        }
        // rows are in the list's order, so the first of each topic is the
        // one the conversation shows.
        if (m_conversations && !r.subject.trimmed().isEmpty()) {
            const QString t = topic(r.subject);
            (*threadCounts)[t] += 1;
            if (shown.contains(t)) {
                continue;
            }
            shown.insert(t);
        }
        visible.append(i);
    }
    return visible;
}

int MessageModel::colourOf(const QString &address)
{
    quint32 h = 2166136261u;
    for (const QChar c : address.toLower()) {
        h = (h ^ c.unicode()) * 16777619u;
    }
    return int(h % 8);
}

QString MessageModel::initials(const QString &name)
{
    QString clean = name;
    clean.remove(QLatin1Char('"'));
    const int at = clean.indexOf(QLatin1Char('@'));
    if (at > 0) {
        clean = clean.left(at).replace(QLatin1Char('.'), QLatin1Char(' '));
    }
    const QStringList words = clean.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QString out;
    for (const QString &w : words) {
        if (w.at(0).isLetterOrNumber()) {
            out += w.at(0).toUpper();
        }
        if (out.size() == 2) {
            break;
        }
    }
    if (out.isEmpty() && !clean.isEmpty()) {
        out = clean.left(1).toUpper();
    }
    return out;
}

QString MessageModel::timeLabel(const QDateTime &date)
{
    const QDate today = QDate::currentDate();
    const QDate d = date.date();
    if (d == today) {
        return Formats::time(date);
    }
    if (d == today.addDays(-1)) {
        return tr("Yesterday");
    }
    if (d > today.addDays(-7)) {
        return Formats::names().dayName(d.dayOfWeek(), QLocale::ShortFormat);
    }
    return Formats::shortDate(d);
}

QString MessageModel::sectionOf(const QDateTime &date, bool pinned)
{
    if (pinned) {
        return tr("Pinned");
    }
    const QDate today = QDate::currentDate();
    const QDate d = date.date();
    if (d == today) {
        return tr("Today");
    }
    if (d == today.addDays(-1)) {
        return tr("Yesterday");
    }
    // The last seven days, as the design groups Saturday and Friday under
    // "This week" on a Monday.
    if (d > today.addDays(-7)) {
        return tr("This week");
    }
    if (d > today.addDays(-14)) {
        return tr("Last week");
    }
    if (d.year() == today.year()) {
        return Formats::names().standaloneMonthName(d.month());
    }
    return QString::number(d.year());
}
