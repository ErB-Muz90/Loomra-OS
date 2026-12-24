#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class QProcess;

// Settings > Accessibility > Voice. The voices and their samples come from
// wildos-speech's Speech Dispatcher module (sd_wildos --list-voices), so a
// voice added there shows here with nothing to change in Settings. The
// choice goes to ~/.config/wildos/speech.json, which the module reads for
// every message: apps that use Speech Dispatcher hear it from the next
// thing they say, with no daemon to restart.
class SpeechVoices : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Speech)
    QML_SINGLETON

    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    // Whether wildos-speech is there to list any voices.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    // False until the model has been downloaded; eSpeak speaks meanwhile.
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    // [{ value, text, natural }]: every language with a voice to pick, the
    // one Loomra OS is in first. natural is false where only eSpeak speaks.
    Q_PROPERTY(QVariantList languages READ languages NOTIFY changed)
    // [{ name, group, language, label, natural, gender }]
    Q_PROPERTY(QVariantList voices READ voices NOTIFY changed)
    // Language to voice name (MALE1 or FEMALE1 for eSpeak), the default
    // where none is picked.
    Q_PROPERTY(QVariantMap chosen READ chosen NOTIFY changed)
    // Speech Dispatcher's scale, -100 to 100; 0 is the app's own speed.
    Q_PROPERTY(int rate READ rate NOTIFY changed)

public:
    explicit SpeechVoices(QObject *parent = nullptr);

    bool loaded() const { return m_loaded; }
    bool available() const { return !m_voices.isEmpty(); }
    bool ready() const { return m_ready; }
    QVariantList languages() const { return m_languages; }
    QVariantList voices() const { return m_voices; }
    QVariantMap chosen() const;
    int rate() const { return m_rate; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setVoice(const QString &group, const QString &name);
    Q_INVOKABLE void setRate(int rate);
    Q_INVOKABLE void play(const QString &name);

Q_SIGNALS:
    void changed();

private:
    void parse(const QByteArray &json);
    void readChoice();
    void writeChoice();
    QString languageName(const QString &code) const;

    bool m_loaded = false;
    bool m_ready = false;
    QVariantList m_languages;
    QVariantList m_voices;
    QVariantMap m_defaults;
    QVariantMap m_samples;
    QVariantMap m_picked;
    QString m_choicePath;
    int m_rate = 0;
    QProcess *m_list = nullptr;
    QProcess *m_preview = nullptr;
};
