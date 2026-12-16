#pragma once

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QSharedPointer>
#include <QString>
#include <QStringList>

#include <functional>

// What a search knows about one file before opening it.
struct SearchItem {
    QString fileName;
    // The name shown, when it differs from the file's (a shortcut's title).
    QString displayName;
    // The folder it is in, as a path for local files.
    QString folder;
    QString mime;
    qint64 size = 0;
    QDateTime modified;
    bool isDir = false;
    bool isLink = false;
};

// The answer for one file. Unknown means the answer depends on something
// not read yet (what the file says inside, its tags).
enum class SearchMatch { No, Yes, Unknown };

// The search box's text, read the way File Explorer reads it: words and
// "quoted phrases" that must all appear, AND, OR and NOT between them,
// and Advanced Query Syntax filters for the common properties (kind:,
// datemodified:, size:, ext:, type:, name:, folderpath:, tags:).
class SearchQuery
{
public:
    struct Node;
    using NodePtr = QSharedPointer<Node>;

    // Reads one thing about a file that means opening it: whether its
    // contents hold a word, or its tags.
    struct Reader {
        std::function<bool(const QString &term)> contains;
        std::function<QStringList()> tags;
    };

    SearchQuery() = default;
    static SearchQuery parse(const QString &text, const QDate &today = QDate::currentDate());

    bool isEmpty() const { return !m_root; }
    // Words or phrases to look for in the names (and contents).
    QStringList terms() const { return m_terms; }
    bool hasTags() const { return m_hasTags; }

    // Without a reader, contents and tags are unknown.
    SearchMatch match(const SearchItem &item, const Reader *reader = nullptr) const;

    // The same search in Baloo's own syntax for its index. What Baloo
    // cannot express is left out, so the index gives back at least every
    // match and match() then narrows it. Empty when the index cannot narrow
    // the search at all.
    QString balooQuery() const;
    // Baloo's own types ("Image", "Document") for a kind: every match
    // must be, or empty.
    QStringList balooTypes() const;

    // The text with a filter for this property set to value, replacing any
    // filter already there for it (aliases count), as choosing from Search
    // options does on Windows. An empty value just adds "field:" for the
    // person to finish.
    static QString withFilter(const QString &text, const QString &field, const QString &value);

private:
    NodePtr m_root;
    QStringList m_terms;
    bool m_hasTags = false;
};
