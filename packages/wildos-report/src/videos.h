#pragma once

#include <QString>

// Videos for a report, made with ffmpeg and ffprobe (which Capture's
// recordings need too). Everything here blocks, so it runs off the main
// thread.
namespace Videos
{
// GitHub takes videos up to 10 MB on a free account; a little under it
// leaves room for the container's own bytes.
constexpr qint64 limit = 10 * 1000 * 1000;
constexpr qint64 target = 9500 * 1000;

struct Info {
    bool video = false;
    double seconds = 0;
    int width = 0;
    int height = 0;
};

struct Result {
    QString path;
    QString thumbnail;
    double seconds = 0;
    qint64 bytes = 0;
    QString error;
};

Info probe(const QString &path);

// The kilobits a second of picture that keep `seconds` of video, with its
// sound, under `bytes`; and the widest picture that rate still shows well.
int videoRate(double seconds, qint64 bytes);
int widthFor(int rate);

// A copy of `source` at `stem` plus .mp4 or .webm with no title, place,
// camera or other details, and a thumbnail beside it. MP4 and WebM are
// copied as they are; anything else, or `shrink`, is made into an MP4 that
// GitHub plays, under `target` when shrinking.
Result prepare(const QString &source, const QString &stem, bool shrink);
}
