#pragma once

#include <QObject>
#include <QPointF>
#include <QQmlEngine>
#include <QRectF>
#include <QVariant>

#include <libspeechd.h>

#include "langdetect.h"

// Read aloud, as in Edge and Word: the PDF's text spoken a piece at a time
// (PdfDocument::readingPieces) through Speech Dispatcher, so it uses the
// voice chosen for the whole PC, with the piece being read highlighted.
// Each piece is read in its own language (LangDetect), so Italian is read
// by the voice picked for Italian, not the English one.
// The connection is opened on the first Play and closed with the bar, so
// nothing stays connected while PDF is only open.
class ReadAloud : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // The bar is open.
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    // Speaking, rather than paused or stopped.
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    // The piece being read: its page, its lines and the area round them,
    // in fractions of the page. page is -1 when nothing is.
    Q_PROPERTY(int page READ page NOTIFY pieceChanged)
    Q_PROPERTY(QVariantList rects READ rects NOTIFY pieceChanged)
    Q_PROPERTY(QRectF area READ area NOTIFY pieceChanged)

public:
    static ReadAloud *create(QQmlEngine *, QJSEngine *);
    ~ReadAloud() override;

    bool active() const;
    bool playing() const;
    int page() const;
    QVariantList rects() const;
    QRectF area() const;

    // From the word nearest a point on a page to the end of the document.
    Q_INVOKABLE void readFrom(int page, const QPointF &point);
    // Just these words of a page (a selection), then stops.
    Q_INVOKABLE void readWords(int page, int first, int last);
    // Play goes on from the piece shown; with none (after Stop) it starts
    // again where the last reading started.
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    // Back to where the reading started, not speaking.
    Q_INVOKABLE void stop();
    // Stops and closes the bar.
    Q_INVOKABLE void close();
    Q_INVOKABLE void nextParagraph();
    Q_INVOKABLE void previousParagraph();

Q_SIGNALS:
    void activeChanged();
    void playingChanged();
    void pieceChanged();
    // There is no text from where reading was asked to start: a scanned
    // PDF is pictures of its pages.
    void nothingToRead();
    // Speech Dispatcher could not be reached.
    void cannotSpeak();

private:
    explicit ReadAloud(QObject *parent = nullptr);

    struct Start {
        int page = -1;
        int first = 0;
        int last = -1;
        bool justThese = false;
    };

    void begin(const Start &start);
    // The first page from page on with something to read, loaded at its
    // first piece; false at the end of the document.
    bool loadFrom(int page, int first = 0);
    void show(int index);
    void speak();
    void spoken(size_t message, bool finished);
    friend void readAloudEvent(size_t, size_t, int);
    void setPlaying(bool playing);
    void setActive(bool active);
    void cancel();
    // The language to read the piece in, for Speech Dispatcher.
    QString languageOf(const QString &text);
    bool openSpeech();
    void closeSpeech();
    void clear();

    SPDConnection *m_speech = nullptr;
    // The message being spoken; 0 when none is ours.
    size_t m_message = 0;
    Start m_start;
    int m_page = -1;
    QVariantList m_pieces;
    int m_index = -1;
    bool m_active = false;
    bool m_playing = false;
    // The language the piece before was in, the PDF's own (from its /Lang,
    // when it has one) and the one the connection was last set to.
    QString m_previousLanguage;
    QString m_languageOfPath;
    LangDetect::Locale m_documentLocale;
    QString m_spokenLanguage;
};
