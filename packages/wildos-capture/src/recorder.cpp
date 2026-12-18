#include "recorder.h"

#include "qwayland-zkde-screencast-unstable-v1.h"

#include <KPipeWire/PipeWireRecord>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QScreen>
#include <QStandardPaths>
#include <QWaylandClientExtensionTemplate>

class ScreencastStream : public QObject, public QtWayland::zkde_screencast_stream_unstable_v1
{
    Q_OBJECT

public:
    explicit ScreencastStream(::zkde_screencast_stream_unstable_v1 *stream, QObject *parent)
        : QObject(parent)
        , QtWayland::zkde_screencast_stream_unstable_v1(stream)
    {
    }

    ~ScreencastStream() override
    {
        close();
    }

Q_SIGNALS:
    void created(uint node);
    void failed(const QString &error);
    void closed();

protected:
    void zkde_screencast_stream_unstable_v1_created(uint32_t node) override
    {
        Q_EMIT created(node);
    }
    void zkde_screencast_stream_unstable_v1_failed(const QString &error) override
    {
        Q_EMIT failed(error);
    }
    void zkde_screencast_stream_unstable_v1_closed() override
    {
        Q_EMIT closed();
    }
};

class Screencasting : public QWaylandClientExtensionTemplate<Screencasting>, public QtWayland::zkde_screencast_unstable_v1
{
public:
    Screencasting()
        : QWaylandClientExtensionTemplate<Screencasting>(3)
    {
        initialize();
    }

    ~Screencasting() override
    {
        if (isActive()) {
            destroy();
        }
    }
};

Recorder::Recorder(QObject *parent)
    : QObject(parent)
{
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        m_casting = std::make_unique<Screencasting>();
    }
    m_tick.setInterval(500);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        Q_EMIT secondsChanged();
        if (m_limit > 0 && seconds() >= m_limit) {
            stop();
        }
    });
}

Recorder::~Recorder()
{
    if (m_record) {
        m_record->stop();
    }
    stopAudio();
    for (const QString &file : std::as_const(m_audioFiles)) {
        QFile::remove(file);
    }
}

void Recorder::setAudio(bool system, bool microphone)
{
    m_systemAudio = system;
    m_microphone = microphone;
}

void Recorder::startAudio()
{
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(folder);
    const QString stem = folder + QStringLiteral("/recording-") + QString::number(QCoreApplication::applicationPid());
    auto start = [this](const QString &file, const QString &properties) {
        auto *process = new QProcess(this);
        process->setProcessChannelMode(QProcess::ForwardedChannels);
        process->start(QStringLiteral("pw-record"),
                       {QStringLiteral("-P"), properties, QStringLiteral("--rate"), QStringLiteral("48000"), QStringLiteral("--channels"),
                        QStringLiteral("2"), file});
        m_audio.append(process);
        m_audioFiles.append(file);
    };
    // Shown in the volume mixer's recording list under this name.
    if (m_systemAudio) {
        start(stem + QStringLiteral("-system.wav"),
              QStringLiteral("{ stream.capture.sink=true node.name=wildos-capture-system node.description=\"Screen recording\" }"));
    }
    if (m_microphone) {
        start(stem + QStringLiteral("-microphone.wav"),
              QStringLiteral("{ node.name=wildos-capture-microphone node.description=\"Screen recording\" }"));
    }
}

void Recorder::stopAudio()
{
    for (QProcess *process : std::as_const(m_audio)) {
        // pw-record finishes the WAV header on SIGTERM.
        process->terminate();
    }
}

bool Recorder::available() const
{
    return m_casting && m_casting->isActive();
}

QString Recorder::nextPath(const QString &extension) const
{
    if (!m_outputStem.isEmpty()) {
        const QString path = m_outputStem + QStringLiteral("-recording.") + extension;
        QFile::remove(path);
        return path;
    }
    // Snipping Tool keeps recordings in Videos\Screen Recordings.
    QString videos = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (videos.isEmpty()) {
        videos = QDir::homePath() + QStringLiteral("/Videos");
    }
    const QString folder = videos + QStringLiteral("/Screen recordings");
    QDir().mkpath(folder);
    const QString stem = folder + QStringLiteral("/Screen recording ") + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HHmmss"));
    QString path = stem + QLatin1Char('.') + extension;
    for (int n = 2; QFileInfo::exists(path); ++n) {
        path = stem + QStringLiteral(" (%1).").arg(n) + extension;
    }
    return path;
}

