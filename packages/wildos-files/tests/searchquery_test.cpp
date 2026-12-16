#include "searchquery.h"

#include <QTest>

namespace
{
SearchItem file(const QString &name, qint64 size = 1000, const QDateTime &modified = QDateTime(QDate(2026, 12, 16), QTime(12, 0)), const QString &mime = QStringLiteral("text/plain"))
{
    SearchItem item;
    item.fileName = name;
    item.folder = QStringLiteral("/home/dan/Documents/Work");
    item.size = size;
    item.modified = modified;
    item.mime = mime;
    return item;
}

SearchItem folder(const QString &name)
{
    SearchItem item = file(name, 0, QDateTime(QDate(2026, 12, 16), QTime(12, 0)), QStringLiteral("inode/directory"));
    item.isDir = true;
    return item;
}

const QDate today(2026, 12, 16);

SearchMatch run(const QString &text, const SearchItem &item, const SearchQuery::Reader *reader = nullptr)
{
    return SearchQuery::parse(text, today).match(item, reader);
}
}

class SearchQueryTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void words()
    {
        QCOMPARE(run(QStringLiteral("report"), file(QStringLiteral("Annual Report.pdf"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("annual report"), file(QStringLiteral("Annual Report.pdf"))), SearchMatch::Yes);
        // Not in the name: only the contents could say.
        QCOMPARE(run(QStringLiteral("annual budget"), file(QStringLiteral("Annual Report.pdf"))), SearchMatch::Unknown);
        QCOMPARE(run(QStringLiteral("budget"), folder(QStringLiteral("Reports"))), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("\"annual report\""), file(QStringLiteral("Annual Report.pdf"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("*.pdf"), file(QStringLiteral("Annual Report.pdf"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("*.pdf"), file(QStringLiteral("notes.txt"))), SearchMatch::No);
    }

    void booleans()
    {
        SearchQuery::Reader none;
        none.contains = [](const QString &) {
            return false;
        };
        QCOMPARE(run(QStringLiteral("cat OR dog"), file(QStringLiteral("dog.jpg")), &none), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("cat OR dog"), file(QStringLiteral("bird.jpg")), &none), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("cat AND dog"), file(QStringLiteral("dog.jpg")), &none), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("cat AND dog"), file(QStringLiteral("cat and dog.jpg")), &none), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("jpg NOT cat"), file(QStringLiteral("dog.jpg")), &none), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("jpg NOT cat"), file(QStringLiteral("cat.jpg")), &none), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("(cat OR dog) NOT bird"), file(QStringLiteral("dog bird.jpg")), &none), SearchMatch::No);
        // Lower case "or" is a word, as on Windows.
        QCOMPARE(run(QStringLiteral("cat or dog"), file(QStringLiteral("dog.jpg")), &none), SearchMatch::No);
        // Dangling operators are ignored while someone is still typing.
        QCOMPARE(run(QStringLiteral("dog OR"), file(QStringLiteral("dog.jpg")), &none), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("dog NOT"), file(QStringLiteral("dog.jpg")), &none), SearchMatch::Yes);
    }

    void contents()
    {
        SearchQuery::Reader reader;
        reader.contains = [](const QString &term) {
            return QStringLiteral("the quarterly budget is attached").contains(term, Qt::CaseInsensitive);
        };
        QCOMPARE(run(QStringLiteral("budget"), file(QStringLiteral("notes.txt")), &reader), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("\"quarterly budget\""), file(QStringLiteral("notes.txt")), &reader), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("\"budget quarterly\""), file(QStringLiteral("notes.txt")), &reader), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("NOT budget"), file(QStringLiteral("notes.txt")), &reader), SearchMatch::No);
    }

    void kinds()
    {
        QCOMPARE(run(QStringLiteral("kind:picture"), file(QStringLiteral("a.png"), 10, {}, QStringLiteral("image/png"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("kind:=picture"), file(QStringLiteral("a.png"), 10, {}, QStringLiteral("image/png"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("kind:picture"), file(QStringLiteral("a.mp3"), 10, {}, QStringLiteral("audio/mpeg"))), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("kind:music"), file(QStringLiteral("a.mp3"), 10, {}, QStringLiteral("audio/mpeg"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("kind:folder"), folder(QStringLiteral("Work"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("kind:folder"), file(QStringLiteral("a.txt"))), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("kind:document"), file(QStringLiteral("a.pdf"), 10, {}, QStringLiteral("application/pdf"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("kind:document"), file(QStringLiteral("a.odt"), 10, {}, QStringLiteral("application/vnd.oasis.opendocument.text"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("kind:video"), file(QStringLiteral("a.mkv"), 10, {}, QStringLiteral("video/x-matroska"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("kind:program"), file(QStringLiteral("setup.exe"), 10, {}, QStringLiteral("application/x-msdownload"))), SearchMatch::Yes);
    }

    void dates()
    {
        const auto at = [](int y, int m, int d) {
            return file(QStringLiteral("a.txt"), 10, QDateTime(QDate(y, m, d), QTime(9, 0)));
        };
        QCOMPARE(run(QStringLiteral("date:today"), at(2026, 12, 16)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("date:today"), at(2026, 12, 15)), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("datemodified:yesterday"), at(2026, 12, 15)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("datemodified:this month"), at(2026, 12, 1)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("datemodified:this month"), at(2026, 11, 30)), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("datemodified:last month"), at(2026, 11, 30)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("datemodified:this year"), at(2026, 1, 1)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("datemodified:last year"), at(2025, 6, 1)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("datemodified:last year"), at(2026, 6, 1)), SearchMatch::No);
        // A multi-word date ends where the words do; what follows is a word.
        QCOMPARE(run(QStringLiteral("date:this year a.txt"), at(2026, 6, 1)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("date:2026-06-01"), at(2026, 6, 1)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("date:>2026-06-01"), at(2026, 6, 1)), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("date:>=2026-06-01"), at(2026, 6, 1)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("date:<2026-06-01"), at(2026, 5, 31)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("date:2026-05-01..2026-05-31"), at(2026, 5, 31)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("date:2026-05-01..2026-05-31"), at(2026, 6, 1)), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("date:2025"), at(2025, 3, 3)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("date:nonsense"), at(2025, 3, 3)), SearchMatch::No);
    }

    void sizes()
    {
        const auto sized = [](qint64 bytes) {
            return file(QStringLiteral("a.bin"), bytes);
        };
        QCOMPARE(run(QStringLiteral("size:empty"), sized(0)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:empty"), sized(1)), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("size:tiny"), sized(1000)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:small"), sized(100 * 1024)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:medium"), sized(5 * 1024 * 1024)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:large"), sized(200LL * 1024 * 1024)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:huge"), sized(2LL * 1024 * 1024 * 1024)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:gigantic"), sized(5LL * 1024 * 1024 * 1024)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:>10MB"), sized(11LL * 1024 * 1024)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:>10MB"), sized(10LL * 1024 * 1024)), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("size:<1KB"), sized(500)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:>=1.5GB"), sized(2LL * 1024 * 1024 * 1024)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:10MB"), sized(10LL * 1024 * 1024 + 5000)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:1MB..5MB"), sized(3LL * 1024 * 1024)), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("size:large"), folder(QStringLiteral("Big"))), SearchMatch::No);
    }

    void properties()
    {
        QCOMPARE(run(QStringLiteral("ext:.pdf"), file(QStringLiteral("a.PDF"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("ext:pdf"), file(QStringLiteral("a.pdf.txt"))), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("type:.pdf"), file(QStringLiteral("a.pdf"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("type:pdf"), file(QStringLiteral("a.pdf"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("name:report"), file(QStringLiteral("report.txt"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("name:report"), file(QStringLiteral("notes.txt"))), SearchMatch::No);
        QCOMPARE(run(QStringLiteral("name:\"my report\""), file(QStringLiteral("my report.txt"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("folderpath:work"), file(QStringLiteral("a.txt"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("folderpath:music"), file(QStringLiteral("a.txt"))), SearchMatch::No);
        // An unknown prefix is just part of a word.
        QCOMPARE(run(QStringLiteral("12:30"), file(QStringLiteral("meeting 12:30.txt"))), SearchMatch::Yes);
        // A filter with nothing after it yet changes nothing.
        QCOMPARE(run(QStringLiteral("report type:"), file(QStringLiteral("report.txt"))), SearchMatch::Yes);
        QCOMPARE(run(QStringLiteral("tags:holiday"), file(QStringLiteral("a.jpg"))), SearchMatch::Unknown);
        SearchQuery::Reader reader;
        reader.tags = [] {
            return QStringList{QStringLiteral("Holiday"), QStringLiteral("2026")};
        };
        QCOMPARE(run(QStringLiteral("tags:holiday"), file(QStringLiteral("a.jpg")), &reader), SearchMatch::Yes);
    }

    void baloo()
    {
        QCOMPARE(SearchQuery::parse(QStringLiteral("annual report")).balooQuery(), QStringLiteral("(annual AND report)"));
        QCOMPARE(SearchQuery::parse(QStringLiteral("cat OR \"big dog\"")).balooQuery(), QStringLiteral("(cat OR \"big dog\")"));
        QCOMPARE(SearchQuery::parse(QStringLiteral("report size:large NOT draft")).balooQuery(), QStringLiteral("report"));
        QCOMPARE(SearchQuery::parse(QStringLiteral("cat OR size:large")).balooQuery(), QString());
        QCOMPARE(SearchQuery::parse(QStringLiteral("kind:picture")).balooQuery(), QString());
        QCOMPARE(SearchQuery::parse(QStringLiteral("kind:picture")).balooTypes(), QStringList{QStringLiteral("Image")});
        QCOMPARE(SearchQuery::parse(QStringLiteral("cat OR kind:picture")).balooTypes(), QStringList());
        QCOMPARE(SearchQuery::parse(QStringLiteral("name:report")).balooQuery(), QStringLiteral("filename:\"report\""));
    }

    void withFilter()
    {
        QCOMPARE(SearchQuery::withFilter(QString(), QStringLiteral("kind"), QStringLiteral("=picture")), QStringLiteral("kind:=picture"));
        QCOMPARE(SearchQuery::withFilter(QStringLiteral("cat kind:=music"), QStringLiteral("kind"), QStringLiteral("=picture")), QStringLiteral("cat kind:=picture"));
        QCOMPARE(SearchQuery::withFilter(QStringLiteral("date:last week cat"), QStringLiteral("datemodified"), QStringLiteral("today")), QStringLiteral("cat datemodified:today"));
        QCOMPARE(SearchQuery::withFilter(QStringLiteral("\"a  b\" size:large"), QStringLiteral("size"), QStringLiteral("small")), QStringLiteral("\"a  b\" size:small"));
        QCOMPARE(SearchQuery::withFilter(QStringLiteral("cat"), QStringLiteral("type"), QString()), QStringLiteral("cat type:"));
    }
};

QTEST_GUILESS_MAIN(SearchQueryTest)
#include "searchquery_test.moc"
