#include "speechvoices.h"

#include <QDir>
#include <QFile>
#include <QCollator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QSaveFile>

namespace
{
const QString module = QStringLiteral("/usr/lib/speech-dispatcher-modules/sd_wildos");

// As wildos-speech keeps choices: by language, with Brazil's Portuguese
// apart from Portugal's.
QString groupOf(const QString &language)
{
    const QString lower = language.toLower().replace(QLatin1Char('_'), QLatin1Char('-'));
    return lower.startsWith(QLatin1String("pt-br")) ? QStringLiteral("pt-br") : lower.section(QLatin1Char('-'), 0, 0);
}
}

SpeechVoices::SpeechVoices(QObject *parent)
    : QObject(parent)
{
}

void SpeechVoices::refresh()
{
    if (m_list) {
        return;
    }
    // Run when the page opens rather than at start-up: Python takes a
    // moment to start, and nothing stays running afterwards.
    m_list = new QProcess(this);
    m_list->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_list->setStandardInputFile(QProcess::nullDevice());
    connect(m_list, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        const QByteArray out = m_list->readAllStandardOutput();
        m_list->deleteLater();
        m_list = nullptr;
        if (status == QProcess::NormalExit && code == 0) {
            parse(out);
        }
        m_loaded = true;
        Q_EMIT changed();
    });
    connect(m_list, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) {
            return;
        }
        m_list->deleteLater();
        m_list = nullptr;
        m_loaded = true;
        Q_EMIT changed();
    });
    m_list->start(module, {QStringLiteral("--list-voices")});
}

void SpeechVoices::parse(const QByteArray &json)
{
    const QJsonObject data = QJsonDocument::fromJson(json).object();
    m_ready = data.value(QStringLiteral("ready")).toBool();
    m_defaults = data.value(QStringLiteral("defaults")).toObject().toVariantMap();
    m_samples = data.value(QStringLiteral("samples")).toObject().toVariantMap();
    m_choicePath = data.value(QStringLiteral("choice")).toString();

    m_voices.clear();
    QStringList natural;
    QStringList standard;
    for (const QJsonValue &v : data.value(QStringLiteral("voices")).toArray()) {
        const QJsonObject voice = v.toObject();
        const QString name = voice.value(QStringLiteral("name")).toString();
        const QString language = voice.value(QStringLiteral("language")).toString();
        const QString group = voice.value(QStringLiteral("group")).toString();
        const QString engine = voice.value(QStringLiteral("engine")).toString();
        if (name.isEmpty() || language.isEmpty() || group.isEmpty()) {
            continue;
        }
        const bool kokoro = engine == QLatin1String("kokoro");
        QStringList &groups = kokoro ? natural : standard;
        if (!natural.contains(group) && !standard.contains(group)) {
            groups << group;
        }
        //: A voice in Settings > Accessibility > Voice: its name, then its language ("Emma, British English")
        const QString label = kokoro ? tr("%1, %2").arg(voice.value(QStringLiteral("title")).toString(), languageName(language))
                                     //: eSpeak NG's voice for a language Loomra OS has no natural voices for
                                     : tr("Standard voice");
        m_voices << QVariantMap{{QStringLiteral("name"), name},
                                {QStringLiteral("group"), group},
                                {QStringLiteral("language"), language},
                                {QStringLiteral("label"), label},
                                {QStringLiteral("natural"), kokoro},
                                {QStringLiteral("gender"), voice.value(QStringLiteral("gender")).toString()}};
    }

    // The language Loomra OS is in first, then those with natural voices in
    // the module's order, then the rest by name.
    QCollator collator;
    std::sort(standard.begin(), standard.end(), [this, &collator](const QString &a, const QString &b) {
        return collator.compare(languageName(a), languageName(b)) < 0;
    });
    QStringList groups = natural + standard;
    const QString own = groupOf(QLocale().bcp47Name());
    if (groups.removeOne(own)) {
        groups.prepend(own);
    }
    m_languages.clear();
    for (const QString &group : std::as_const(groups)) {
        m_languages << QVariantMap{{QStringLiteral("value"), group}, {QStringLiteral("text"), languageName(group)},
                                   {QStringLiteral("natural"), natural.contains(group)}};
    }
    readChoice();
}

