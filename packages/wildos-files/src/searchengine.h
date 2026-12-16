#pragma once

#include "searchquery.h"

#include <KFileItem>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>
#include <QUrl>

class ContentScanner;
class KJob;
namespace KIO
{
class Job;
class ListJob;
class UDSEntry;
}

// One file a search found. relativeDir is the folder it is in, from the
// one searched; empty for a file directly in it.
struct SearchHit {
    KFileItem item;
    QString relativeDir;
};

// What a search knows about a file from its listing.
SearchItem searchItemFor(const KFileItem &item);

// One search through a folder and the folders inside it. With Baloo's
// index switched on for the folder it asks the index, which answers at
// once and knows what files say inside; otherwise it walks the folders as
// File Explorer does for places that are not indexed, opening files only
// when "File contents" is on. Deleting it stops the search.
class SearchJob : public QObject
{
    Q_OBJECT

public:
    // The most a walk through the folders shows; the index has a higher one.
    static constexpr int walkLimit = 5000;
    static constexpr int indexLimit = 100000;

    SearchJob(const QUrl &folder, const QString &text, bool contents, bool hidden, QObject *parent = nullptr);
    ~SearchJob() override;

    void start();
    bool indexed() const { return m_indexed; }
    bool limited() const { return m_limited; }

    // Whether Baloo's index covers this folder, so searching it can use
    // the index. contents: whether the index must hold what files say.
    static bool indexCovers(const QUrl &folder, bool contents);

Q_SIGNALS:
    void found(const QList<SearchHit> &hits);
    void finished();

private:
    void startIndexed();
    void startWalk();
    void onWalkEntries(KIO::Job *job, const QList<KIO::UDSEntry> &entries);
    void onIndexEntries(KIO::Job *job, const QList<KIO::UDSEntry> &entries);
    void onScanned(int id, bool matched);
    void add(const KFileItem &item, const QString &relativeDir);
    void flush();
    void checkDone();
    void stop(bool limited);

    QUrl m_folder;
    SearchQuery m_query;
    bool m_contents = false;
    bool m_hidden = false;
    bool m_indexed = false;
    bool m_limited = false;
    bool m_listing = false;
    bool m_done = false;
    int m_count = 0;
    QPointer<KIO::ListJob> m_job;
    ContentScanner *m_scanner = nullptr;
    QHash<int, SearchHit> m_waiting;
    int m_nextId = 0;
    QList<SearchHit> m_batch;
    QTimer m_flush;
};

// The search box's options and history, shared by every window: the
// Search options menu's File contents switch, recent searches and the way
// to Settings' Searching files page.
class SearchOptions : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Search)
    QML_SINGLETON

    // Off by default, as on Windows for places that are not indexed.
    Q_PROPERTY(bool fileContents READ fileContents WRITE setFileContents NOTIFY fileContentsChanged)
    Q_PROPERTY(QStringList history READ history NOTIFY historyChanged)

public:
    static SearchOptions *instance();
    static SearchOptions *create(QQmlEngine *, QJSEngine *);

    bool fileContents() const { return m_fileContents; }
    void setFileContents(bool on);
    // Newest first. Empty while Privacy's recently used files are off.
    QStringList history() const;

    // Keeps a search for Recent searches, unless Privacy turns history off.
    Q_INVOKABLE void remember(const QString &text);
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE QString withFilter(const QString &text, const QString &field, const QString &value) const;
    Q_INVOKABLE bool indexed(const QUrl &folder) const;
    // Settings at Privacy and security, Searching files.
    Q_INVOKABLE void openIndexSettings() const;

Q_SIGNALS:
    void fileContentsChanged();
    void historyChanged();

private:
    explicit SearchOptions(QObject *parent = nullptr);

    bool m_fileContents = false;
};

Q_DECLARE_METATYPE(SearchHit)
