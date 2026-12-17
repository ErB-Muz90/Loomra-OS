#include "extractjob.h"

#include <archive.h>
#include <archive_entry.h>

#include <K7Zip>
#include <KCompressionDevice>
#include <KTar>
#include <KZip>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>

namespace
{
struct Entry {
    QByteArray path;
    QByteArray data;
    mode_t type = AE_IFREG;
    QByteArray link;
};

// Archives KArchive cannot write: ones with dangerous names, and a ZIP
// with a password.
bool writeArchive(const QString &path, const QList<Entry> &entries, bool zip, const char *options = nullptr)
{
    archive *w = archive_write_new();
    if (zip) {
        archive_write_set_format_zip(w);
    } else {
        archive_write_set_format_pax_restricted(w);
    }
    if (options && archive_write_set_options(w, options) != ARCHIVE_OK) {
        archive_write_free(w);
        return false;
    }
    if (options) {
        archive_write_set_passphrase(w, "secret");
    }
    if (archive_write_open_filename(w, QFile::encodeName(path).constData()) != ARCHIVE_OK) {
        archive_write_free(w);
        return false;
    }
    for (const Entry &item : entries) {
        archive_entry *e = archive_entry_new();
        archive_entry_set_pathname(e, item.path.constData());
        archive_entry_set_filetype(e, item.type);
        archive_entry_set_perm(e, item.type == AE_IFDIR ? 0755 : 04755);
        archive_entry_set_size(e, item.type == AE_IFREG ? item.data.size() : 0);
        if (item.type == AE_IFLNK) {
            archive_entry_set_symlink(e, item.link.constData());
        }
        archive_write_header(w, e);
        if (item.type == AE_IFREG) {
            archive_write_data(w, item.data.constData(), item.data.size());
        }
        archive_entry_free(e);
    }
    archive_write_close(w);
    archive_write_free(w);
    return true;
}

QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

int run(const QString &archive, const QString &into, ExtractJob **out = nullptr)
{
    QDir().mkpath(into);
    auto job = new ExtractJob(archive, into);
    job->setAutoDelete(false);
    QSignalSpy done(job, &KJob::result);
    job->start();
    if (!done.wait(20000)) {
        return -1;
    }
    const int error = job->error();
    if (out) {
        *out = job;
    } else {
        delete job;
    }
    return error;
}
}

class ExtractJobTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void zip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("Holiday photos.zip"));
        KZip zip(path);
        QVERIFY(zip.open(QIODevice::WriteOnly));
        zip.writeFile(QStringLiteral("Holiday photos/beach.txt"), QByteArray("sand"));
        zip.writeFile(QStringLiteral("Holiday photos/day 2/hill.txt"), QByteArray("grass"));
        zip.writeFile(QStringLiteral("Città.txt"), QByteArray("accents"));
        zip.close();

        const QString into = dir.filePath(QStringLiteral("out"));
        QCOMPARE(run(path, into), 0);
        QCOMPARE(read(into + QStringLiteral("/Holiday photos/beach.txt")), QByteArray("sand"));
        QCOMPARE(read(into + QStringLiteral("/Holiday photos/day 2/hill.txt")), QByteArray("grass"));
        QCOMPARE(read(into + QStringLiteral("/Città.txt")), QByteArray("accents"));
    }

    // A ZIP made by the zip command, as most downloads are.
    void zipFromZipCommand()
    {
        if (QStandardPaths::findExecutable(QStringLiteral("zip")).isEmpty()) {
            QSKIP("no zip command here");
        }
        QTemporaryDir dir;
        QDir().mkpath(dir.filePath(QStringLiteral("src/docs")));
        QFile f(dir.filePath(QStringLiteral("src/docs/readme.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(200000, 'x'));
        f.close();
        QProcess zip;
        zip.setWorkingDirectory(dir.filePath(QStringLiteral("src")));
        zip.start(QStringLiteral("zip"), {QStringLiteral("-qr"), dir.filePath(QStringLiteral("made.zip")), QStringLiteral("docs")});
        QVERIFY(zip.waitForFinished() && zip.exitCode() == 0);

        const QString into = dir.filePath(QStringLiteral("out"));
        QCOMPARE(run(dir.filePath(QStringLiteral("made.zip")), into), 0);
        QCOMPARE(read(into + QStringLiteral("/docs/readme.txt")), QByteArray(200000, 'x'));
    }

    void tarGz()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("backup.tar.gz"));
        KTar tar(path);
        QVERIFY(tar.open(QIODevice::WriteOnly));
        tar.writeFile(QStringLiteral("a.txt"), QByteArray("one"));
        tar.writeFile(QStringLiteral("b/c.txt"), QByteArray("two"));
        tar.close();

        const QString into = dir.filePath(QStringLiteral("out"));
        QCOMPARE(run(path, into), 0);
        QCOMPARE(read(into + QStringLiteral("/a.txt")), QByteArray("one"));
        QCOMPARE(read(into + QStringLiteral("/b/c.txt")), QByteArray("two"));
    }

    // As Files' own Compress to > 7z File makes them.
    void sevenZip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("pack.7z"));
        K7Zip archive(path);
        QVERIFY(archive.open(QIODevice::WriteOnly));
        archive.writeFile(QStringLiteral("pack/a.txt"), QByteArray(5000, 'a'));
        archive.close();

        const QString into = dir.filePath(QStringLiteral("out"));
        QCOMPARE(run(path, into), 0);
        QCOMPARE(read(into + QStringLiteral("/pack/a.txt")), QByteArray(5000, 'a'));
    }

    // notes.txt.gz is one file to uncompress, named without the .gz.
    void singleCompressedFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("notes.txt.gz"));
        KCompressionDevice gz(path, KCompressionDevice::GZip);
        QVERIFY(gz.open(QIODevice::WriteOnly));
        gz.write("just some notes");
        gz.close();

        const QString into = dir.filePath(QStringLiteral("out"));
        QCOMPARE(run(path, into), 0);
        QCOMPARE(read(into + QStringLiteral("/notes.txt")), QByteArray("just some notes"));
    }

    // Nothing lands outside the folder, links cannot point out of it, and
    // nothing comes out set-user-ID.
    void staysInside()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("evil.tar"));
        QVERIFY(writeArchive(path,
                             {
                                 {"../escaped.txt", "out", AE_IFREG, {}},
                                 {"/tmp/absolute-wildos-test.txt", "abs", AE_IFREG, {}},
                                 {"inner/../../escaped2.txt", "out", AE_IFREG, {}},
                                 {"out-link", {}, AE_IFLNK, "../../etc"},
                                 {"abs-link", {}, AE_IFLNK, "/etc"},
                                 {"good-link", {}, AE_IFLNK, "fine.txt"},
                                 {"fine.txt", "ok", AE_IFREG, {}},
                             },
                             false));
        const QString into = dir.filePath(QStringLiteral("box/out"));
        QCOMPARE(run(path, into), 0);
        QCOMPARE(read(into + QStringLiteral("/fine.txt")), QByteArray("ok"));
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("box/escaped.txt"))));
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("escaped2.txt"))));
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("box/escaped2.txt"))));
        QVERIFY(!QFileInfo::exists(QStringLiteral("/tmp/absolute-wildos-test.txt")));
        QVERIFY(!QFileInfo(into + QStringLiteral("/out-link")).isSymLink());
        QVERIFY(!QFileInfo(into + QStringLiteral("/abs-link")).isSymLink());
        QVERIFY(QFileInfo(into + QStringLiteral("/good-link")).isSymLink());
        const auto perms = QFile::permissions(into + QStringLiteral("/fine.txt"));
        QVERIFY(perms & QFile::ExeOwner);
        struct stat st;
        QVERIFY(::stat(QFile::encodeName(into + QStringLiteral("/fine.txt")).constData(), &st) == 0);
        QCOMPARE(int(st.st_mode & 07000), 0);
    }

    void password()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("locked.zip"));
        if (!writeArchive(path, {{"secret.txt", "hidden", AE_IFREG, {}}}, true, "zip:encryption=zipcrypt")) {
            QSKIP("this libarchive cannot write encrypted ZIP files");
        }
        const QString into = dir.filePath(QStringLiteral("out"));
        QCOMPARE(run(path, into), int(ExtractJob::PasswordNeeded));
        // What was started is gone again.
        QVERIFY(!QFileInfo::exists(into));
    }

    void damaged()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("broken.zip"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("PK\x03\x04 this is not really a zip at all");
        f.close();
        const QString into = dir.filePath(QStringLiteral("out"));
        ExtractJob *job = nullptr;
        QCOMPARE(run(path, into, &job), int(KJob::UserDefinedError));
        QVERIFY(!job->errorText().isEmpty());
        QVERIFY(!QFileInfo::exists(into));
        delete job;
    }
};

QTEST_GUILESS_MAIN(ExtractJobTest)
#include "extractjob_test.moc"
