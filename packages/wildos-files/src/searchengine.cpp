#include "searchengine.h"

#include "settings.h"

#include <KConfig>
#include <KConfigGroup>
#include <KFileMetaData/ExtractorCollection>
#include <KFileMetaData/SimpleExtractionResult>
#include <KIO/CommandLauncherJob>
#include <KIO/ListJob>
#include <KIO/UDSEntry>
#include <KSharedConfig>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QMutex>
#include <QStandardPaths>
#include <QThread>
#include <QUrlQuery>
#include <QWaitCondition>

#include <atomic>
#include <sys/xattr.h>

namespace
{
// Files bigger than these are not opened to look inside: a log or a
// database dump that size is not what a person searching for a word means,
// and reading it would hold the rest of the search up.
constexpr qint64 textLimit = 16LL * 1024 * 1024;
constexpr qint64 documentLimit = 64LL * 1024 * 1024;
constexpr int historyLimit = 20;

bool isSystemName(const QString &name)
{
    static const QStringList names = {QStringLiteral("$RECYCLE.BIN"), QStringLiteral("desktop.ini"), QStringLiteral("Thumbs.db"), QStringLiteral(".directory"),
                                      QStringLiteral(".hidden")};
    return names.contains(name, Qt::CaseInsensitive);
}

bool inRecycleBin(const QString &relative)
{
    return relative.startsWith(QStringLiteral("$RECYCLE.BIN/"), Qt::CaseInsensitive) || relative.contains(QStringLiteral("/$RECYCLE.BIN/"), Qt::CaseInsensitive);
}

QString withSlash(const QString &path)
{
    return path.endsWith(QLatin1Char('/')) ? path : path + QLatin1Char('/');
}

QStringList balooFolders(const KConfigGroup &general, const char *key, const QStringList &fallback)
{
    QStringList out;
    const QStringList list = general.readPathEntry(key, fallback);
    for (const QString &folder : list) {
        QString path = folder.startsWith(QLatin1String("file:")) ? QUrl(folder).toLocalFile() : folder;
        if (path.startsWith(QLatin1String("~"))) {
            path.replace(0, 1, QDir::homePath());
        }
        out.append(withSlash(QDir::cleanPath(path)));
    }
    return out;
}

QString balooIndexPath()
{
    const QString moved = QString::fromLocal8Bit(qgetenv("BALOO_DB_PATH"));
    if (!moved.isEmpty()) {
        return moved + QStringLiteral("/index");
    }
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/baloo/index");
}

bool isTextLike(const QMimeType &mime)
{
    return mime.inherits(QStringLiteral("text/plain")) || mime.inherits(QStringLiteral("application/json")) || mime.inherits(QStringLiteral("application/xml"))
        || mime.inherits(QStringLiteral("application/x-shellscript")) || mime.inherits(QStringLiteral("application/javascript"));
}

bool isExtractable(const QMimeType &mime)
{
    const QString n = mime.name();
    return mime.inherits(QStringLiteral("application/pdf")) || mime.inherits(QStringLiteral("application/epub+zip")) || mime.inherits(QStringLiteral("application/rtf"))
        || n.startsWith(QLatin1String("application/vnd.oasis.opendocument")) || n.startsWith(QLatin1String("application/vnd.openxmlformats-officedocument"))
        || mime.inherits(QStringLiteral("application/x-mobipocket-ebook")) || mime.inherits(QStringLiteral("application/x-fictionbook+xml"));
}

QStringList readTags(const QString &path)
{
    char buffer[4096];
    const QByteArray name = QFile::encodeName(path);
    const ssize_t n = getxattr(name.constData(), "user.xdg.tags", buffer, sizeof(buffer));
    if (n <= 0) {
        return {};
    }
    return QString::fromUtf8(buffer, n).split(QLatin1Char(','), Qt::SkipEmptyParts);
}
}

