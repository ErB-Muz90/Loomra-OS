#include "searchquery.h"
#include "regionlocale.h"

#include <QLocale>
#include <QMimeDatabase>
#include <QRegularExpression>

#include <limits>

namespace
{
enum class Field { None, Kind, Date, Size, Ext, Type, Name, Folder, Tags };

// Windows' names for each property, and the shorter ones people type.
Field fieldFor(const QString &key)
{
    const QString k = key.toLower();
    if (k == QLatin1String("kind")) {
        return Field::Kind;
    }
    if (k == QLatin1String("date") || k == QLatin1String("datemodified") || k == QLatin1String("modified")) {
        return Field::Date;
    }
    if (k == QLatin1String("size")) {
        return Field::Size;
    }
    if (k == QLatin1String("ext") || k == QLatin1String("extension") || k == QLatin1String("fileext")) {
        return Field::Ext;
    }
    if (k == QLatin1String("type")) {
        return Field::Type;
    }
    if (k == QLatin1String("name") || k == QLatin1String("filename")) {
        return Field::Name;
    }
    if (k == QLatin1String("folder") || k == QLatin1String("folderpath") || k == QLatin1String("foldername") || k == QLatin1String("path")) {
        return Field::Folder;
    }
    if (k == QLatin1String("tags") || k == QLatin1String("tag")) {
        return Field::Tags;
    }
    return Field::None;
}

// The words Windows takes for a date, longest first so "earlier this
// week" is not read as "earlier".
const char *const dateWords[] = {"earlier this week", "earlier this month", "earlier this year", "a long time ago", "this week", "last week",
                                 "this month", "last month", "this year", "last year", "today", "yesterday"};

struct Token {
    enum Kind { Word, Filter, And, Or, Not, Open, Close } kind = Word;
    QString text;
    bool quoted = false;
    Field field = Field::None;
    int start = 0;
    int end = 0;
};

QList<Token> tokenize(const QString &text)
{
    QList<Token> tokens;
    const int n = int(text.size());
    int i = 0;
    auto readQuoted = [&](int from, int *after) {
        int close = int(text.indexOf(QLatin1Char('"'), from + 1));
        if (close < 0) {
            close = n;
        }
        *after = qMin(n, close + 1);
        return text.mid(from + 1, close - from - 1);
    };
    while (i < n) {
        const QChar c = text.at(i);
        if (c.isSpace()) {
            ++i;
            continue;
        }
        Token t;
        t.start = i;
        if (c == QLatin1Char('(') || c == QLatin1Char(')')) {
            t.kind = c == QLatin1Char('(') ? Token::Open : Token::Close;
            t.end = ++i;
            tokens.append(t);
            continue;
        }
        if (c == QLatin1Char('"')) {
            t.text = readQuoted(i, &i);
            t.quoted = true;
            t.end = i;
            tokens.append(t);
            continue;
        }
        int j = i;
        while (j < n && !text.at(j).isSpace() && text.at(j) != QLatin1Char(')') && text.at(j) != QLatin1Char('"')) {
            ++j;
        }
        const QString raw = text.mid(i, j - i);
        if (raw == QLatin1String("AND") || raw == QLatin1String("OR") || raw == QLatin1String("NOT")) {
            t.kind = raw == QLatin1String("AND") ? Token::And : raw == QLatin1String("OR") ? Token::Or : Token::Not;
            t.end = j;
            i = j;
            tokens.append(t);
            continue;
        }
        const int colon = int(raw.indexOf(QLatin1Char(':')));
        const Field field = colon > 0 ? fieldFor(raw.left(colon)) : Field::None;
        if (field == Field::None) {
            t.text = raw;
            t.end = j;
            i = j;
            tokens.append(t);
            continue;
        }
        t.kind = Token::Filter;
        t.field = field;
        int valueStart = i + colon + 1;
        QString prefix;
        // ":=" is how Search options writes an exact value; > and < compare.
        while (valueStart < n && QStringLiteral("<>=").contains(text.at(valueStart))) {
            prefix += text.at(valueStart);
            ++valueStart;
        }
        if (prefix == QLatin1String("=")) {
            prefix.clear();
        }
        if (valueStart < n && text.at(valueStart) == QLatin1Char('"')) {
            t.text = prefix + readQuoted(valueStart, &j);
            t.quoted = true;
        } else {
            if (field == Field::Date) {
                for (const char *word : dateWords) {
                    const QString w = QLatin1String(word);
                    const int after = valueStart + int(w.size());
                    if (text.mid(valueStart, w.size()).compare(w, Qt::CaseInsensitive) == 0 && (after == n || text.at(after).isSpace() || text.at(after) == QLatin1Char(')'))) {
                        j = after;
                        break;
                    }
                }
            }
            j = qMax(j, valueStart);
            t.text = prefix + text.mid(valueStart, j - valueStart);
        }
        t.end = j;
        i = j;
        tokens.append(t);
    }
    return tokens;
}

bool hasWildcard(const QString &s)
{
    return s.contains(QLatin1Char('*')) || s.contains(QLatin1Char('?'));
}

QRegularExpression wildcard(const QString &pattern)
{
    return QRegularExpression(QRegularExpression::wildcardToRegularExpression(pattern, QRegularExpression::NonPathWildcardConversion),
                              QRegularExpression::CaseInsensitiveOption);
}

SearchMatch fromBool(bool b)
{
    return b ? SearchMatch::Yes : SearchMatch::No;
}

QDate weekStart(const QDate &today)
{
    const int firstDay = int(RegionLocale::time().firstDayOfWeek());
    return today.addDays(-((today.dayOfWeek() - firstDay + 7) % 7));
}

bool dateWord(const QString &word, const QDate &today, QDate *from, QDate *to)
{
    const QString w = word.toLower();
    const QDate week = weekStart(today);
    const QDate month(today.year(), today.month(), 1);
    const QDate year(today.year(), 1, 1);
    if (w == QLatin1String("today")) {
        *from = *to = today;
    } else if (w == QLatin1String("yesterday")) {
        *from = *to = today.addDays(-1);
    } else if (w == QLatin1String("this week")) {
        *from = week;
        *to = week.addDays(6);
    } else if (w == QLatin1String("earlier this week")) {
        *from = week;
        *to = today.addDays(-2);
    } else if (w == QLatin1String("last week")) {
        *from = week.addDays(-7);
        *to = week.addDays(-1);
    } else if (w == QLatin1String("this month")) {
        *from = month;
        *to = month.addMonths(1).addDays(-1);
    } else if (w == QLatin1String("earlier this month")) {
        *from = month;
        *to = week.addDays(-8);
    } else if (w == QLatin1String("last month")) {
        *from = month.addMonths(-1);
        *to = month.addDays(-1);
    } else if (w == QLatin1String("this year")) {
        *from = year;
        *to = QDate(today.year(), 12, 31);
    } else if (w == QLatin1String("earlier this year")) {
        *from = year;
        *to = month.addMonths(-1).addDays(-1);
    } else if (w == QLatin1String("last year")) {
        *from = QDate(today.year() - 1, 1, 1);
        *to = QDate(today.year() - 1, 12, 31);
    } else if (w == QLatin1String("a long time ago")) {
        *from = QDate();
        *to = QDate(today.year() - 1, 12, 31);
    } else {
        return false;
    }
    return true;
}

// One date as people write it: ISO, the way this PC writes dates, then
// day first or month first by the same locale; a year alone is all of it.
bool parseDate(const QString &text, const QDate &today, QDate *from, QDate *to)
{
    if (dateWord(text, today, from, to)) {
        return true;
    }
    static const QRegularExpression year(QStringLiteral("^\\d{4}$"));
    if (year.match(text).hasMatch()) {
        const int y = text.toInt();
        *from = QDate(y, 1, 1);
        *to = QDate(y, 12, 31);
        return true;
    }
    const QLocale locale = RegionLocale::time();
    const bool monthFirst = locale.dateFormat(QLocale::ShortFormat).trimmed().startsWith(QLatin1Char('M'));
    QStringList formats = {QStringLiteral("yyyy-M-d"), QStringLiteral("yyyy/M/d")};
    for (const QString &sep : {QStringLiteral("/"), QStringLiteral("."), QStringLiteral("-")}) {
        const QString dmy = QStringLiteral("d%1M%1yyyy").arg(sep);
        const QString mdy = QStringLiteral("M%1d%1yyyy").arg(sep);
        formats << (monthFirst ? mdy : dmy) << (monthFirst ? dmy : mdy);
    }
    for (const QString &format : std::as_const(formats)) {
        const QDate d = QDate::fromString(text, format);
        if (d.isValid()) {
            *from = *to = d;
            return true;
        }
    }
    const QDate local = locale.toDate(text, QLocale::ShortFormat);
    if (local.isValid()) {
        *from = *to = local;
        return true;
    }
    return false;
}

constexpr qint64 KB = 1024;
constexpr qint64 MB = 1024 * KB;
constexpr qint64 GB = 1024 * MB;
constexpr qint64 noLimit = std::numeric_limits<qint64>::max();

bool sizeWord(const QString &word, qint64 *lo, qint64 *hi)
{
    const QString w = word.toLower();
    struct Band {
        const char *name;
        qint64 lo;
        qint64 hi;
    };
    // File Explorer's own bands, as Group by Size uses them.
    static const Band bands[] = {{"empty", 0, 1}, {"tiny", 1, 16 * KB}, {"small", 16 * KB, MB}, {"medium", MB, 128 * MB},
                                 {"large", 128 * MB, GB}, {"huge", GB, 4 * GB}, {"gigantic", 4 * GB, noLimit}};
    for (const Band &band : bands) {
        if (w == QLatin1String(band.name)) {
            *lo = band.lo;
            *hi = band.hi;
            return true;
        }
    }
    return false;
}

// "10MB", "1.5 GB", "300": the bytes, and the size of the unit so an
// exact value matches anything that rounds to it.
bool parseSize(const QString &text, qint64 *bytes, qint64 *unit)
{
    static const QRegularExpression re(QStringLiteral("^\\s*(\\d+(?:[.,]\\d+)?)\\s*([kmgt]?)(?:i?b(?:ytes?)?)?\\s*$"), QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(text);
    if (!m.hasMatch()) {
        return false;
    }
    const double value = m.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
    const QString u = m.captured(2).toLower();
    qint64 scale = 1;
    if (u == QLatin1String("k")) {
        scale = KB;
    } else if (u == QLatin1String("m")) {
        scale = MB;
    } else if (u == QLatin1String("g")) {
        scale = GB;
    } else if (u == QLatin1String("t")) {
        scale = 1024 * GB;
    }
    *bytes = qint64(value * double(scale));
    *unit = scale;
    return true;
}

QString stripOperator(const QString &value, QString *op)
{
    int i = 0;
    while (i < value.size() && QStringLiteral("<>=").contains(value.at(i))) {
        ++i;
    }
    *op = value.left(i);
    return value.mid(i).trimmed();
}

QString normalisedExt(QString ext)
{
    if (ext.startsWith(QLatin1Char('*'))) {
        ext.remove(0, 1);
    }
    if (ext.startsWith(QLatin1Char('.'))) {
        ext.remove(0, 1);
    }
    return ext.toLower();
}

bool mimeIs(const QMimeType &mime, const char *name)
{
    return mime.inherits(QLatin1String(name));
}

bool isPlaylist(const QMimeType &mime)
{
    return mimeIs(mime, "audio/x-mpegurl") || mimeIs(mime, "audio/x-scpls") || mimeIs(mime, "application/vnd.apple.mpegurl") || mimeIs(mime, "application/xspf+xml")
        || mimeIs(mime, "audio/x-ms-asx");
}

bool isDocumentType(const QMimeType &mime)
{
    const QString n = mime.name();
    return n == QLatin1String("text/plain") || mimeIs(mime, "application/pdf") || mimeIs(mime, "application/epub+zip") || mimeIs(mime, "application/msword")
        || mimeIs(mime, "application/rtf") || mimeIs(mime, "text/markdown") || mimeIs(mime, "text/csv") || mimeIs(mime, "application/vnd.ms-excel")
        || mimeIs(mime, "application/vnd.ms-powerpoint") || n.startsWith(QLatin1String("application/vnd.oasis.opendocument"))
        || n.startsWith(QLatin1String("application/vnd.openxmlformats-officedocument")) || n.startsWith(QLatin1String("application/vnd.ms-word"));
}

// Windows' kinds, by what the file is.
bool matchesKind(const QString &kind, const SearchItem &item)
{
    const QString k = kind.toLower();
    if (k == QLatin1String("folder")) {
        return item.isDir;
    }
    if (item.isDir) {
        return false;
    }
    if (k == QLatin1String("link") || k == QLatin1String("shortcut")) {
        return item.isLink || item.mime == QLatin1String("application/x-desktop");
    }
    const QMimeType mime = QMimeDatabase().mimeTypeForName(item.mime);
    if (k == QLatin1String("picture") || k == QLatin1String("image") || k == QLatin1String("photo")) {
        return item.mime.startsWith(QLatin1String("image/"));
    }
    if (k == QLatin1String("video") || k == QLatin1String("movie")) {
        return item.mime.startsWith(QLatin1String("video/"));
    }
    if (k == QLatin1String("playlist")) {
        return isPlaylist(mime);
    }
    if (k == QLatin1String("music") || k == QLatin1String("audio") || k == QLatin1String("song")) {
        return item.mime.startsWith(QLatin1String("audio/")) && !isPlaylist(mime);
    }
    if (k == QLatin1String("document") || k == QLatin1String("doc")) {
        return isDocumentType(mime);
    }
    if (k == QLatin1String("program") || k == QLatin1String("app") || k == QLatin1String("application")) {
        return mimeIs(mime, "application/x-executable") || mimeIs(mime, "application/x-pie-executable") || mimeIs(mime, "application/x-msdownload")
            || mimeIs(mime, "application/x-ms-dos-executable") || mimeIs(mime, "application/x-msi") || mimeIs(mime, "application/vnd.appimage")
            || mimeIs(mime, "application/x-iso9660-appimage") || mimeIs(mime, "application/vnd.debian.binary-package") || mimeIs(mime, "application/vnd.flatpak.ref");
    }
    if (k == QLatin1String("email") || k == QLatin1String("e-mail") || k == QLatin1String("communication")) {
        return mimeIs(mime, "message/rfc822") || mimeIs(mime, "application/mbox") || mimeIs(mime, "application/vnd.ms-outlook");
    }
    if (k == QLatin1String("contact")) {
        return mimeIs(mime, "text/vcard");
    }
    if (k == QLatin1String("calendar")) {
        return mimeIs(mime, "text/calendar");
    }
    if (k == QLatin1String("compressed") || k == QLatin1String("archive") || k == QLatin1String("zip")) {
        return mimeIs(mime, "application/zip") || mimeIs(mime, "application/x-7z-compressed") || mimeIs(mime, "application/vnd.rar")
            || mimeIs(mime, "application/x-tar") || mimeIs(mime, "application/x-compressed-tar") || mimeIs(mime, "application/x-xz-compressed-tar")
            || mimeIs(mime, "application/x-bzip-compressed-tar") || mimeIs(mime, "application/zstd") || mimeIs(mime, "application/gzip");
    }
    if (k == QLatin1String("text")) {
        return mimeIs(mime, "text/plain");
    }
    return false;
}

QString balooType(const QString &kind)
{
    const QString k = kind.toLower();
    if (k == QLatin1String("picture") || k == QLatin1String("image") || k == QLatin1String("photo")) {
        return QStringLiteral("Image");
    }
    if (k == QLatin1String("video") || k == QLatin1String("movie")) {
        return QStringLiteral("Video");
    }
    if (k == QLatin1String("music") || k == QLatin1String("audio") || k == QLatin1String("song")) {
        return QStringLiteral("Audio");
    }
    if (k == QLatin1String("document") || k == QLatin1String("doc")) {
        return QStringLiteral("Document");
    }
    if (k == QLatin1String("folder")) {
        return QStringLiteral("Folder");
    }
    return QString();
}

// Baloo's query syntax treats a few characters as its own.
QString balooWord(const QString &word, bool quoted)
{
    static const QRegularExpression plain(QStringLiteral("^[\\w.-]+$"));
    if (!quoted && plain.match(word).hasMatch()) {
        return word;
    }
    QString escaped = word;
    escaped.remove(QLatin1Char('"'));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}
}

struct SearchQuery::Node {
    enum Type { And, Or, Not, Text, Filter } type = Text;
    QList<NodePtr> children;
    QString text;
    bool quoted = false;
    Field field = Field::None;
    QString op;
    bool valid = true;
    QDate from;
    QDate to;
    qint64 lo = 0;
    qint64 hi = noLimit;
    QRegularExpression pattern;
};

namespace
{
using NodePtr = SearchQuery::NodePtr;

NodePtr makeFilter(const Token &t, const QDate &today)
{
    auto node = NodePtr::create();
    node->type = SearchQuery::Node::Filter;
    node->field = t.field;
    QString op;
    const QString value = stripOperator(t.text, &op);
    if (value.isEmpty()) {
        return {};
    }
    node->op = op;
    node->text = value;
    switch (t.field) {
    case Field::Date: {
        const int dots = int(value.indexOf(QLatin1String("..")));
        QDate a, b, c, d;
        if (dots > 0) {
            node->valid = parseDate(value.left(dots).trimmed(), today, &a, &b) && parseDate(value.mid(dots + 2).trimmed(), today, &c, &d);
            node->from = a;
            node->to = d;
        } else {
            node->valid = parseDate(value, today, &a, &b);
            node->from = a;
            node->to = b;
        }
        break;
    }
    case Field::Size: {
        const int dots = int(value.indexOf(QLatin1String("..")));
        qint64 bytes = 0, unit = 1, bytes2 = 0, unit2 = 1;
        if (sizeWord(value, &node->lo, &node->hi)) {
            break;
        }
        if (dots > 0) {
            node->valid = parseSize(value.left(dots), &bytes, &unit) && parseSize(value.mid(dots + 2), &bytes2, &unit2);
            node->lo = bytes;
            node->hi = bytes2 + unit2;
        } else if (parseSize(value, &bytes, &unit)) {
            node->lo = bytes;
            // Compared, a size is a point; on its own it is everything
            // that rounds to it, as "10MB" is written in the Size column.
            node->hi = bytes + (op.isEmpty() ? unit : 1);
        } else {
            node->valid = false;
        }
        break;
    }
    case Field::Ext:
        node->text = normalisedExt(value);
        break;
    case Field::Name:
        if (hasWildcard(value)) {
            node->pattern = wildcard(value);
        }
        break;
    default:
        break;
    }
    return node;
}

NodePtr combine(SearchQuery::Node::Type type, QList<NodePtr> children)
{
    children.removeAll(NodePtr());
    if (children.isEmpty()) {
        return {};
    }
    if (children.size() == 1) {
        return children.constFirst();
    }
    auto node = NodePtr::create();
    node->type = type;
    node->children = children;
    return node;
}

class Parser
{
public:
    Parser(const QList<Token> &tokens, const QDate &today)
        : m_tokens(tokens)
        , m_today(today)
    {
    }