QVariantMap SpeechVoices::chosen() const
{
    // Until something is picked, an app hears the module's default.
    QVariantMap result = m_defaults;
    for (auto it = m_picked.cbegin(); it != m_picked.cend(); ++it) {
        result.insert(it.key(), it.value());
    }
    return result;
}

void SpeechVoices::readChoice()
{
    m_picked.clear();
    m_rate = 0;
    QFile file(m_choicePath);
    if (m_choicePath.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonObject data = QJsonDocument::fromJson(file.readAll()).object();
    m_picked = data.value(QStringLiteral("voices")).toObject().toVariantMap();
    m_rate = qBound(-100, data.value(QStringLiteral("rate")).toInt(), 100);
}

void SpeechVoices::writeChoice()
{
    if (m_choicePath.isEmpty()) {
        return;
    }
    QDir().mkpath(QFileInfo(m_choicePath).absolutePath());
    QSaveFile file(m_choicePath);
    if (!file.open(QIODevice::WriteOnly)) {
        return;
    }
    const QJsonObject data{{QStringLiteral("voices"), QJsonObject::fromVariantMap(m_picked)}, {QStringLiteral("rate"), m_rate}};
    file.write(QJsonDocument(data).toJson());
    file.commit();
}

void SpeechVoices::setVoice(const QString &group, const QString &name)
{
    if (m_picked.value(group).toString() == name) {
        return;
    }
    m_picked.insert(group, name);
    writeChoice();
    Q_EMIT changed();
}

void SpeechVoices::setRate(int rate)
{
    rate = qBound(-100, rate, 100);
    if (rate == m_rate) {
        return;
    }
    m_rate = rate;
    writeChoice();
    Q_EMIT changed();
}

void SpeechVoices::play(const QString &name)
{
    QVariantMap voice;
    for (const QVariant &v : std::as_const(m_voices)) {
        if (v.toMap().value(QStringLiteral("name")).toString() == name) {
            voice = v.toMap();
            break;
        }
    }
    if (voice.isEmpty()) {
        return;
    }
    QString sample = m_samples.value(voice.value(QStringLiteral("group")).toString()).toString();
    if (sample.isEmpty()) {
        return;
    }

    // No rate is given, so the module adds the speed set here, as it would
    // for an app. A sample still playing is cut off rather than queued.
    QStringList args{QStringLiteral("-w"), QStringLiteral("-o"), QStringLiteral("wildos"), QStringLiteral("-y"), name,
                     QStringLiteral("-l"), voice.value(QStringLiteral("language")).toString()};
    if (m_preview) {
        args.prepend(QStringLiteral("-C"));
    }
    args << sample;
    auto *process = new QProcess(this);
    process->setProcessChannelMode(QProcess::ForwardedChannels);
    connect(process, &QProcess::finished, process, &QObject::deleteLater);
    connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            process->deleteLater();
        }
    });
    connect(process, &QObject::destroyed, this, [this, process] {
        if (m_preview == process) {
            m_preview = nullptr;
        }
    });
    m_preview = process;
    process->start(QStringLiteral("spd-say"), args);
}

QString SpeechVoices::languageName(const QString &code) const
{
    const QString lower = code.toLower();
    if (lower == QLatin1String("en-gb")) {
        return tr("British English");
    }
    if (lower == QLatin1String("en-us")) {
        return tr("American English");
    }
    // Each language in its own words, as the display language list shows
    // them; Brazil's Portuguese says so, as Portugal's is listed too.
    const QString region = code.section(QLatin1Char('-'), 1, 1);
    const QLocale locale(region.isEmpty() ? code : code.section(QLatin1Char('-'), 0, 0) + QLatin1Char('_') + region.toUpper());
    if (locale.language() == QLocale::C) {
        return code;
    }
    QString name = locale.language() == QLocale::English ? QStringLiteral("English") : locale.nativeLanguageName();
    if (!name.isEmpty()) {
        name[0] = name.at(0).toUpper();
    }
    if (lower == QLatin1String("pt-br")) {
        name += QStringLiteral(" (%1)").arg(locale.nativeTerritoryName());
    }
    return name;
}
