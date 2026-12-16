#include "storagescan.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>
#include <unistd.h>

// The Storage page's scanner against a tree made here: sizes as blocks in
// use, links neither followed nor counted twice, another filesystem left
// alone, and the categories adding up to what the drive uses.
class StorageScanTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_tmp;
    QString m_root;

    QString path(const QString &rel) const { return m_root + QLatin1Char('/') + rel; }

    // Real data, so it takes real blocks (zeros could be stored sparse or
    // compressed away).
    qint64 write(const QString &rel, int bytes)
    {
        QDir().mkpath(QFileInfo(path(rel)).absolutePath());
        QFile f(path(rel));
        if (!f.open(QIODevice::WriteOnly)) {
            qFatal("cannot write %s", qPrintable(path(rel)));
        }
        QByteArray data(bytes, 0);
        quint32 x = 2463534242u + quint32(bytes);
        for (char &c : data) {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            c = char(x);
        }
        f.write(data);
        f.close();
        return blocks(rel);
    }

    qint64 blocks(const QString &rel) const
    {
        struct stat st;
        if (::lstat(QFile::encodeName(path(rel)).constData(), &st) != 0) {
            return 0;
        }
        return qint64(st.st_blocks) * 512;
    }

    StorageScan::Places places() const
    {
        StorageScan::Places p;
        p.mount = m_root;
        p.systemDrive = true;
        p.home = path(QStringLiteral("home/me"));
        p.userFolders = {{QStringLiteral("documents"), path(QStringLiteral("home/me/Documents"))},
                         {QStringLiteral("pictures"), path(QStringLiteral("home/me/Pictures"))},
                         {QStringLiteral("downloads"), path(QStringLiteral("home/me/Downloads"))},
                         // Moved out of the home folder, as Windows lets you.
                         {QStringLiteral("music"), path(QStringLiteral("data/Music"))}};
        p.otherHomes = {{path(QStringLiteral("home/locked")), QStringLiteral("Locked Person")},
                        {path(QStringLiteral("home/open")), QStringLiteral("Open Person")}};
        p.systemRoots = {path(QStringLiteral("var"))};
        p.tempRoots = {path(QStringLiteral("tmp"))};
        p.dpkgStatus = path(QStringLiteral("status"));
        p.swaps = path(QStringLiteral("swaps"));
        p.systemFlatpak = path(QStringLiteral("var/lib/flatpak"));
        p.winmode = path(QStringLiteral("var/lib/wildos/winmode"));
        p.restorePoints = path(QStringLiteral("var/lib/wildos/restore-points"));
        p.btrfsSnapshots = path(QStringLiteral("snapshots"));
        p.systemTemp = {path(QStringLiteral("var/cache/apt/archives")), path(QStringLiteral("var/tmp")),
                        path(QStringLiteral("var/log/journal"))};
        p.onDrive = [](const QString &p) {
            return QFileInfo::exists(p);
        };
        p.askFlatpak = false;
        return p;
    }

    static QVariantMap category(const QVariantMap &result, const QString &key)
    {
        for (const QVariant &c : result.value(QStringLiteral("categories")).toList()) {
            if (c.toMap().value(QStringLiteral("key")).toString() == key) {
                return c.toMap();
            }
        }
        return {};
    }

    static QVariantMap part(const QVariantMap &category, const QString &key)
    {
        for (const QVariant &p : category.value(QStringLiteral("parts")).toList()) {
            if (p.toMap().value(QStringLiteral("key")).toString() == key) {
                return p.toMap();
            }
        }
        return {};
    }

    qint64 dirBlocks(const QStringList &rels) const
    {
        qint64 s = 0;
        for (const QString &r : rels) {
            s += blocks(r);
        }
        return s;
    }

    // Folders' own blocks, which the walk counts like du does.
    qint64 folders(const QString &top) const
    {
        qint64 s = blocks(top);
        QDirIterator it(path(top), QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            if (!it.fileInfo().isSymLink()) {
                s += blocks(QDir(m_root).relativeFilePath(it.filePath()));
            }
        }
        return s;
    }

