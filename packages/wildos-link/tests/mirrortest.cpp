// Mirrored folders end to end: two linked devices in one process, each with
// its own link service, store, home folder and Syncthing engine, talking
// over real TLS sessions on localhost. Needs syncthing (or
// WILDOS_MIRROR_SYNCTHING pointing at one) and a scratch directory:
//
//   wildos-link-mirrortest /tmp/mirrortest
#include "../src/crypto.h"
#include "../src/mirror.h"
#include "../src/service.h"
#include "../src/store.h"
#include "../src/syncthing.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QThread>
#include <QTimer>
#include <QUrlQuery>

#include <cstdio>
#include <memory>

static int failures = 0;

static void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush(stdout);
    failures += ok ? 0 : 1;
}

static void spin(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

static bool waitFor(const std::function<bool()> &condition, int seconds)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < seconds * 1000) {
        if (condition()) {
            return true;
        }
        spin(200);
    }
    return condition();
}

static QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

static void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    file.open(QIODevice::WriteOnly | QIODevice::Truncate);
    file.write(data);
}

struct Side {
    QString name;
    QString home;
    std::unique_ptr<Store> store;
    Service *service = nullptr;
    Mirror *mirror = nullptr;
    bool trusted = true;

    QJsonArray folders() const { return QJsonDocument::fromJson(mirror->Folders().toUtf8()).array(); }
    QJsonObject folder(const QString &id) const
    {
        for (const QJsonValue &value : folders()) {
            if (value.toObject().value(QStringLiteral("id")).toString() == id) {
                return value.toObject();
            }
        }
        return {};
    }
    QString state(const QString &id) const { return folder(id).value(QStringLiteral("state")).toString(); }
    // Rather than wait out the file watcher's ten seconds.
    void scan(const QString &id) const
    {
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("folder"), id);
        mirror->engine()->call("POST", QStringLiteral("/rest/db/scan?") + query.toString(QUrl::FullyEncoded));
    }
};

static std::unique_ptr<Side> makeSide(const QString &root, const QString &name, quint16 port, quint16 peerPort)
{
    auto side = std::make_unique<Side>();
    side->name = name;
    side->home = root + QLatin1Char('/') + name + QStringLiteral("/home");
    QDir().mkpath(side->home);
    side->store = std::make_unique<Store>(root + QLatin1Char('/') + name + QStringLiteral("/link"), false);
    side->store->load();
    side->service = new Service(side->store.get(), QStringLiteral("desktop"), port);
    side->service->SetDeviceName(name);
    side->service->setPeerPort(peerPort);
    return side;
}

// Only one side knows where the other is, so only one dials: two PCs
// dialling each other in the same instant can close both sessions.
static void link(Side &from, const Side &to, bool dial)
{
    DeviceRecord record;
    record.identityKey = to.store->identityPublic();
    record.id = Crypto::deviceId(record.identityKey);
    record.name = to.name;
    record.type = QStringLiteral("desktop");
    for (int i = 0; i < 32; ++i) {
        record.pairSecret.append(char(QRandomGenerator::global()->bounded(256)));
    }
    record.address = dial ? QStringLiteral("127.0.0.1") : QString();
    from.store->add(record);
}