    NodePtr parse()
    {
        QList<NodePtr> parts;
        while (m_pos < m_tokens.size()) {
            parts.append(orExpr());
            // A stray ")" ends nothing; step over it.
            if (m_pos < m_tokens.size() && m_tokens.at(m_pos).kind == Token::Close) {
                ++m_pos;
            }
        }
        return combine(SearchQuery::Node::And, parts);
    }

    QStringList terms;
    bool hasTags = false;

private:
    bool at(Token::Kind kind) const { return m_pos < m_tokens.size() && m_tokens.at(m_pos).kind == kind; }

    NodePtr orExpr()
    {
        QList<NodePtr> parts{andExpr()};
        while (at(Token::Or)) {
            ++m_pos;
            parts.append(andExpr());
        }
        return combine(SearchQuery::Node::Or, parts);
    }

    NodePtr andExpr()
    {
        QList<NodePtr> parts;
        while (m_pos < m_tokens.size() && !at(Token::Or) && !at(Token::Close)) {
            if (at(Token::And)) {
                ++m_pos;
                continue;
            }
            parts.append(unary());
        }
        return combine(SearchQuery::Node::And, parts);
    }

    NodePtr unary()
    {
        if (at(Token::Not)) {
            ++m_pos;
            if (m_pos >= m_tokens.size() || at(Token::Or) || at(Token::Close) || at(Token::And)) {
                return {};
            }
            const NodePtr inner = unary();
            if (!inner) {
                return {};
            }
            auto node = NodePtr::create();
            node->type = SearchQuery::Node::Not;
            node->children = {inner};
            return node;
        }
        return primary();
    }

