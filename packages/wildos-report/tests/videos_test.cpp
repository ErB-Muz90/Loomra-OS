#include "videos.h"

#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

class VideosTest : public QObject
{
    Q_OBJECT

private:
    // A test pattern with a tone and a title, as a phone or camera leaves.
    static bool make(const QString &path, int seconds, const QString &size, const QString &rate)
    {
        QProcess ffmpeg;
        ffmpeg.start(QStringLiteral("ffmpeg"),
                     {QStringLiteral("-nostdin"), QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-f"),
                      QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("testsrc2=size=%1:rate=30:duration=%2").arg(size).arg(seconds),
                      QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("sine=duration=%1").arg(seconds),
                      QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-b:v"), rate, QStringLiteral("-c:a"), QStringLiteral("aac"),
                      QStringLiteral("-metadata"), QStringLiteral("title=Holiday at home"), QStringLiteral("-metadata"),
                      QStringLiteral("location=+51.5074-000.1278/"), path});
        return ffmpeg.waitForFinished(120000) && ffmpeg.exitCode() == 0;
    }

    static QByteArray tags(const QString &path)
    {
        QProcess probe;
        probe.start(QStringLiteral("ffprobe"), {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-show_entries"),
                                                QStringLiteral("format_tags"), QStringLiteral("-of"), QStringLiteral("json"), path});
        probe.waitForFinished(30000);
        return probe.readAllStandardOutput();
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty()) {
            QSKIP("ffmpeg is not installed");
        }
    }

    void rates()
    {
        // A minute fits at a good rate; an hour hits the floor.
        QVERIFY(Videos::videoRate(60, Videos::target) > 1000);
        QCOMPARE(Videos::videoRate(3600, Videos::target), 150);
        QCOMPARE(Videos::videoRate(1, Videos::target), 2500);
        QCOMPARE(Videos::videoRate(0, Videos::target), 2500);
        QCOMPARE(Videos::widthFor(2500), 1920);
        QCOMPARE(Videos::widthFor(800), 1280);
        QCOMPARE(Videos::widthFor(150), 854);
    }

    void copyStripsDetails()
    {
        QTemporaryDir dir;
        const QString source = dir.filePath(QStringLiteral("Holiday.mov"));
        QVERIFY(make(source, 3, QStringLiteral("640x360"), QStringLiteral("500k")));
        QVERIFY(tags(source).contains("Holiday at home"));
        const Videos::Result result = Videos::prepare(source, dir.filePath(QStringLiteral("video-1")), false);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(QFileInfo(result.path).fileName(), QStringLiteral("video-1.mp4"));
        QVERIFY(qAbs(result.seconds - 3) < 0.2);
        QVERIFY(result.bytes > 0);
        QVERIFY(QFileInfo(result.thumbnail).size() > 0);
        QVERIFY(!tags(result.path).contains("Holiday"));
        QVERIFY(!tags(result.path).contains("51.5074"));
    }

    void shrinkFitsGitHub()
    {
        QTemporaryDir dir;
        const QString source = dir.filePath(QStringLiteral("big.mkv"));
        // 20 s at 8 Mb/s: about 20 MB.
        QVERIFY(make(source, 20, QStringLiteral("1920x1080"), QStringLiteral("8M")));
        QVERIFY(QFileInfo(source).size() > Videos::limit);
        const Videos::Result result = Videos::prepare(source, dir.filePath(QStringLiteral("video-2")), true);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QVERIFY(result.path.endsWith(QLatin1String(".mp4")));
        QVERIFY2(result.bytes < Videos::limit, qPrintable(QString::number(result.bytes)));
    }

    void otherFormatsBecomeMp4()
    {
        QTemporaryDir dir;
        const QString source = dir.filePath(QStringLiteral("clip.mkv"));
        QVERIFY(make(source, 2, QStringLiteral("320x240"), QStringLiteral("300k")));
        const Videos::Result result = Videos::prepare(source, dir.filePath(QStringLiteral("video-3")), false);
        QVERIFY(result.path.endsWith(QLatin1String(".mp4")));
    }

    void notAVideo()
    {
        QTemporaryDir dir;
        const QString source = dir.filePath(QStringLiteral("notes.mp4"));
        QFile file(source);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not a video");
        file.close();
        const Videos::Result result = Videos::prepare(source, dir.filePath(QStringLiteral("video-4")), false);
        QVERIFY(result.path.isEmpty());
        QVERIFY(!result.error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(VideosTest)
#include "videos_test.moc"