SearchItem searchItemFor(const KFileItem &item)
{
    SearchItem s;
    s.fileName = item.url().fileName();
    if (s.fileName.isEmpty()) {
        s.fileName = item.name();
    }
    const QUrl parent = item.url().adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
    s.folder = parent.isLocalFile() ? parent.toLocalFile() : parent.toDisplayString(QUrl::PreferLocalFile);
    s.isDir = item.isDir();
    s.isLink = item.isLink();
    s.mime = item.determineMimeType().name();
    s.size = s.isDir ? 0 : qint64(item.size());
    s.modified = item.time(KFileItem::ModificationTime);
    return s;
}

// Opens files to look inside them, one at a time on a thread of its own,
// so a slow drive or a big PDF never holds up the window. It outlives the
// search that started it only for as long as the file it is reading.
class ContentScanner : public QThread
{
    Q_OBJECT

public:
    ContentScanner(const SearchQuery &query, bool contents)
        : m_query(query)
        , m_contents(contents)
    {
        connect(this, &QThread::finished, this, &QObject::deleteLater);
    }

    void add(int id, const SearchItem &item, const QString &path)
    {
        QMutexLocker lock(&m_mutex);
        m_queue.append({id, item, path});
        m_wake.wakeOne();
    }

    // No more files are coming; the thread ends once the queue is empty.
    void close()
    {
        QMutexLocker lock(&m_mutex);
        m_closed = true;
        m_wake.wakeOne();
    }

    void cancel()
    {
        m_cancelled = true;
        close();
    }

    bool idle()
    {
        QMutexLocker lock(&m_mutex);
        return m_queue.isEmpty() && !m_busy;
    }

Q_SIGNALS:
    void scanned(int id, bool matched);
    void drained();

protected:
    void run() override
    {
        KFileMetaData::ExtractorCollection extractors;
        const QMimeDatabase mimes;
        for (;;) {
            Work work;
            {
                QMutexLocker lock(&m_mutex);
                while (m_queue.isEmpty() && !m_closed && !m_cancelled) {
                    m_wake.wait(&m_mutex);
                }
                if (m_cancelled || (m_queue.isEmpty() && m_closed)) {
                    return;
                }
                work = m_queue.takeFirst();
                m_busy = true;
            }
            bool loaded = false;
            QString text;
            const QMimeType mime = mimes.mimeTypeForName(work.item.mime);
            SearchQuery::Reader reader;
            reader.contains = [&](const QString &term) {
                if (!m_contents) {
                    return false;
                }
                if (!loaded) {
                    loaded = true;
                    text = read(work.path, mime, work.item.size, extractors);
                }
                return !text.isEmpty() && text.contains(term.simplified(), Qt::CaseInsensitive);
            };
            reader.tags = [&] {
                return readTags(work.path);
            };
            const bool matched = !m_cancelled && m_query.match(work.item, &reader) == SearchMatch::Yes;
            bool empty;
            {
                QMutexLocker lock(&m_mutex);
                m_busy = false;
                empty = m_queue.isEmpty();
            }
            if (!m_cancelled) {
                Q_EMIT scanned(work.id, matched);
                if (empty) {
                    Q_EMIT drained();
                }
            }
        }
    }

private:
    struct Work {
        int id = 0;
        SearchItem item;
        QString path;
    };

    QString read(const QString &path, const QMimeType &mime, qint64 size, KFileMetaData::ExtractorCollection &extractors)
    {
        if (isTextLike(mime)) {
            if (size > textLimit) {
                return {};
            }
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) {
                return {};
            }
            const QByteArray bytes = file.read(textLimit);
            // A file that calls itself text but holds NUL bytes is not one.
            if (bytes.left(8192).contains('\0')) {
                return {};
            }
            return QString::fromUtf8(bytes).simplified();
        }
        if (isExtractable(mime) && size <= documentLimit) {
            const auto found = extractors.fetchExtractors(mime.name());
            if (found.isEmpty()) {
                return {};
            }
            KFileMetaData::SimpleExtractionResult result(path, mime.name(), KFileMetaData::ExtractionResult::ExtractPlainText);
            for (KFileMetaData::Extractor *extractor : found) {
                if (m_cancelled) {
                    return {};
                }
                extractor->extract(&result);
                if (!result.text().isEmpty()) {
                    break;
                }
            }
            return result.text().simplified();
        }
        return {};
    }

    const SearchQuery m_query;
    const bool m_contents;
    std::atomic<bool> m_cancelled = false;
    QMutex m_mutex;
    QWaitCondition m_wake;
    QList<Work> m_queue;
    bool m_closed = false;
    bool m_busy = false;
};