    NodePtr primary()
    {
        const Token t = m_tokens.at(m_pos++);
        switch (t.kind) {
        case Token::Open: {
            const NodePtr inner = orExpr();
            if (at(Token::Close)) {
                ++m_pos;
            }
            return inner;
        }
        case Token::Filter:
            if (t.field == Field::Tags) {
                hasTags = true;
            }
            return makeFilter(t, m_today);
        case Token::Word: {
            if (t.text.trimmed().isEmpty()) {
                return {};
            }
            auto node = NodePtr::create();
            node->type = SearchQuery::Node::Text;
            node->text = t.quoted ? t.text : t.text.trimmed();
            node->quoted = t.quoted;
            if (!t.quoted && hasWildcard(node->text)) {
                node->pattern = wildcard(node->text);
            } else {
                terms.append(node->text);
            }
            return node;
        }
        default:
            return {};
        }
    }

    QList<Token> m_tokens;
    QDate m_today;
    int m_pos = 0;
};

bool nameContains(const SearchItem &item, const QString &text)
{
    return item.fileName.contains(text, Qt::CaseInsensitive) || (!item.displayName.isEmpty() && item.displayName.contains(text, Qt::CaseInsensitive));
}

bool nameMatches(const SearchItem &item, const QRegularExpression &pattern)
{
    return pattern.match(item.fileName).hasMatch() || (!item.displayName.isEmpty() && pattern.match(item.displayName).hasMatch());
}

template<typename T>
bool compareRange(const QString &op, const T &value, const T &lo, const T &hiInclusive)
{
    if (op == QLatin1String(">")) {
        return value > hiInclusive;
    }
    if (op == QLatin1String(">=")) {
        return value >= lo;
    }
    if (op == QLatin1String("<")) {
        return value < lo;
    }
    if (op == QLatin1String("<=")) {
        return value <= hiInclusive;
    }
    return value >= lo && value <= hiInclusive;
}

SearchMatch evaluate(const SearchQuery::Node &node, const SearchItem &item, const SearchQuery::Reader *reader)
{
    using Node = SearchQuery::Node;
    switch (node.type) {
    case Node::And: {
        SearchMatch result = SearchMatch::Yes;
        for (const NodePtr &child : node.children) {
            const SearchMatch m = evaluate(*child, item, reader);
            if (m == SearchMatch::No) {
                return SearchMatch::No;
            }
            if (m == SearchMatch::Unknown) {
                result = SearchMatch::Unknown;
            }
        }
        return result;
    }
    case Node::Or: {
        SearchMatch result = SearchMatch::No;
        for (const NodePtr &child : node.children) {
            const SearchMatch m = evaluate(*child, item, reader);
            if (m == SearchMatch::Yes) {
                return SearchMatch::Yes;
            }
            if (m == SearchMatch::Unknown) {
                result = SearchMatch::Unknown;
            }
        }
        return result;
    }
    case Node::Not: {
        const SearchMatch m = evaluate(*node.children.constFirst(), item, reader);
        return m == SearchMatch::Unknown ? m : fromBool(m == SearchMatch::No);
    }
    case Node::Text:
        if (node.pattern.isValid() && !node.pattern.pattern().isEmpty()) {
            return fromBool(nameMatches(item, node.pattern));
        }
        if (nameContains(item, node.text)) {
            return SearchMatch::Yes;
        }
        if (item.isDir) {
            return SearchMatch::No;
        }
        if (!reader || !reader->contains) {
            return SearchMatch::Unknown;
        }
        return fromBool(reader->contains(node.text));
    case Node::Filter:
        break;
    }

    if (!node.valid) {
        return SearchMatch::No;
    }
    switch (node.field) {
    case Field::Kind:
        return fromBool(matchesKind(node.text, item));
    case Field::Date: {
        if (!item.modified.isValid()) {
            return SearchMatch::No;
        }
        const QDate day = item.modified.toLocalTime().date();
        const QDate from = node.from.isValid() ? node.from : QDate(1, 1, 1);
        const QDate to = node.to.isValid() ? node.to : QDate(9999, 12, 31);
        return fromBool(compareRange(node.op, day, from, to));
    }
    case Field::Size:
        if (item.isDir) {
            return SearchMatch::No;
        }
        return fromBool(compareRange(node.op, item.size, node.lo, node.hi == noLimit ? noLimit : node.hi - 1));
    case Field::Ext:
        return fromBool(!item.isDir && item.fileName.endsWith(QLatin1Char('.') + node.text, Qt::CaseInsensitive));
    case Field::Type: {
        if (node.text.startsWith(QLatin1Char('.')) || node.text.startsWith(QLatin1String("*."))) {
            return fromBool(!item.isDir && item.fileName.endsWith(QLatin1Char('.') + normalisedExt(node.text), Qt::CaseInsensitive));
        }
        if (!item.isDir && item.fileName.endsWith(QLatin1Char('.') + node.text, Qt::CaseInsensitive)) {
            return SearchMatch::Yes;
        }
        const QMimeType mime = QMimeDatabase().mimeTypeForName(item.isDir ? QStringLiteral("inode/directory") : item.mime);
        return fromBool(mime.name().contains(node.text, Qt::CaseInsensitive) || mime.comment().contains(node.text, Qt::CaseInsensitive));
    }
    case Field::Name:
        if (node.pattern.isValid() && !node.pattern.pattern().isEmpty()) {
            return fromBool(nameMatches(item, node.pattern));
        }
        return fromBool(nameContains(item, node.text));
    case Field::Folder:
        return fromBool(item.folder.contains(node.text, Qt::CaseInsensitive));
    case Field::Tags: {
        if (!reader || !reader->tags) {
            return SearchMatch::Unknown;
        }
        const QStringList tags = reader->tags();
        for (const QString &tag : tags) {
            if (tag.contains(node.text, Qt::CaseInsensitive)) {
                return SearchMatch::Yes;
            }
        }
        return SearchMatch::No;
    }
    case Field::None:
        break;
    }
    return SearchMatch::No;
}

QString balooText(const SearchQuery::Node &node)
{
    using Node = SearchQuery::Node;
    switch (node.type) {
    case Node::And: {
        QStringList parts;
        for (const NodePtr &child : node.children) {
            const QString part = balooText(*child);
            if (!part.isEmpty()) {
                parts.append(part);
            }
        }
        if (parts.size() > 1) {
            return QLatin1Char('(') + parts.join(QLatin1String(" AND ")) + QLatin1Char(')');
        }
        return parts.value(0);
    }
    case Node::Or: {
        QStringList parts;
        for (const NodePtr &child : node.children) {
            const QString part = balooText(*child);
            // One side the index cannot narrow means the whole OR cannot be.
            if (part.isEmpty()) {
                return QString();
            }
            parts.append(part);
        }
        return QLatin1Char('(') + parts.join(QLatin1String(" OR ")) + QLatin1Char(')');
    }
    case Node::Not:
        return QString();
    case Node::Text:
        if (node.pattern.isValid() && !node.pattern.pattern().isEmpty()) {
            return QString();
        }
        return balooWord(node.text, node.quoted);
    case Node::Filter:
        if (!node.valid || !node.op.isEmpty()) {
            return QString();
        }
        if (node.field == Field::Name && node.pattern.pattern().isEmpty()) {
            return QStringLiteral("filename:") + balooWord(node.text, true);
        }
        if (node.field == Field::Tags) {
            return QStringLiteral("tag:") + balooWord(node.text, true);
        }
        return QString();
    }
    return QString();
}
}

SearchQuery SearchQuery::parse(const QString &text, const QDate &today)
{
    SearchQuery query;
    Parser parser(tokenize(text), today);
    query.m_root = parser.parse();
    query.m_terms = parser.terms;
    query.m_hasTags = parser.hasTags;
    return query;
}

SearchMatch SearchQuery::match(const SearchItem &item, const Reader *reader) const
{
    return m_root ? evaluate(*m_root, item, reader) : SearchMatch::Yes;
}

QString SearchQuery::balooQuery() const
{
    return m_root ? balooText(*m_root) : QString();
}

QStringList SearchQuery::balooTypes() const
{
    if (!m_root) {
        return {};
    }
    QList<NodePtr> top = m_root->type == Node::And ? m_root->children : QList<NodePtr>{m_root};
    for (const NodePtr &node : std::as_const(top)) {
        if (node->type == Node::Filter && node->field == Field::Kind && node->op.isEmpty()) {
            const QString type = balooType(node->text);
            if (!type.isEmpty()) {
                return {type};
            }
        }
    }
    return {};
}

QString SearchQuery::withFilter(const QString &text, const QString &field, const QString &value)
{
    const Field wanted = fieldFor(field);
    QString out = text;
    const QList<Token> tokens = tokenize(text);
    for (auto it = tokens.crbegin(); it != tokens.crend(); ++it) {
        if (it->kind == Token::Filter && it->field == wanted) {
            int end = it->end;
            while (end < out.size() && out.at(end).isSpace()) {
                ++end;
            }
            out.remove(it->start, end - it->start);
        }
    }
    out = out.trimmed();
    if (!out.isEmpty()) {
        out += QLatin1Char(' ');
    }
    return out + field + QLatin1Char(':') + value;
}
