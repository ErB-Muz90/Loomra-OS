#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// The language a piece of text is in, so Read aloud asks Speech Dispatcher
// for it and the voice picked for that language reads it. Common words and
// the script, nothing more: enough for a paragraph, with hints for the bits
// too short to tell. The same tables and rules are in wildos-branding's
// read-aloud (Write, Tables, Slides and Win+Ctrl+U); change both together.
namespace LangDetect
{
struct Locale {
    QString language; // it
    QString country; // IT, or empty
};

// it from it_IT.UTF-8, it-IT or it; an empty language for C or junk.
Locale parseLocale(const QString &value);
// The language the PC is in, from LANGUAGE, LC_ALL, LC_MESSAGES or LANG.
Locale uiLocale();

// A code like it, pt or zh. hints, best first (the piece before, the
// document's language, the UI's), decide text too short or too even to
// tell, if they are written in its script; English when nothing fits.
QString detect(const QString &text, const QStringList &hints = {});

// What to ask Speech Dispatcher for: the language with the country of the
// first preferred locale in it, so American or British English and
// Brazilian or European Portuguese read as the person expects.
QString speechLanguage(const QString &language, const QString &text, const QList<Locale> &preferred);
}