void Recorder::recordArea(const QRect &area, qreal scale)
{
    if (!available() || m_recording) {
        Q_EMIT failed(tr("Screen recording is not available right now."));
        return;
    }
    attach(new ScreencastStream(m_casting->stream_region(area.x(), area.y(), area.width(), area.height(), wl_fixed_from_double(scale),
                                                         QtWayland::zkde_screencast_unstable_v1::pointer_embedded),
                                this));
}

void Recorder::recordWindow(const QString &id)
{
    if (!available() || m_recording) {
        Q_EMIT failed(tr("Screen recording is not available right now."));
        return;
    }
    attach(new ScreencastStream(m_casting->stream_window(id, QtWayland::zkde_screencast_unstable_v1::pointer_embedded), this));
}

void Recorder::recordScreen(QScreen *screen)
{
    if (!screen) {
        return;
    }
    recordArea(screen->geometry(), screen->devicePixelRatio());
}

void Recorder::attach(ScreencastStream *stream)
{
    m_stream = stream;
    m_recording = true;
    Q_EMIT recordingChanged();

    connect(stream, &ScreencastStream::failed, this, [this](const QString &error) {
        qWarning("Screen recording stream failed: %s", qPrintable(error));
        m_recording = false;
        dropStream();
        Q_EMIT recordingChanged();
        Q_EMIT failed(tr("The recording could not start."));
    });
    connect(stream, &ScreencastStream::closed, this, &Recorder::stop);
    connect(stream, &ScreencastStream::created, this, [this](uint node) {
        m_record = new PipeWireRecord(this);
        // MP4 plays everywhere, Windows included; WebM when this machine's
        // FFmpeg has no H.264 encoder.
        const auto encoders = m_record->suggestedEncoders();
        for (auto wanted : {PipeWireBaseEncodedStream::H264Main, PipeWireBaseEncodedStream::H264Baseline, PipeWireBaseEncodedStream::VP9,
                            PipeWireBaseEncodedStream::VP8}) {
            if (encoders.contains(wanted)) {
                m_record->setEncoder(wanted);
                break;
            }
        }
        if (!m_outputStem.isEmpty()) {
            // A report's video: 30 frames a second and a lower quality keep
            // a minute of a large screen near GitHub's 10 MB for videos,
            // and still show what happened.
            m_record->setMaxFramerate(30);
            m_record->setQuality(45);
        }
        m_path = nextPath(m_record->extension());
        m_record->setOutput(m_path);
        m_record->setNodeId(node);
        connect(m_record, &PipeWireBaseEncodedStream::errorFound, this, [](const QString &error) {
            qWarning("Screen recording: %s", qPrintable(error));
        });
        connect(m_record, &PipeWireBaseEncodedStream::stateChanged, this, [this] {
            if (m_record->state() != PipeWireBaseEncodedStream::Idle || !m_finishing) {
                return;
            }
            // The encoder has drained, so KWin can stop sending frames.
            dropStream();
            // Its destructor reports the state once more, by which time
            // m_record is already gone.
            disconnect(m_record, nullptr, this, nullptr);
            m_record->deleteLater();
            m_record = nullptr;
            addAudio();
        });
        // The video's clock starts at KWin's first frame, which it sends
        // as soon as KPipeWire connects, so the sound starts with it.
        startAudio();
        m_record->start();
        m_elapsed.start();
        m_tick.start();
        Q_EMIT secondsChanged();
    });
}

void Recorder::dropStream()
{
    if (m_stream) {
        disconnect(m_stream, nullptr, this, nullptr);
        m_stream->deleteLater();
        m_stream = nullptr;
    }
}