static void startMirror(Side &side, const QString &root, quint16 syncPort)
{
    Mirror::Paths paths;
    paths.home = side.home;
    paths.state = root + QLatin1Char('/') + side.name + QStringLiteral("/state");
    paths.socket = root + QLatin1Char('/') + side.name + QStringLiteral("/engine.sock");
    paths.port = syncPort;
    side.mirror = new Mirror(side.service, paths, false);
    Side *s = &side;
    side.mirror->setTrustCheck([s] {
        return s->trusted;
    });
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc < 2) {
        std::fprintf(stderr, "usage: wildos-link-mirrortest <scratch directory>\n");
        return 2;
    }
    if (!Syncthing::installed()) {
        std::fprintf(stderr, "syncthing is not installed\n");
        return 2;
    }
    const QString root = QDir(QString::fromLocal8Bit(argv[1])).absolutePath();
    QDir(root).removeRecursively();

    auto a = makeSide(root, QStringLiteral("Alpha"), 1716, 1726);
    auto b = makeSide(root, QStringLiteral("Bravo"), 1726, 1716);
    link(*a, *b, true);
    link(*b, *a, false);
    startMirror(*a, root, 21801);
    startMirror(*b, root, 21802);
    a->service->start(false);
    b->service->start(false);
    const QString aId = a->store->deviceId();
    const QString bId = b->store->deviceId();

    check(waitFor([&] { return a->mirror->Devices().contains(bId) && b->mirror->Devices().contains(aId); }, 30),
          "linked devices say hello and can mirror");
    check(a->mirror->Folders() == QLatin1String("[]") && !a->mirror->engine()->running(), "nothing mirrored, no engine running");

    // Both ways, into a folder Bravo already has with something of its own.
    write(a->home + QStringLiteral("/Documents/report.txt"), "from alpha\n");
    write(a->home + QStringLiteral("/Documents/.~lock.report.odt#"), "lock\n");
    write(b->home + QStringLiteral("/Documents/shopping.txt"), "from bravo\n");
    const QString docs = a->mirror->Add(a->home + QStringLiteral("/Documents"), {bId}, QStringLiteral("both"), true);
    check(!docs.isEmpty(), "a folder is added");
    check(a->mirror->Add(a->home + QStringLiteral("/.ssh"), {bId}, QStringLiteral("both"), true).isEmpty(), "a hidden folder is refused");
    check(a->mirror->Add(a->home, {bId}, QStringLiteral("both"), true).isEmpty(), "home itself is refused");
    check(waitFor([&] { return !b->folder(docs).isEmpty(); }, 30), "the invitation is taken by the other device");
    check(b->folder(docs).value(QStringLiteral("path")).toString() == b->home + QStringLiteral("/Documents"),
          "into the same folder under its home");
    check(waitFor([&] { return read(b->home + QStringLiteral("/Documents/report.txt")) == "from alpha\n"; }, 90), "a file goes over");
    check(waitFor([&] { return read(a->home + QStringLiteral("/Documents/shopping.txt")) == "from bravo\n"; }, 90),
          "what was already there comes back: the folders merge");
    check(!QFile::exists(b->home + QStringLiteral("/Documents/.~lock.report.odt#")), "lock files stay put");
    check(QFile::exists(b->home + QStringLiteral("/Documents/.stignore")), "the default ignores are in place");
    check(waitFor([&] { return a->state(docs) == QLatin1String("uptodate") && b->state(docs) == QLatin1String("uptodate"); }, 60),
          "both say up to date");
    std::printf("     engine memory at rest: Alpha %lld KiB, Bravo %lld KiB\n", a->mirror->engine()->residentKiB(),
                b->mirror->engine()->residentKiB());

    write(b->home + QStringLiteral("/Documents/Sub/notes.txt"), "made on bravo\n");
    b->scan(docs);
    check(waitFor([&] { return read(a->home + QStringLiteral("/Documents/Sub/notes.txt")) == "made on bravo\n"; }, 90),
          "a change on the other device comes back");

    QFile::remove(a->home + QStringLiteral("/Documents/report.txt"));
    a->scan(docs);
    check(waitFor([&] { return !QFile::exists(b->home + QStringLiteral("/Documents/report.txt")); }, 90), "a deletion is mirrored");

    // Off a Home network the folder waits.
    a->trusted = false;
    a->mirror->networkChanged();
    check(waitFor([&] { return a->state(docs) == QLatin1String("untrusted"); }, 10), "off a Home network it says it is waiting");
    write(b->home + QStringLiteral("/Documents/while-away.txt"), "later\n");
    b->scan(docs);
    spin(15000);
    check(!QFile::exists(a->home + QStringLiteral("/Documents/while-away.txt")), "and nothing comes in meanwhile");

    // Both change the same file while apart.
    write(a->home + QStringLiteral("/Documents/Notes.odt"), "base\n");
    a->trusted = true;
    a->mirror->networkChanged();
    a->scan(docs);
    check(waitFor([&] { return read(a->home + QStringLiteral("/Documents/while-away.txt")) == "later\n"; }, 90),
          "back on a Home network it catches up");
    check(waitFor([&] { return read(b->home + QStringLiteral("/Documents/Notes.odt")) == "base\n"; }, 90), "a shared file is in place");
    a->trusted = false;
    a->mirror->networkChanged();
    b->trusted = false;
    b->mirror->networkChanged();
    spin(3000);
    write(a->home + QStringLiteral("/Documents/Notes.odt"), "alpha's edit\n");
    QThread::msleep(1500);
    write(b->home + QStringLiteral("/Documents/Notes.odt"), "bravo's later edit\n");
    a->trusted = true;
    b->trusted = true;
    a->mirror->networkChanged();
    b->mirror->networkChanged();
    spin(3000);
    a->scan(docs);
    b->scan(docs);
    const QString aCopy = a->home + QStringLiteral("/Documents/Notes (Alpha).odt");
    const QString bCopy = b->home + QStringLiteral("/Documents/Notes (Alpha).odt");
    check(waitFor([&] { return read(aCopy) == "alpha's edit\n" && read(bCopy) == "alpha's edit\n"; }, 120),
          "both copies are kept, the other one named by the device that made it");
    check(read(a->home + QStringLiteral("/Documents/Notes.odt")) == "bravo's later edit\n"
              && read(b->home + QStringLiteral("/Documents/Notes.odt")) == "bravo's later edit\n",
          "the later edit keeps the name");
    check(waitFor([&] {
              return QDir(a->home + QStringLiteral("/Documents")).entryList({QStringLiteral("*sync-conflict*")}, QDir::Files).isEmpty()
                  && QDir(b->home + QStringLiteral("/Documents")).entryList({QStringLiteral("*sync-conflict*")}, QDir::Files).isEmpty();
          }, 60),
          "no Syncthing conflict names are left");
    check(waitFor([&] {
              return a->folder(docs).value(QStringLiteral("conflicts")).toArray().size() == 1
                  && b->folder(docs).value(QStringLiteral("conflicts")).toArray().size() == 1;
          }, 30),
          "both devices list the conflict for review");
    std::printf("     %s\n", qPrintable(QString::fromUtf8(QJsonDocument(b->folder(docs)).toJson(QJsonDocument::Compact))));
    b->mirror->Resolve(docs, QStringLiteral("Notes (Alpha).odt"), QStringLiteral("original"));
    b->scan(docs);
    check(waitFor([&] { return !QFile::exists(aCopy) && !QFile::exists(bCopy); }, 90), "keeping one puts the other copy away on both");
    check(waitFor([&] { return a->folder(docs).value(QStringLiteral("conflicts")).toArray().isEmpty(); }, 30),
          "and the review list empties on both");

    // From this PC only.
    write(a->home + QStringLiteral("/Pictures/cat.jpg"), "meow\n");
    const QString pictures = a->mirror->Add(a->home + QStringLiteral("/Pictures"), {bId}, QStringLiteral("send"), true);
    check(waitFor([&] { return b->folder(pictures).value(QStringLiteral("mode")).toString() == QLatin1String("receive"); }, 30),
          "send only here is receive only there");
    check(waitFor([&] { return read(b->home + QStringLiteral("/Pictures/cat.jpg")) == "meow\n"; }, 90), "send only sends");
    write(b->home + QStringLiteral("/Pictures/dog.jpg"), "woof\n");
    b->scan(pictures);
    spin(15000);
    check(!QFile::exists(a->home + QStringLiteral("/Pictures/dog.jpg")), "and takes nothing back");
    // To this PC only.
    a->mirror->Change(pictures, {bId}, QStringLiteral("receive"), true);
    check(waitFor([&] { return b->folder(pictures).value(QStringLiteral("mode")).toString() == QLatin1String("send"); }, 30),
          "a changed direction reaches the other device");
    write(b->home + QStringLiteral("/Pictures/bird.jpg"), "tweet\n");
    b->scan(pictures);
    check(waitFor([&] { return read(a->home + QStringLiteral("/Pictures/bird.jpg")) == "tweet\n"; }, 90), "receive only receives");
    write(a->home + QStringLiteral("/Pictures/fish.jpg"), "blub\n");
    a->scan(pictures);
    spin(15000);
    check(!QFile::exists(b->home + QStringLiteral("/Pictures/fish.jpg")), "and sends nothing");

    check(b->mirror->FoldersWith(aId) == QStringList({QStringLiteral("Documents"), QStringLiteral("Pictures")}),
          "the folders shared with a device are listed by name");

    a->mirror->Remove(docs);
    a->mirror->Remove(pictures);
    check(waitFor([&] { return b->mirror->Folders() == QLatin1String("[]"); }, 30), "stopping on one stops it on the other");
    check(QFile::exists(b->home + QStringLiteral("/Documents/shopping.txt")), "and the files stay");
    check(waitFor([&] { return !a->mirror->engine()->running() && !b->mirror->engine()->running(); }, 30),
          "with nothing mirrored the engines stop");

    std::printf("%s\n", failures == 0 ? "all passed" : "FAILED");
    return failures == 0 ? 0 : 1;
}
