#include "readaloud.h"

#include "document.h"

#include <QFile>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>

#include <algorithm>
#include <cmath>
#include <cstdlib>


void readAloudEvent(size_t message, size_t client, int finished);

namespace
{
ReadAloud *self = nullptr;

QRectF toRect(const QVariant &v)
{
    const QVariantMap m = v.toMap();
    return QRectF(m.value(QStringLiteral("x")).toDouble(), m.value(QStringLiteral("y")).toDouble(), m.value(QStringLiteral("width")).toDouble(),
                  m.value(QStringLiteral("height")).toDouble());
}

// The language a PDF says its text is in, from the /Lang in its catalogue.
// Poppler does not hand it out, so the file is looked through where the
// catalogue usually is, its start and end. In compressed object streams it
// cannot be seen; the text's own words decide then, as they mostly do.
LangDetect::Locale pdfLanguage(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    constexpr qint64 span = 256 * 1024;
    QByteArray data = file.read(span);
    if (file.size() > span) {
        file.seek(std::max(file.size() - span, span));
        data += file.read(span);
    }
    static const QRegularExpression lang(QStringLiteral("/Lang\\s*\\(([A-Za-z]{2,3}(?:[-_][A-Za-z0-9]{1,8})*)\\)"));
    const QRegularExpressionMatch m = lang.match(QString::fromLatin1(data));
    return m.hasMatch() ? LangDetect::parseLocale(m.captured(1)) : LangDetect::Locale{};
}

// Speech Dispatcher calls back on its own thread; the work is done on the
// main one.
void onEnd(size_t message, size_t client, SPDNotificationType type)
{
    readAloudEvent(message, client, type == SPD_EVENT_END ? 1 : 0);
}
}

void readAloudEvent(size_t message, size_t, int finished)
{
    QPointer<ReadAloud> reader = self;
    if (!reader) {
        return;
    }
    QMetaObject::invokeMethod(reader, [reader, message, finished]() {
        if (reader) {
            reader->spoken(message, finished != 0);
        }
    }, Qt::QueuedConnection);
}

ReadAloud::ReadAloud(QObject *parent)
    : QObject(parent)
{
    self = this;
    // Another file opened in this window: what was being read is gone.
    QObject::connect(PdfDocument::instance(), &PdfDocument::loadedChanged, this, &ReadAloud::close);
    m_volume = std::clamp(QSettings().value(QStringLiteral("readAloud/volume"), 100).toInt(), 0, 100);
    // A voice takes its volume when a piece starts, so the piece being read
    // is started again once the slider has stopped moving, rather than at
    // every step of a drag.
    m_volumeSettled.setSingleShot(true);
    m_volumeSettled.setInterval(350);
    QObject::connect(&m_volumeSettled, &QTimer::timeout, this, &ReadAloud::respeak);
}

ReadAloud::~ReadAloud()
{
    closeSpeech();
    self = nullptr;
}

ReadAloud *ReadAloud::create(QQmlEngine *, QJSEngine *)
{
    static ReadAloud *reader = new ReadAloud;
    QJSEngine::setObjectOwnership(reader, QJSEngine::CppOwnership);
    return reader;
}

bool ReadAloud::active() const
{
    return m_active;
}

bool ReadAloud::playing() const
{
    return m_playing;
}

int ReadAloud::page() const
{
    return m_index >= 0 ? m_page : -1;
}

QVariantList ReadAloud::rects() const
{
    if (m_index < 0 || m_index >= m_pieces.size()) {
        return {};
    }
    return m_pieces.at(m_index).toMap().value(QStringLiteral("rects")).toList();
}

QRectF ReadAloud::area() const
{
    QRectF out;
    for (const QVariant &r : rects()) {
        out = out.united(toRect(r));
    }
    return out;
}

int ReadAloud::volume() const
{
    return m_volume;
}

void ReadAloud::setVolume(int volume)
{
    volume = std::clamp(volume, 0, 100);
    if (volume == m_volume) {
        return;
    }
    m_volume = volume;
    QSettings().setValue(QStringLiteral("readAloud/volume"), m_volume);
    Q_EMIT volumeChanged();
    if (m_speech) {
        spd_set_volume(m_speech, speechVolume());
    }
    if (m_message != 0) {
        m_volumeSettled.start();
    }
}