void Recorder::stop()
{
    if (!m_recording || m_finishing) {
        return;
    }
    m_tick.stop();
    m_elapsed.invalidate();
    if (!m_record) {
        dropStream();
        m_recording = false;
        Q_EMIT recordingChanged();
        // Stopped before KWin sent anything; whoever waits on the video
        // has to hear that none is coming.
        Q_EMIT failed(tr("Nothing was recorded."));
        return;
    }
    m_finishing = true;
    Q_EMIT recordingChanged();
    stopAudio();
    m_record->stop();
}

void Recorder::addAudio()
{
    QStringList inputs;
    for (int i = 0; i < m_audio.size(); ++i) {
        m_audio[i]->waitForFinished(3000);
        // A WAV header alone: pw-record had nothing to record from.
        if (QFileInfo(m_audioFiles[i]).size() > 1024) {
            inputs.append(m_audioFiles[i]);
        }
    }
    qDeleteAll(m_audio);
    m_audio.clear();
    if (inputs.isEmpty() || QFileInfo(m_path).size() == 0) {
        done();
        return;
    }

    const bool webm = m_path.endsWith(QLatin1String(".webm"));
    const QString joined = m_path + QStringLiteral(".part");
    QStringList arguments{QStringLiteral("-nostdin"), QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                          QStringLiteral("-i"), m_path};
    for (const QString &input : std::as_const(inputs)) {
        arguments << QStringLiteral("-i") << input;
    }
    arguments << QStringLiteral("-map") << QStringLiteral("0:v");
    if (inputs.size() == 2) {
        // normalize=0 keeps each at its own level instead of halving both.
        arguments << QStringLiteral("-filter_complex") << QStringLiteral("[1:a][2:a]amix=inputs=2:duration=longest:normalize=0[a]")
                  << QStringLiteral("-map") << QStringLiteral("[a]");
    } else {
        arguments << QStringLiteral("-map") << QStringLiteral("1:a");
    }
    // The video is copied as it is. No -shortest: KWin sends no frames while
    // nothing on screen changes, so the video can end before the sound does
    // and players hold its last frame.
    arguments << QStringLiteral("-c:v") << QStringLiteral("copy");
    if (webm) {
        arguments << QStringLiteral("-c:a") << QStringLiteral("libopus") << QStringLiteral("-b:a") << QStringLiteral("160k") << QStringLiteral("-f")
                  << QStringLiteral("webm");
    } else {
        arguments << QStringLiteral("-c:a") << QStringLiteral("aac") << QStringLiteral("-b:a") << QStringLiteral("192k") << QStringLiteral("-movflags")
                  << QStringLiteral("+faststart") << QStringLiteral("-f") << QStringLiteral("mp4");
    }
    arguments << joined;

    auto *ffmpeg = new QProcess(this);
    ffmpeg->setProcessChannelMode(QProcess::ForwardedChannels);
    connect(ffmpeg, &QProcess::finished, this, [this, ffmpeg, joined](int code, QProcess::ExitStatus status) {
        ffmpeg->deleteLater();
        if (status == QProcess::NormalExit && code == 0 && QFileInfo(joined).size() > 0) {
            QFile::remove(m_path);
            QFile::rename(joined, m_path);
        } else {
            // The video without sound is better than nothing.
            qWarning("Screen recording: ffmpeg could not add the sound (exit %d)", code);
            QFile::remove(joined);
        }
        done();
    });
    connect(ffmpeg, &QProcess::errorOccurred, this, [this, ffmpeg](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) {
            return;
        }
        qWarning("Screen recording: ffmpeg is missing, the recording has no sound");
        ffmpeg->deleteLater();
        done();
    });
    ffmpeg->start(QStringLiteral("ffmpeg"), arguments);
}

void Recorder::done()
{
    for (const QString &file : std::as_const(m_audioFiles)) {
        QFile::remove(file);
    }
    m_audioFiles.clear();
    m_finishing = false;
    m_recording = false;
    Q_EMIT recordingChanged();
    if (QFileInfo(m_path).size() > 0) {
        Q_EMIT finished(m_path);
    } else {
        Q_EMIT failed(tr("Nothing was recorded."));
    }
}

#include "recorder.moc"