SearchJob::SearchJob(const QUrl &folder, const QString &text, bool contents, bool hidden, QObject *parent)
    : QObject(parent)
    , m_folder(folder)
    , m_query(SearchQuery::parse(text))
    , m_contents(contents)
    , m_hidden(hidden)
{
    m_flush.setSingleShot(true);
    m_flush.setInterval(120);
    connect(&m_flush, &QTimer::timeout, this, &SearchJob::flush);
}

SearchJob::~SearchJob()
{
    if (m_job) {
        m_job->disconnect(this);
        m_job->kill();
    }
    if (m_scanner) {
        m_scanner->disconnect(this);
        m_scanner->cancel();
    }
}

bool SearchJob::indexCovers(const QUrl &folder, bool contents)
{
    if (!folder.isLocalFile() || !QFileInfo::exists(balooIndexPath())) {
        return false;
    }
    const KConfig config(QStringLiteral("baloofilerc"), KConfig::NoGlobals);
    const KConfigGroup basic = config.group(QStringLiteral("Basic Settings"));
    const KConfigGroup general = config.group(QStringLiteral("General"));
    if (!basic.readEntry("Indexing-Enabled", true)) {
        return false;
    }
    if (contents && general.readEntry("only basic indexing", false)) {
        return false;
    }
    const QString path = withSlash(QDir::cleanPath(folder.toLocalFile()));
    if (!general.readEntry("index hidden folders", false) && path.contains(QLatin1String("/."))) {
        return false;
    }
    // The deepest folder listed decides, as Baloo's own rule does: a folder
    // inside an excluded one can be indexed again.
    int best = -1;
    bool included = false;
    for (const QString &f : balooFolders(general, "folders", {QDir::homePath()})) {
        if (path.startsWith(f) && f.size() > best) {
            best = int(f.size());
            included = true;
        }
    }
    for (const QString &f : balooFolders(general, "exclude folders", {})) {
        if (path.startsWith(f) && f.size() > best) {
            best = int(f.size());
            included = false;
        }
    }
    return included;
}

void SearchJob::start()
{
    m_indexed = indexCovers(m_folder, m_contents) && (!m_query.balooQuery().isEmpty() || !m_query.balooTypes().isEmpty());
    if (m_indexed) {
        startIndexed();
    } else {
        startWalk();
    }
}

void SearchJob::startIndexed()
{
    QJsonObject json;
    json.insert(QStringLiteral("searchString"), m_query.balooQuery());
    json.insert(QStringLiteral("includeFolder"), QDir::cleanPath(m_folder.toLocalFile()));
    const QStringList types = m_query.balooTypes();
    if (!types.isEmpty()) {
        json.insert(QStringLiteral("type"), QJsonArray::fromStringList(types));
    }
    json.insert(QStringLiteral("limit"), indexLimit);
    QUrl url(QStringLiteral("baloosearch:/"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("json"), QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact)));
    url.setQuery(query);

    m_listing = true;
    m_job = KIO::listDir(url, KIO::HideProgressInfo);
    connect(m_job, &KIO::ListJob::entries, this, &SearchJob::onIndexEntries);
    connect(m_job, &KJob::result, this, [this] {
        m_listing = false;
        checkDone();
    });
}