int ReadAloud::speechVolume() const
{
    // Speech Dispatcher's -100 to 100 is a straight scale of loudness, so
    // the slider goes through a cube, as Plasma's volume sliders do, for
    // its middle to sound like the middle.
    const double gain = std::pow(m_volume / 100.0, 3);
    return int(std::lround(gain * 200 - 100));
}

void ReadAloud::respeak()
{
    if (m_playing && m_message != 0) {
        cancel();
        speak();
    }
}

void ReadAloud::readFrom(int page, const QPointF &point)
{
    const int word = PdfDocument::instance()->wordAt(page, point);
    begin({page, std::max(word, 0), -1, false});
}

void ReadAloud::readWords(int page, int first, int last)
{
    begin({page, first, last, true});
}

void ReadAloud::begin(const Start &start)
{
    cancel();
    m_start = start;
    m_previousLanguage.clear();
    const QString path = PdfDocument::instance()->path();
    if (path != m_languageOfPath) {
        m_languageOfPath = path;
        m_documentLocale = pdfLanguage(path);
    }
    bool found = false;
    if (start.justThese) {
        m_page = start.page;
        m_pieces = PdfDocument::instance()->readingPieces(start.page, start.first, start.last);
        found = !m_pieces.isEmpty();
        if (found) {
            show(0);
        }
    } else {
        found = loadFrom(start.page, start.first);
    }
    if (!found) {
        clear();
        setPlaying(false);
        Q_EMIT nothingToRead();
        return;
    }
    setActive(true);
    setPlaying(true);
    speak();
}

bool ReadAloud::loadFrom(int page, int first)
{
    PdfDocument *document = PdfDocument::instance();
    for (int p = std::max(page, 0); p < document->pageCount(); ++p) {
        const QVariantList pieces = document->readingPieces(p, p == page ? first : 0, -1);
        if (!pieces.isEmpty()) {
            m_page = p;
            m_pieces = pieces;
            show(0);
            return true;
        }
    }
    return false;
}

void ReadAloud::show(int index)
{
    m_index = index;
    Q_EMIT pieceChanged();
}

void ReadAloud::play()
{
    if (m_playing) {
        return;
    }
    if (m_index < 0) {
        if (m_start.page < 0) {
            return;
        }
        begin(m_start);
        return;
    }
    setPlaying(true);
    speak();
}

void ReadAloud::pause()
{
    // Speech Dispatcher's own pause waits for the end of the piece with
    // voices that don't report where they are, Loomra OS's among them, so a
    // pause stops and Play says the piece again from its start.
    cancel();
    setPlaying(false);
}

void ReadAloud::stop()
{
    cancel();
    setPlaying(false);
    clear();
}

void ReadAloud::close()
{
    stop();
    closeSpeech();
    m_start = {};
    setActive(false);
}

void ReadAloud::nextParagraph()
{
    if (m_index < 0) {
        return;
    }
    const int paragraph = m_pieces.at(m_index).toMap().value(QStringLiteral("paragraph")).toInt();
    int next = m_index + 1;
    while (next < m_pieces.size() && m_pieces.at(next).toMap().value(QStringLiteral("paragraph")).toInt() == paragraph) {
        ++next;
    }
    cancel();
    if (next < m_pieces.size()) {
        show(next);
    } else if (m_start.justThese || !loadFrom(m_page + 1)) {
        stop();
        return;
    }
    if (m_playing) {
        speak();
    }
}

