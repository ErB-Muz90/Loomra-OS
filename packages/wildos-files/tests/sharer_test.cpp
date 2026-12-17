#include "sharemodel.h"

#include <QApplication>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

// Purpose makes each share job a child of its configuration. Sharer used to
// make the configuration a child of the job too, so the two deleted each
// other once the job ended and Files crashed after every share (#244).
class SharerTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void everyTargetEndsCleanly()
    {
        QTemporaryDir dir;
        // Not text or a picture, so no target that uploads (Pastebin,
        // Imgur) is offered and the test never posts anything.
        QFile file(dir.filePath(QStringLiteral("data.bin")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray("\x00\x01\x02\xff", 4));
        file.close();

        Sharer sharer;
        const QVariantList targets = sharer.targets({QUrl::fromLocalFile(file.fileName())});
        if (targets.isEmpty()) {
            QSKIP("No share targets are installed here.");
        }
        for (const QVariant &target : targets) {
            const QVariantMap t = target.toMap();
            QVERIFY(!t.value(QStringLiteral("name")).toString().contains(QLatin1String("Upload")));
            qInfo() << "sharing via" << t.value(QStringLiteral("name")).toString();
            sharer.share(t.value(QStringLiteral("row")).toInt());
            // The job ends (most fail at once without an app to hand over
            // to) and is deleted on the next turn of the event loop.
            QTest::qWait(1500);
        }
    }
};

QTEST_MAIN(SharerTest)
#include "sharer_test.moc"