void SearchJob::startWalk()
{
    // Files that need opening wait for the scanner; it only starts when the
    // search can depend on what is inside a file.
    if ((m_contents && !m_query.terms().isEmpty()) || m_query.hasTags()) {
        m_scanner = new ContentScanner(m_query, m_contents);
        connect(m_scanner, &ContentScanner::scanned, this, &SearchJob::onScanned);
        connect(m_scanner, &ContentScanner::drained, this, &SearchJob::checkDone);
        m_scanner->start(QThread::LowPriority);
    }
    m_listing = true;
    m_job = KIO::listRecursive(m_folder, KIO::HideProgressInfo, m_hidden ? KIO::ListJob::ListFlags(KIO::ListJob::ListFlag::IncludeHidden) : KIO::ListJob::ListFlags());
    connect(m_job, &KIO::ListJob::entries, this, &SearchJob::onWalkEntries);
    connect(m_job, &KJob::result, this, [this] {
        m_listing = false;
        if (m_scanner) {
            m_scanner->close();
        }
        checkDone();
    });
}

void SearchJob::onWalkEntries(KIO::Job *, const QList<KIO::UDSEntry> &entries)
{
    const QString base = withSlash(m_folder.path());
    SearchQuery::Reader quick;
    if (!m_contents) {
        quick.contains = [](const QString &) {
            return false;
        };
    }
    for (const KIO::UDSEntry &entry : entries) {
        if (m_done) {
            return;
        }
        const QString relative = entry.stringValue(KIO::UDSEntry::UDS_NAME);
        if (relative == QStringLiteral(".") || relative == QStringLiteral("..")) {
            continue;
        }
        const auto slash = relative.lastIndexOf(QLatin1Char('/'));
        const QString leaf = relative.mid(slash + 1);
        if (isSystemName(leaf) || inRecycleBin(relative)) {
            continue;
        }
        QUrl url = m_folder;
        url.setPath(base + relative);
        KIO::UDSEntry copy = entry;
        copy.replace(KIO::UDSEntry::UDS_NAME, leaf);
        const KFileItem item(copy, url, false, false);
        const QString dir = slash < 0 ? QString(QLatin1String("")) : relative.left(slash);
        const SearchItem info = searchItemFor(item);
        switch (m_query.match(info, &quick)) {
        case SearchMatch::Yes:
            add(item, dir);
            break;
        case SearchMatch::Unknown:
            if (m_scanner && item.isLocalFile()) {
                const int id = m_nextId++;
                m_waiting.insert(id, {item, dir});
                m_scanner->add(id, info, item.localPath());
            }
            break;
        case SearchMatch::No:
            break;
        }
    }
}

void SearchJob::onIndexEntries(KIO::Job *, const QList<KIO::UDSEntry> &entries)
{
    const QString base = withSlash(QDir::cleanPath(m_folder.toLocalFile()));
    for (const KIO::UDSEntry &entry : entries) {
        if (m_done) {
            return;
        }
        QString path = entry.stringValue(KIO::UDSEntry::UDS_LOCAL_PATH);
        if (path.isEmpty()) {
            const QUrl url(entry.stringValue(KIO::UDSEntry::UDS_URL));
            path = url.isLocalFile() ? url.toLocalFile() : QString();
        }
        if (!path.startsWith(base)) {
            continue;
        }
        const QString relative = path.mid(base.size());
        const auto slash = relative.lastIndexOf(QLatin1Char('/'));
        if (relative.isEmpty() || isSystemName(relative.mid(slash + 1)) || inRecycleBin(relative)) {
            continue;
        }
        if (!m_hidden && (relative.startsWith(QLatin1Char('.')) || relative.contains(QLatin1String("/.")))) {
            continue;
        }
        KIO::UDSEntry copy = entry;
        copy.replace(KIO::UDSEntry::UDS_NAME, relative.mid(slash + 1));
        const KFileItem item(copy, QUrl::fromLocalFile(path), false, false);
        // The index has already matched words in names and contents, and
        // tags; the rest of the query (dates, sizes, kinds) is checked here.
        if (m_query.match(searchItemFor(item)) == SearchMatch::No) {
            continue;
        }
        add(item, slash < 0 ? QString(QLatin1String("")) : relative.left(slash));
    }
}