private Q_SLOTS:
    void initTestCase()
    {
        // STORAGESCAN_ROOT lets the build put the tree where it can mount
        // another filesystem inside it (home/me/Network).
        m_root = qEnvironmentVariableIsSet("STORAGESCAN_ROOT") ? qEnvironmentVariable("STORAGESCAN_ROOT") : m_tmp.path();
        QVERIFY(QDir().mkpath(m_root));
    }

    void walkerCountsBlocksOnce()
    {
        const qint64 a = write(QStringLiteral("w/a.bin"), 50000);
        const qint64 b = write(QStringLiteral("w/sub/b.bin"), 120000);
        // A hard link is the same file: counted once.
        QVERIFY(::link(QFile::encodeName(path(QStringLiteral("w/a.bin"))).constData(),
                       QFile::encodeName(path(QStringLiteral("w/sub/a-link.bin"))).constData()) == 0);
        // A symbolic link to something big counts as the link alone.
        const qint64 big = write(QStringLiteral("outside/big.bin"), 400000);
        QVERIFY(QFile::link(path(QStringLiteral("outside")), path(QStringLiteral("w/to-outside"))));
        QVERIFY(QFile::link(path(QStringLiteral("outside/big.bin")), path(QStringLiteral("w/big-link.bin"))));

        StorageScan::Walker walker;
        StorageScan::Walker::Tally tally;
        walker.walk(path(QStringLiteral("w")), QStringLiteral("x"), {}, tally);
        const qint64 expected = a + b + blocks(QStringLiteral("w/to-outside")) + blocks(QStringLiteral("w/big-link.bin"))
            + dirBlocks({QStringLiteral("w"), QStringLiteral("w/sub")});
        QCOMPARE(tally.bytes.value(QStringLiteral("x")), expected);
        QVERIFY(tally.bytes.value(QStringLiteral("x")) < big);

        // The children list: sub first (it is bigger), each with its size.
        const auto children = tally.children.value(path(QStringLiteral("w")));
        QVERIFY(!children.isEmpty());
        QCOMPARE(children.first().name, QStringLiteral("sub"));
        QCOMPARE(children.first().bytes, b + blocks(QStringLiteral("w/sub")));
    }

    void walkerClaims()
    {
        const qint64 kept = write(QStringLiteral("c/mine.bin"), 30000);
        const qint64 claimed = write(QStringLiteral("c/claimed/inner.bin"), 70000);
        StorageScan::Walker walker;
        StorageScan::Walker::Tally tally;
        walker.walk(path(QStringLiteral("c")), QStringLiteral("root"), {{path(QStringLiteral("c/claimed")), QStringLiteral("other")}}, tally);
        QCOMPARE(tally.bytes.value(QStringLiteral("root")), kept + blocks(QStringLiteral("c")));
        QCOMPARE(tally.bytes.value(QStringLiteral("other")), claimed + blocks(QStringLiteral("c/claimed")));
    }

    void walkerStaysOnOneFilesystem()
    {
        // Only with a filesystem mounted inside the tree (the build mounts
        // a tmpfs there); otherwise there is nothing to step around.
        const QString foreign = qEnvironmentVariable("STORAGESCAN_FOREIGN");
        if (foreign.isEmpty()) {
            QSKIP("no second filesystem mounted inside the tree");
        }
        struct stat inside, outside;
        QVERIFY(::stat(QFile::encodeName(foreign).constData(), &inside) == 0);
        QVERIFY(::stat(QFile::encodeName(QFileInfo(foreign).absolutePath()).constData(), &outside) == 0);
        QVERIFY2(inside.st_dev != outside.st_dev, "STORAGESCAN_FOREIGN is not a mount");
        QFile f(foreign + QStringLiteral("/share.bin"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(1 << 20, 'x'));
        f.close();

        // Without being told it is a mount point: the device check alone.
        StorageScan::Walker walker;
        StorageScan::Walker::Tally tally;
        const QString parent = QFileInfo(foreign).absolutePath();
        walker.walk(parent, QStringLiteral("x"), {}, tally);
        QVERIFY2(tally.bytes.value(QStringLiteral("x")) < (1 << 20), "walked into another filesystem");
        for (const auto &c : tally.children.value(QDir::cleanPath(parent))) {
            QVERIFY(c.path != QDir::cleanPath(foreign));
        }
    }

    void parsers()
    {
        QCOMPARE(StorageScan::humanBytes(QStringLiteral("541.1 MB")), qint64(541100000));
        QCOMPARE(StorageScan::humanBytes(QStringLiteral("1.2 GB")), qint64(1200000000));
        QCOMPARE(StorageScan::humanBytes(QStringLiteral("12 kB")), qint64(12000));
        QCOMPARE(StorageScan::humanBytes(QStringLiteral("900 bytes")), qint64(900));
        QCOMPARE(StorageScan::humanBytes(QStringLiteral("unknown")), qint64(0));

        QFile status(path(QStringLiteral("status")));
        QVERIFY(status.open(QIODevice::WriteOnly));
        status.write("Package: big\nStatus: install ok installed\nArchitecture: amd64\nInstalled-Size: 2000\n\n"
                     "Package: small\nStatus: install ok installed\nInstalled-Size: 10\n\n"
                     "Package: big\nStatus: install ok installed\nArchitecture: i386\nInstalled-Size: 500\n\n"
                     "Package: gone\nStatus: deinstall ok config-files\nInstalled-Size: 99999\n");
        status.close();
        int count = 0;
        QList<QPair<QString, qint64>> largest;
        QCOMPARE(StorageScan::dpkgInstalledBytes(status.fileName(), &count, &largest), qint64(2510) * 1024);
        QCOMPARE(count, 3);
        QCOMPARE(largest.first().first, QStringLiteral("big"));
        QCOMPARE(largest.first().second, qint64(2500) * 1024);
    }

    void wholeDrive()
    {
        // The home folder.
        const qint64 doc = write(QStringLiteral("home/me/Documents/report.odt"), 200000);
        const qint64 pic = write(QStringLiteral("home/me/Pictures/holiday/1.jpg"), 300000);
        const qint64 dl = write(QStringLiteral("home/me/Downloads/setup.iso"), 500000);
        const qint64 music = write(QStringLiteral("data/Music/song.flac"), 33000);
        const qint64 cache = write(QStringLiteral("home/me/.cache/thumbs/a.png"), 40000);
        const qint64 bin = write(QStringLiteral("home/me/.local/share/Trash/files/old.txt"), 60000);
        const qint64 userFlatpak = write(QStringLiteral("home/me/.local/share/flatpak/app/x/files"), 90000);
        const qint64 game = write(QStringLiteral("home/me/.local/share/Steam/steamapps/common/Game/game.pak"), 700000);
        QFile manifest(path(QStringLiteral("home/me/.local/share/Steam/steamapps/appmanifest_1.acf")));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        manifest.write("\"AppState\"\n{\n\t\"name\"\t\t\"A Game\"\n\t\"installdir\"\t\t\"Game\"\n\t\"SizeOnDisk\"\t\t\"700000\"\n}\n");
        manifest.close();
        const qint64 loose = write(QStringLiteral("home/me/project/code.bin"), 110000);
        const qint64 appData = write(QStringLiteral("home/me/.local/share/SomeApp/data.bin"), 80000);
        // A link out of the home folder is not followed.
        QVERIFY(QFile::link(path(QStringLiteral("outside")), path(QStringLiteral("home/me/linked"))));
        // Other people: one readable, one only its owner can open.
        const qint64 open = write(QStringLiteral("home/open/file.bin"), 25000);
        write(QStringLiteral("home/locked/secret.bin"), 25000);
        QVERIFY(::chmod(QFile::encodeName(path(QStringLiteral("home/locked"))).constData(), 0) == 0);
        // The system.
        const qint64 apt = write(QStringLiteral("var/cache/apt/archives/pkg.deb"), 150000);
        const qint64 journal = write(QStringLiteral("var/log/journal/system.journal"), 65000);
        const qint64 varTmp = write(QStringLiteral("var/tmp/x"), 15000);
        const qint64 tmp = write(QStringLiteral("tmp/y"), 15000);
        const qint64 sysFlatpak = write(QStringLiteral("var/lib/flatpak/repo/objects/o"), 120000);
        const qint64 win = write(QStringLiteral("var/lib/wildos/winmode/windows.qcow2"), 330000);
        const qint64 points = write(QStringLiteral("var/lib/wildos/restore-points/1/tree/f"), 45000);
        const qint64 varOther = write(QStringLiteral("var/lib/other/db"), 35000);
        const qint64 swap = write(QStringLiteral("swapfile"), 64000);
        QFile swaps(path(QStringLiteral("swaps")));
        QVERIFY(swaps.open(QIODevice::WriteOnly));
        swaps.write("Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n" + QFile::encodeName(path(QStringLiteral("swapfile")))
                    + "                               file\t\t62\t\t0\t\t-2\n");
        swaps.close();

        const QVariantMap result = StorageScan::scan(places());
        QVERIFY(::chmod(QFile::encodeName(path(QStringLiteral("home/locked"))).constData(), 0700) == 0);
        QVERIFY(!result.value(QStringLiteral("cancelled")).toBool());

        const QVariantMap documents = category(result, QStringLiteral("documents"));
        QCOMPARE(documents.value(QStringLiteral("bytes")).toLongLong(), doc + blocks(QStringLiteral("home/me/Documents")));
        QCOMPARE(category(result, QStringLiteral("pictures")).value(QStringLiteral("bytes")).toLongLong(),
                 pic + folders(QStringLiteral("home/me/Pictures")));
        const QVariantList picItems = category(result, QStringLiteral("pictures")).value(QStringLiteral("items")).toList();
        QCOMPARE(picItems.size(), 1);
        QCOMPARE(picItems.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("holiday"));
        QCOMPARE(category(result, QStringLiteral("downloads")).value(QStringLiteral("bytes")).toLongLong(),
                 dl + blocks(QStringLiteral("home/me/Downloads")));

        QCOMPARE(category(result, QStringLiteral("music")).value(QStringLiteral("bytes")).toLongLong(),
                 music + blocks(QStringLiteral("data/Music")));

        const QVariantMap temp = category(result, QStringLiteral("temp"));
        QCOMPARE(part(temp, QStringLiteral("caches")).value(QStringLiteral("bytes")).toLongLong(), cache + folders(QStringLiteral("home/me/.cache")));
        QCOMPARE(part(temp, QStringLiteral("bin")).value(QStringLiteral("bytes")).toLongLong(),
                 bin + folders(QStringLiteral("home/me/.local/share/Trash")));
        QCOMPARE(part(temp, QStringLiteral("updates")).value(QStringLiteral("bytes")).toLongLong(), apt + blocks(QStringLiteral("var/cache/apt/archives")));
        QCOMPARE(part(temp, QStringLiteral("logs")).value(QStringLiteral("bytes")).toLongLong(), journal + blocks(QStringLiteral("var/log/journal")));
        QCOMPARE(part(temp, QStringLiteral("tmp")).value(QStringLiteral("bytes")).toLongLong(),
                 varTmp + tmp + blocks(QStringLiteral("var/tmp")) + blocks(QStringLiteral("tmp")));

        const QVariantMap apps = category(result, QStringLiteral("apps"));
        QCOMPARE(part(apps, QStringLiteral("packages")).value(QStringLiteral("bytes")).toLongLong(), qint64(2510) * 1024);
        QCOMPARE(part(apps, QStringLiteral("flatpak")).value(QStringLiteral("bytes")).toLongLong(),
                 userFlatpak + sysFlatpak + folders(QStringLiteral("home/me/.local/share/flatpak")) + folders(QStringLiteral("var/lib/flatpak")));
        QCOMPARE(part(apps, QStringLiteral("games")).value(QStringLiteral("bytes")).toLongLong(),
                 game + blocks(QStringLiteral("home/me/.local/share/Steam/steamapps/appmanifest_1.acf"))
                     + folders(QStringLiteral("home/me/.local/share/Steam/steamapps")));
        QCOMPARE(part(apps, QStringLiteral("winmode")).value(QStringLiteral("bytes")).toLongLong(), win + blocks(QStringLiteral("var/lib/wildos/winmode")));
        const QVariantList games = apps.value(QStringLiteral("games")).toList();
        QCOMPARE(games.size(), 1);
        QCOMPARE(games.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("A Game"));

        const QVariantMap people = category(result, QStringLiteral("people"));
        QCOMPARE(people.value(QStringLiteral("known")).toBool(), geteuid() == 0);
        if (geteuid() != 0) {
            QVERIFY(!part(people, QStringLiteral("person")).isEmpty());
            QCOMPARE(people.value(QStringLiteral("bytes")).toLongLong(), open + blocks(QStringLiteral("home/open")));
        }

        const QVariantMap system = category(result, QStringLiteral("system"));
        QCOMPARE(part(system, QStringLiteral("swap")).value(QStringLiteral("bytes")).toLongLong(), swap);
        QCOMPARE(part(system, QStringLiteral("restorePoints")).value(QStringLiteral("bytes")).toLongLong(),
                 points + folders(QStringLiteral("var/lib/wildos/restore-points")));
        QVERIFY(part(system, QStringLiteral("files")).value(QStringLiteral("bytes")).toLongLong() >= varOther);

        // Other: the loose folders in the home folder, with .local opened
        // up, and the link counted as a link.
        const QVariantMap other = category(result, QStringLiteral("other"));
        const qint64 otherFiles = part(other, QStringLiteral("files")).value(QStringLiteral("bytes")).toLongLong();
        QVERIFY(otherFiles >= loose + appData);
        QVERIFY(otherFiles < loose + appData + 400000);
        QStringList names;
        for (const QVariant &i : other.value(QStringLiteral("items")).toList()) {
            names << i.toMap().value(QStringLiteral("name")).toString();
        }
        QVERIFY2(names.contains(QStringLiteral("project")), qPrintable(names.join(u',')));
        QVERIFY2(names.contains(QStringLiteral(".local/share/SomeApp")), qPrintable(names.join(u',')));
        QVERIFY(!names.contains(QStringLiteral(".local")));
        QVERIFY(!names.contains(QStringLiteral("Documents")));

        // Everything adds up to the space in use, and the list is largest
        // first.
        qint64 sum = 0, last = std::numeric_limits<qint64>::max();
        for (const QVariant &c : result.value(QStringLiteral("categories")).toList()) {
            const qint64 bytes = c.toMap().value(QStringLiteral("bytes")).toLongLong();
            QVERIFY(bytes <= last);
            last = bytes;
            sum += bytes;
        }
        // When what was counted is more than the drive uses (dpkg's sizes
        // are estimates, and here the packages are not on disk at all),
        // nothing is left over for Other's remainder.
        const qint64 used = result.value(QStringLiteral("used")).toLongLong();
        if (part(other, QStringLiteral("rest")).value(QStringLiteral("bytes")).toLongLong() > 0) {
            QCOMPARE(sum, used);
        } else {
            QVERIFY(sum >= used);
        }
    }

    void cancelStops()
    {
        std::atomic_bool cancel(true);
        const QVariantMap result = StorageScan::scan(places(), &cancel);
        QVERIFY(result.value(QStringLiteral("cancelled")).toBool());
    }
};

QTEST_GUILESS_MAIN(StorageScanTest)
#include "storagescan_test.moc"
