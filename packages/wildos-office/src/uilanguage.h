#pragma once

// LibreOffice picks its menu language from LC_ALL, LC_MESSAGES or LANG and
// never reads LANGUAGE, which is the only thing the display language in
// Settings > Time and language sets. LANG is the regional format, so with a
// Portuguese display language and a UK format Write opened in English even
// with the Portuguese language pack installed. This hands LibreOffice the
// display language as LC_MESSAGES.
//
// Only a locale glibc has generated is used: soffice calls
// setlocale(LC_ALL, ""), which fails as a whole on one unknown category and
// leaves it in the C locale, where file names with accents break.

#include <QLocale>
#include <QString>
#include <QStringList>

#include <cstdlib>
#include <locale.h>

namespace UiLanguage
{

// "pt_BR.UTF-8" and "pt_BR" are the same language.
inline QString bare(const char *value)
{
    return QString::fromLocal8Bit(value ? value : "").section(QLatin1Char('.'), 0, 0).section(QLatin1Char('@'), 0, 0);
}

inline bool generated(const QString &name)
{
    locale_t locale = newlocale(LC_MESSAGES_MASK, name.toLocal8Bit().constData(), static_cast<locale_t>(nullptr));
    if (!locale) {
        return false;
    }
    freelocale(locale);
    return true;
}

inline void follow()
{
    const char *all = std::getenv("LC_ALL");
    if (all && *all) {
        return;
    }
    QString wanted;
    const QStringList list = QString::fromLocal8Bit(std::getenv("LANGUAGE")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &entry : list) {
        if (entry.contains(QLatin1Char('@'))) {
            return;
        }
        const QString code = entry.section(QLatin1Char('.'), 0, 0);
        if (!code.isEmpty() && code != QLatin1String("C") && code != QLatin1String("POSIX")) {
            wanted = code;
            break;
        }
    }
    if (wanted.isEmpty()) {
        return;
    }

    const char *messages = std::getenv("LC_MESSAGES");
    const QString current = bare(messages && *messages ? messages : std::getenv("LANG"));
    const bool territory = wanted.contains(QLatin1Char('_'));
    if (current == wanted || (!territory && current.section(QLatin1Char('_'), 0, 0) == wanted)) {
        return;
    }

    // A language without a territory, as fr or uk, takes its home one:
    // pt is Portugal's Portuguese, which Qt alone would make Brazil's.
    QStringList candidates;
    if (territory) {
        candidates << wanted;
    } else {
        candidates << wanted + QLatin1Char('_') + wanted.toUpper() << QLocale(wanted).name();
    }
    for (const QString &candidate : std::as_const(candidates)) {
        const QString name = candidate + QStringLiteral(".UTF-8");
        if (generated(name)) {
            setenv("LC_MESSAGES", name.toLocal8Bit().constData(), 1);
            return;
        }
    }
}

}