void SearchJob::onScanned(int id, bool matched)
{
    const SearchHit hit = m_waiting.take(id);
    if (matched && !m_done) {
        add(hit.item, hit.relativeDir);
    }
}

void SearchJob::add(const KFileItem &item, const QString &relativeDir)
{
    m_batch.append({item, relativeDir});
    ++m_count;
    if (m_count >= (m_indexed ? indexLimit : walkLimit)) {
        stop(true);
        return;
    }
    if (!m_flush.isActive()) {
        m_flush.start();
    }
}

void SearchJob::flush()
{
    m_flush.stop();
    if (m_batch.isEmpty()) {
        return;
    }
    const QList<SearchHit> batch = std::exchange(m_batch, {});
    Q_EMIT found(batch);
}

void SearchJob::checkDone()
{
    if (m_done || m_listing || (m_scanner && !m_scanner->idle()) || (m_scanner && !m_waiting.isEmpty())) {
        return;
    }
    stop(false);
}

void SearchJob::stop(bool limited)
{
    if (m_done) {
        return;
    }
    m_done = true;
    m_limited = limited;
    if (m_job) {
        m_job->disconnect(this);
        m_job->kill();
        m_job = nullptr;
    }
    if (m_scanner) {
        m_scanner->disconnect(this);
        m_scanner->cancel();
        m_scanner = nullptr;
    }
    flush();
    Q_EMIT finished();
}

SearchOptions *SearchOptions::instance()
{
    static SearchOptions *options = new SearchOptions;
    return options;
}

SearchOptions *SearchOptions::create(QQmlEngine *, QJSEngine *)
{
    auto options = instance();
    QJSEngine::setObjectOwnership(options, QJSEngine::CppOwnership);
    return options;
}

SearchOptions::SearchOptions(QObject *parent)
    : QObject(parent)
{
}

void SearchOptions::setFileContents(bool on)
{
    if (on != m_fileContents) {
        m_fileContents = on;
        Q_EMIT fileContentsChanged();
    }
}

QStringList SearchOptions::history() const
{
    if (!Settings::instance()->showRecent()) {
        return {};
    }
    return KConfigGroup(KSharedConfig::openConfig(QStringLiteral("wildosfilesrc")), QStringLiteral("Search")).readEntry("History", QStringList());
}

void SearchOptions::remember(const QString &text)
{
    const QString search = text.trimmed();
    if (search.isEmpty() || !Settings::instance()->showRecent()) {
        return;
    }
    KConfigGroup group(KSharedConfig::openConfig(QStringLiteral("wildosfilesrc")), QStringLiteral("Search"));
    QStringList list = group.readEntry("History", QStringList());
    if (!list.isEmpty() && list.constFirst() == search) {
        return;
    }
    list.removeAll(search);
    list.prepend(search);
    while (list.size() > historyLimit) {
        list.removeLast();
    }
    group.writeEntry("History", list);
    group.sync();
    Q_EMIT historyChanged();
}

void SearchOptions::clearHistory()
{
    KConfigGroup group(KSharedConfig::openConfig(QStringLiteral("wildosfilesrc")), QStringLiteral("Search"));
    group.deleteEntry("History");
    group.sync();
    Q_EMIT historyChanged();
}

QString SearchOptions::withFilter(const QString &text, const QString &field, const QString &value) const
{
    return SearchQuery::withFilter(text, field, value);
}

bool SearchOptions::indexed(const QUrl &folder) const
{
    return SearchJob::indexCovers(folder, false);
}

void SearchOptions::openIndexSettings() const
{
    auto job = new KIO::CommandLauncherJob(QStringLiteral("wildos-settings"), {QStringLiteral("--page"), QStringLiteral("searching")});
    job->setDesktopName(QStringLiteral("org.wildos.settings"));
    job->start();
}

#include "searchengine.moc"
