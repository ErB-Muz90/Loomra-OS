#include "videos.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <algorithm>

namespace
{
bool run(const QString &program, const QStringList &arguments, int timeoutMs, QByteArray *output = nullptr)
{
    QProcess process;
    process.setProcessChannelMode(output ? QProcess::SeparateChannels : QProcess::ForwardedErrorChannel);
    process.start(program, arguments);
    if (!process.waitForStarted(5000)) {
        return false;
    }
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(2000);
        return false;
    }
    if (output) {
        *output = process.readAllStandardOutput();
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}
}

namespace Videos
{
Info probe(const QString &path)
{
    QByteArray json;
    Info info;
    if (!run(QStringLiteral("ffprobe"),
             {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-show_entries"),
              QStringLiteral("format=duration:stream=codec_type,width,height:stream_disposition=attached_pic"), QStringLiteral("-of"),
              QStringLiteral("json"), path},
             15000, &json)) {
        return info;
    }
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    info.seconds = root.value(QStringLiteral("format")).toObject().value(QStringLiteral("duration")).toString().toDouble();
    for (const QJsonValue &value : root.value(QStringLiteral("streams")).toArray()) {
        const QJsonObject stream = value.toObject();
        // A music file's cover art is a picture stream too.
        const bool cover = stream.value(QStringLiteral("disposition")).toObject().value(QStringLiteral("attached_pic")).toInt() == 1;
        if (stream.value(QStringLiteral("codec_type")).toString() == QLatin1String("video") && !cover) {
            info.video = true;
            info.width = stream.value(QStringLiteral("width")).toInt();
            info.height = stream.value(QStringLiteral("height")).toInt();
            break;
        }
    }
    return info;
}

int videoRate(double seconds, qint64 bytes)
{
    if (seconds <= 0) {
        return 2500;
    }
    // 64 kb/s of sound and a little for the container come off the top.
    const double total = bytes * 8.0 / 1000.0 / seconds * 0.95;
    return std::clamp(int(total) - 64, 150, 2500);
}

int widthFor(int rate)
{
    return rate >= 1500 ? 1920 : rate >= 600 ? 1280 : 854;
}

Result prepare(const QString &source, const QString &stem, bool shrink)
{
    Result result;
    const Info info = probe(source);
    if (!info.video) {
        result.error = QCoreApplication::translate("Report", "This file has no video in it");
        return result;
    }
    const QString suffix = QFileInfo(source).suffix().toLower();
    const bool webm = suffix == QLatin1String("webm");
    const bool mp4 = suffix == QLatin1String("mp4") || suffix == QLatin1String("m4v") || suffix == QLatin1String("mov");
    // Longer than a few minutes and it takes a while, but nothing on the
    // page waits for it.
    const int timeout = int(std::max(120.0, info.seconds * 4) * 1000);

    bool made = false;
    if (!shrink && (webm || mp4)) {
        result.path = stem + (webm ? QStringLiteral(".webm") : QStringLiteral(".mp4"));
        QStringList arguments{QStringLiteral("-nostdin"), QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                              QStringLiteral("-i"), source, QStringLiteral("-map"), QStringLiteral("0:v:0"), QStringLiteral("-map"),
                              QStringLiteral("0:a:0?"), QStringLiteral("-c"), QStringLiteral("copy"), QStringLiteral("-map_metadata"),
                              QStringLiteral("-1"), QStringLiteral("-map_chapters"), QStringLiteral("-1")};
        if (!webm) {
            arguments << QStringLiteral("-movflags") << QStringLiteral("+faststart");
        }
        arguments << result.path;
        made = run(QStringLiteral("ffmpeg"), arguments, timeout) && QFileInfo(result.path).size() > 0;
        if (!made) {
            QFile::remove(result.path);
        }
    }
    if (!made) {
        // H.264 and AAC in MP4 play in every browser, GitHub's included.
        result.path = stem + QStringLiteral(".mp4");
        const int rate = videoRate(info.seconds, target);
        const int width = widthFor(rate);
        const QStringList arguments{QStringLiteral("-nostdin"), QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                                    QStringLiteral("-i"), source, QStringLiteral("-map"), QStringLiteral("0:v:0"), QStringLiteral("-map"),
                                    QStringLiteral("0:a:0?"), QStringLiteral("-map_metadata"), QStringLiteral("-1"), QStringLiteral("-map_chapters"),
                                    QStringLiteral("-1"), QStringLiteral("-vf"),
                                    QStringLiteral("scale='min(%1,iw)':-2").arg(width), QStringLiteral("-fpsmax"), QStringLiteral("30"),
                                    QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-preset"), QStringLiteral("veryfast"),
                                    QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), QStringLiteral("-b:v"), QStringLiteral("%1k").arg(rate),
                                    QStringLiteral("-maxrate"), QStringLiteral("%1k").arg(rate * 3 / 2), QStringLiteral("-bufsize"),
                                    QStringLiteral("%1k").arg(rate * 2), QStringLiteral("-c:a"), QStringLiteral("aac"), QStringLiteral("-b:a"),
                                    QStringLiteral("64k"), QStringLiteral("-ac"), QStringLiteral("2"), QStringLiteral("-movflags"),
                                    QStringLiteral("+faststart"), result.path};
        if (!run(QStringLiteral("ffmpeg"), arguments, timeout) || QFileInfo(result.path).size() == 0) {
            QFile::remove(result.path);
            result.path.clear();
            result.error = QCoreApplication::translate("Report", "The video couldn't be read");
            return result;
        }
    }

    result.seconds = info.seconds;
    result.bytes = QFileInfo(result.path).size();
    // A frame a little way in: the very first is often black.
    result.thumbnail = stem + QStringLiteral("-thumbnail.jpg");
    const double at = info.seconds > 2 ? 1.0 : 0.0;
    if (!run(QStringLiteral("ffmpeg"),
             {QStringLiteral("-nostdin"), QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-ss"),
              QString::number(at), QStringLiteral("-i"), result.path, QStringLiteral("-frames:v"), QStringLiteral("1"), QStringLiteral("-vf"),
              QStringLiteral("scale=184:-2"), result.thumbnail},
             30000)) {
        QFile::remove(result.thumbnail);
        result.thumbnail.clear();
    }
    return result;
}
}