void ReadAloud::previousParagraph()
{
    if (m_index < 0) {
        return;
    }
    auto paragraphOf = [this](int i) {
        return m_pieces.at(i).toMap().value(QStringLiteral("paragraph")).toInt();
    };
    // The start of the paragraph before this one, as a media player's
    // Previous goes to the track before.
    const int wanted = paragraphOf(m_index) - 1;
    cancel();
    if (wanted >= 0) {
        int i = 0;
        while (paragraphOf(i) != wanted) {
            ++i;
        }
        show(i);
    } else {
        bool moved = false;
        PdfDocument *document = PdfDocument::instance();
        for (int p = m_page - 1; p >= 0 && !m_start.justThese; --p) {
            const QVariantList pieces = document->readingPieces(p);
            if (pieces.isEmpty()) {
                continue;
            }
            // The last paragraph of the page before with any text.
            m_page = p;
            m_pieces = pieces;
            int i = int(pieces.size()) - 1;
            while (i > 0 && paragraphOf(i - 1) == paragraphOf(i)) {
                --i;
            }
            show(i);
            moved = true;
            break;
        }
        if (!moved) {
            show(0);
        }
    }
    if (m_playing) {
        speak();
    }
}

void ReadAloud::speak()
{
    if (m_index < 0 || m_index >= m_pieces.size()) {
        return;
    }
    if (!openSpeech()) {
        setPlaying(false);
        Q_EMIT cannotSpeak();
        return;
    }
    const QString piece = m_pieces.at(m_index).toMap().value(QStringLiteral("text")).toString();
    const QString language = languageOf(piece);
    if (language != m_spokenLanguage) {
        spd_set_language(m_speech, language.toUtf8().constData());
        m_spokenLanguage = language;
    }
    const QByteArray text = piece.toUtf8();
    const int message = spd_say(m_speech, SPD_TEXT, text.constData());
    if (message < 0) {
        closeSpeech();
        setPlaying(false);
        Q_EMIT cannotSpeak();
        return;
    }
    m_message = size_t(message);
}

QString ReadAloud::languageOf(const QString &text)
{
    QList<LangDetect::Locale> preferred;
    for (const LangDetect::Locale &l : {m_documentLocale, LangDetect::uiLocale()}) {
        if (!l.language.isEmpty()) {
            preferred.append(l);
        }
    }
    QStringList hints{m_previousLanguage};
    for (const LangDetect::Locale &l : preferred) {
        hints.append(l.language);
    }
    m_previousLanguage = LangDetect::detect(text, hints);
    return LangDetect::speechLanguage(m_previousLanguage, text, preferred);
}

void ReadAloud::spoken(size_t message, bool finished)
{
    if (message != m_message || m_message == 0) {
        return;
    }
    m_message = 0;
    if (!finished) {
        // Something else spoke over it (a screen reader, another app):
        // wait, as a pause, rather than talk over it.
        setPlaying(false);
        return;
    }
    if (m_index + 1 < m_pieces.size()) {
        show(m_index + 1);
    } else if (m_start.justThese || !loadFrom(m_page + 1)) {
        // The end: back to where it started, ready to play again.
        setPlaying(false);
        clear();
        return;
    }
    speak();
}

void ReadAloud::cancel()
{
    if (m_message != 0 && m_speech) {
        m_message = 0;
        spd_cancel(m_speech);
    }
    m_message = 0;
}

bool ReadAloud::openSpeech()
{
    if (m_speech) {
        return true;
    }
    char *error = nullptr;
    m_speech = spd_open2("wildos-pdf", "read-aloud", nullptr, SPD_MODE_THREADED, nullptr, 1, &error);
    free(error);
    if (!m_speech) {
        return false;
    }
    m_spokenLanguage.clear();
    spd_set_volume(m_speech, speechVolume());
    m_speech->callback_end = onEnd;
    m_speech->callback_cancel = onEnd;
    spd_set_notification_on(m_speech, SPD_END);
    spd_set_notification_on(m_speech, SPD_CANCEL);
    return true;
}

void ReadAloud::closeSpeech()
{
    if (m_speech) {
        m_message = 0;
        spd_cancel(m_speech);
        spd_close(m_speech);
        m_speech = nullptr;
    }
}

void ReadAloud::clear()
{
    m_pieces.clear();
    m_page = -1;
    show(-1);
}

void ReadAloud::setPlaying(bool playing)
{
    if (m_playing != playing) {
        m_playing = playing;
        Q_EMIT playingChanged();
    }
}

void ReadAloud::setActive(bool active)
{
    if (m_active != active) {
        m_active = active;
        Q_EMIT activeChanged();
    }
}
