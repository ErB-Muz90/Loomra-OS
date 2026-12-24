#pragma once

// The regional formats chosen in Settings > Time and language > Language and
// region, part by part (LC_TIME, LC_NUMERIC, LC_MONETARY, LC_MEASUREMENT,
// LC_PAPER, LC_COLLATE). Settings writes each to plasma-localerc [Formats];
// startplasma exports them at sign-in, which is all QLocale::system() and
// Qt.locale() ever see, so an app running when the choice changes, or one
// started by a program that was, kept the old formats until the next
// sign-in. This reads the file as it is now.
//
// WildOS.UI's RegionFormat singleton uses this for QML. Loomra OS's C++ apps
// cannot link a QML plugin, so each one that needs it carries a copy of
// this file beside clockformat.h. packages/wildos-ui/src/regionlocale.h is
// the one to edit; tools/check-deps.sh fails if a copy differs from it.

#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

namespace RegionLocale
{

// "en_US.UTF-8" and "en_US.utf8@euro" are "en_US" to Qt; POSIX is C.
inline QString name(const QString &locale)
{
    const QString bare = locale.trimmed().section(QLatin1Char('@'), 0, 0).section(QLatin1Char('.'), 0, 0);
    return bare == QLatin1String("POSIX") ? QStringLiteral("C") : bare;
}

// The ranking glibc uses (LC_ALL, then the part's own variable, then LANG),
// with each value Settings wrote before the session's own, as startplasma
// exports the file at sign-in, so it is the same or newer. The first one
// set wins; none set is empty.
inline QString pick(const QString &envAll, const QString &configured, const QString &session, const QString &configuredLang,
                    const QString &sessionLang)
{
    for (const QString &value : {envAll, configured, session, configuredLang, sessionLang}) {
        const QString locale = name(value);
        if (!locale.isEmpty()) {
            return locale;
        }
    }
    return {};
}

// plasma-localerc [Formats], read again only when the file changes, so this
// is cheap enough to call for every row of a list.
inline QHash<QString, QString> configured()
{
    static const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/plasma-localerc");
    static bool loaded = false;
    static QDateTime seen;
    static qint64 size = -1;
    static QHash<QString, QString> cached;
    const QFileInfo info(path);
    const QDateTime modified = info.exists() ? info.lastModified() : QDateTime();
    const qint64 bytes = info.exists() ? info.size() : -1;
    if (loaded && modified == seen && bytes == size) {
        return cached;
    }
    loaded = true;
    seen = modified;
    size = bytes;
    cached.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return cached;
    }
    bool inGroup = false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            inGroup = line == QLatin1String("[Formats]");
        } else if (inGroup && line.contains(QLatin1Char('='))) {
            // KConfig marks a value set by the administrator as key[$i].
            const QString key = line.section(QLatin1Char('='), 0, 0).section(QLatin1Char('['), 0, 0).trimmed();
            cached.insert(key, line.section(QLatin1Char('='), 1).trimmed());
        }
    }
    return cached;
}

// The locale name one part follows: "en_US", "de_DE", "C".
inline QString category(const QString &part)
{
    const QHash<QString, QString> formats = configured();
    const QString chosen = pick(qEnvironmentVariable("LC_ALL"), formats.value(part), qEnvironmentVariable(part.toLatin1().constData()),
                                formats.value(QStringLiteral("LANG")), qEnvironmentVariable("LANG"));
    return chosen.isEmpty() ? QLocale::system().name() : chosen;
}

inline QLocale locale(const QString &part)
{
    return QLocale(category(part));
}

// Dates, times and the first day of the week.
inline QLocale time()
{
    return locale(QStringLiteral("LC_TIME"));
}

// Decimal point and thousands separator.
inline QLocale numeric()
{
    return locale(QStringLiteral("LC_NUMERIC"));
}

// Sorting (LC_COLLATE): a QCollator built on this puts names in the order
// of the language chosen for it, where a plain QCollator follows LANG.
inline QLocale collation()
{
    return locale(QStringLiteral("LC_COLLATE"));
}

inline QLocale::MeasurementSystem systemFor(const QString &locale)
{
    const QString bare = name(locale);
    return bare.isEmpty() || bare == QLatin1String("C") ? QLocale::MetricSystem : QLocale(bare).measurementSystem();
}

// Temperatures in Fahrenheit: the US measurement system only. The UK's
// imperial system keeps Celsius, as UK forecasts do.
inline bool fahrenheit()
{
    return systemFor(category(QStringLiteral("LC_MEASUREMENT"))) == QLocale::ImperialUSSystem;
}

// Letter, as KDE's region module and glibc's LC_PAPER have it: the US
// measurement system and the Americas that print on it though metric.
inline bool letterPaper()
{
    static const QStringList letter = {QStringLiteral("en_CA"), QStringLiteral("en_PH"), QStringLiteral("es_BO"), QStringLiteral("es_CL"),
                                       QStringLiteral("es_CO"), QStringLiteral("es_CR"), QStringLiteral("es_GT"), QStringLiteral("es_MX"),
                                       QStringLiteral("es_NI"), QStringLiteral("es_PA"), QStringLiteral("es_PR"), QStringLiteral("es_SV"),
                                       QStringLiteral("es_VE"), QStringLiteral("fil_PH"), QStringLiteral("fr_CA"), QStringLiteral("ik_CA"),
                                       QStringLiteral("iu_CA"), QStringLiteral("miq_NI"), QStringLiteral("nhn_MX"), QStringLiteral("shs_CA"),
                                       QStringLiteral("tl_PH")};
    const QString paper = category(QStringLiteral("LC_PAPER"));
    return letter.contains(paper) || systemFor(paper) == QLocale::ImperialUSSystem;
}

// Puts what Settings chose into this process's environment, so the
// programs it starts from now on get them, as they would after signing out
// and back in, and so glibc follows them at its next setlocale(). Nothing
// changes where LC_ALL is set, as it outranks every part.
inline void applyToEnvironment()
{
    if (!qEnvironmentVariableIsEmpty("LC_ALL")) {
        return;
    }
    const QHash<QString, QString> formats = configured();
    for (auto it = formats.cbegin(); it != formats.cend(); ++it) {
        const bool known = it.key() == QLatin1String("LANG") || (it.key().startsWith(QLatin1String("LC_")) && it.key() != QLatin1String("LC_ALL"));
        if (known && !it.value().isEmpty() && qEnvironmentVariable(it.key().toLatin1().constData()) != it.value()) {
            qputenv(it.key().toLatin1().constData(), it.value().toUtf8());
        }
    }
}

}
