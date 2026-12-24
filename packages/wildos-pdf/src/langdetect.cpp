#include "langdetect.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace
{
struct Words {
    const char *language;
    const char *words;
};

// The commonest words of each language. Words two languages share count
// for both, so the words only one of them uses decide.
const Words latinWords[] = {
    {"en",
     "the and of to in is that it for was on are with as be this by not or have from at but they you "
     "which his her an were has their will would there been we can all if what so about my your our "
     "very"},
    {"it",
     "il di che la per un una non sono del della è ed gli le dei nel nella anche come più questo "
     "questa alla delle ma si lo da ci essere ha hanno era molto quando perché sul degli e i grazie "
     "vostra vostro nostra nostro mio mia questi quella quello ancora sempre poi dove"},
    {"es",
     "el la de que y en los las del se por un una es para con no su al lo como más pero sus le ya este "
     "está muy también fue hay entre cuando todo esta ser son desde porque mi tu esto eso hasta donde "
     "gracias"},
    {"fr",
     "le la les de des et est un une du que qui dans pour pas en sur au aux ce cette il elle sont avec "
     "ne nous vous plus mais être ont fait été tout comme ou leur je tu mon ma son sa votre notre très"},
    {"pt",
     "o a os as de do da dos das que e é em um uma para com não no na nos por se mais como ao mas foi "
     "são também está você seu sua ele ela isso pelo pela quando muito meu minha obrigado isto até "
     "onde"},
    {"de",
     "der die das und ist nicht ein eine zu den mit von sich auf für im dem des auch es ich sie wir "
     "wird werden oder aber bei sind war hat nach wie noch nur dieser diese dieses sehr mein dein kein"},
    {"nl",
     "de het een en van is dat niet op te zijn met voor in die er aan ook als bij maar om dan zo nog "
     "wordt worden door hij we wat heeft deze naar dit heel mijn je ik zij hun niets wel geen u"},
    {"vi",
     "của và là có không được những các trong này cho một người với đã để khi từ cũng như đến tôi "
     "chúng ra về sẽ thì làm nhiều"},
    {"ca",
     "el la els les de del i que en un una per amb no és es al als són com però més aquest aquesta va "
     "ha dels seu seva també fins quan"},
    {"cs",
     "a je se na v že to s z do o jsem jako ale by jeho jak pro které který není nebo jsou být také už "
     "tak co jen při bylo jsme"},
    {"sk",
     "a je sa na v že to s z do o som ako ale by jeho pre ktoré ktorý nie alebo sú byť tiež už tak čo "
     "len pri bolo sme aj"},
    {"pl",
     "i w na z że się nie to do jest jak o po co ale tak od za jego przez jako tylko dla są był może "
     "już tym które który oraz"},
    {"da",
     "og i at en det er til på de som med for af ikke den har et jeg men var kan om også fra skal vil "
     "ved efter hvor nu være vi hun meget hvad nogle blev"},
    {"nb",
     "og i at en det er til på de som med for av ikke den har et jeg men var kan om også fra skal vil "
     "ved etter hvor nå være vi hun mye hva noen ble"},
    {"sv",
     "och i att en det är som på för med av den till inte har de ett jag om men var kan också från ska "
     "vid efter hur nu vara eller vi hon mycket vad några blev"},
    {"fi",
     "ja on ei se että oli hän mutta kun niin kuin tai myös jos ovat sen hänen joka mitä vain ole olla "
     "nyt sitä tämä ne siitä"},
    {"et",
     "ja on ei see et oli ta aga kui nii või ka mis kes ole olla nüüd seda selle need ning siis veel "
     "üle oma"},
    {"hu",
     "a az és hogy nem egy is van meg de ez csak ki volt már mint el azt még vagy kell után most "
     "minden nagyon pedig"},
    {"ro",
     "și de în la cu nu că o un pe a din care este pentru se mai sunt ca dar sau fost acest această "
     "lui ei au fi"},
    {"tr",
     "ve bir bu da de için ile çok ne o gibi daha ama en var olan değil ben sonra kadar mi her şey "
     "olarak ise"},
    {"hr",
     "i je u da se na za su od s ne koji kao to ali iz sam što ili bi bio će biti sa smo kako pa jer "
     "još samo također dio vrijeme mjesto ovdje gdje poslije uvijek"},
    {"sr",
     "i je u da se na za su od sa ne koji kao to ali iz sam ili bi bio će biti smo kako pa jer još "
     "samo šta takođe deo vreme mesto ovde gde posle uvek"},
    {"sl",
     "in je v da se na za so od s ne ki kot to ali iz sem kaj bi bil bo biti tudi pa ker še samo smo "
     "zelo"},
    {"lt",
     "ir yra kad tai į iš su ne o bet kaip jo buvo per jau taip apie arba tik dar kai mes jie ji savo"},
    {"lv",
     "un ir ka uz no ar par kas tas bet ne arī vai tā to bija kā viņš viņa es mēs jau tikai pēc kad šo"},
    {"id",
     "yang dan di ini itu dengan untuk tidak dari dalam akan pada juga saya ke karena bisa ada sudah "
     "kami adalah oleh tetapi kita bahwa seperti"},
    {"ms",
     "yang dan di ini itu dengan untuk tidak dari dalam akan pada juga saya ke kerana boleh ada sudah "
     "kami adalah oleh tetapi kita bahawa seperti ialah daripada"},
    {"fil",
     "ang ng mga sa na at ay si ni hindi ito para kung may ko mo siya niya ako kami tayo nila lang po"},
};

const Words cyrillicWords[] = {
    {"ru",
     "и в не на что я с он как а то это по но все она так его к из у же вы за бы от о мы был было для"},
    {"bg",
     "и в не на че да се с за е от по са като но той тя това ще до бе ли или към след още"},
    {"uk",
     "і в не на що я з він як а та це по але все вона так його до із у же ви за би від ми був для"},
    {"sr",
     "и у да се на за су од са не који као то али из сам што или би био ће бити смо како па јер још "
     "само"},
};

const Words devanagariWords[] = {
    {"hi",
     "है और के में की हैं से का को नहीं यह एक पर भी था कि लिए तो हो ने"},
    {"mr",
     "आहे आणि च्या मध्ये हे ते नाही होते या व आहेत की तर पण ही एक केले त्या"},
};
const Words letters[] = {
    {"es", "ñ¿¡"},
    {"pt", "ãõ"},
    {"fr", "œûùêë"},
    {"it", "ìò"},
    {"de", "ß"},
    {"pl", "łąęśźżńć"},
    {"cs", "řěů"},
    {"sk", "ľĺŕôä"},
    {"hu", "őű"},
    {"ro", "șțşţâă"},
    {"tr", "ığş"},
    {"lv", "āēīūģķļņ"},
    {"lt", "ėįųū"},
    {"et", "õ"},
    {"da", "æø"},
    {"nb", "æø"},
    {"hr", "đ"},
    {"ca", "·ŀ"},
    {"ru", "ыэё"},
    {"uk", "іїєґ"},
    {"bg", "ъ"},
    {"sr", "ђћџљњј"},
};

// Words that tell Portugal's Portuguese from Brazil's.
const char ptPortugal[] = "autocarro casa-de-banho comboio contacto ecrã equipa facto ficheiro ficheiros pequeno-almoço registo telemóvel utilizador utilizadores";
const char ptBrazil[] = "arquivo arquivos banheiro café-da-manhã celular contato equipe registro tela trem usuário usuários você vocês ônibus";

enum class Script { None, Latin, Greek, Cyrillic, Hebrew, Arabic, Devanagari, Bengali, Tamil, Telugu, Thai, Hangul, Kana, Han };

struct Range {
    char32_t from, to;
    Script script;
};

const Range ranges[] = {
    {0x41, 0x24F, Script::Latin}, {0x1E00, 0x1EFF, Script::Latin},
    {0x370, 0x3FF, Script::Greek}, {0x1F00, 0x1FFF, Script::Greek},
    {0x400, 0x52F, Script::Cyrillic},
    {0x590, 0x5FF, Script::Hebrew},
    {0x600, 0x6FF, Script::Arabic}, {0x750, 0x77F, Script::Arabic}, {0xFB50, 0xFDFF, Script::Arabic}, {0xFE70, 0xFEFF, Script::Arabic},
    {0x900, 0x97F, Script::Devanagari},
    {0x980, 0x9FF, Script::Bengali},
    {0xB80, 0xBFF, Script::Tamil},
    {0xC00, 0xC7F, Script::Telugu},
    {0xE00, 0xE7F, Script::Thai},
    {0x1100, 0x11FF, Script::Hangul}, {0x3130, 0x318F, Script::Hangul}, {0xAC00, 0xD7AF, Script::Hangul},
    {0x3040, 0x30FF, Script::Kana}, {0x31F0, 0x31FF, Script::Kana}, {0xFF66, 0xFF9F, Script::Kana},
    {0x3400, 0x4DBF, Script::Han}, {0x4E00, 0x9FFF, Script::Han}, {0xF900, 0xFAFF, Script::Han}, {0x20000, 0x2FFFF, Script::Han},
};

// Scripts only one language here writes in.
QString onlyLanguage(Script script)
{
    switch (script) {
    case Script::Greek: return QStringLiteral("el");
    case Script::Hebrew: return QStringLiteral("he");
    case Script::Arabic: return QStringLiteral("ar");
    case Script::Bengali: return QStringLiteral("bn");
    case Script::Tamil: return QStringLiteral("ta");
    case Script::Telugu: return QStringLiteral("te");
    case Script::Thai: return QStringLiteral("th");
    case Script::Hangul: return QStringLiteral("ko");
    case Script::Kana: return QStringLiteral("ja");
    case Script::Han: return QStringLiteral("zh");
    default: return {};
    }
}

Script scriptOf(char32_t c)
{
    for (const Range &r : ranges) {
        if (c >= r.from && c <= r.to) {
            return r.script;
        }
    }
    return Script::None;
}

struct Table {
    Script script;
    // In the order the tables list them, which breaks ties as read-aloud does.
    QList<QString> languages;
    QHash<QString, QSet<QString>> words;
};

QSet<QString> splitWords(const char *words)
{
    QSet<QString> out;
    for (const QString &w : QString::fromUtf8(words).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        out.insert(w);
    }
    return out;
}

template<size_t N>
Table makeTable(Script script, const Words (&words)[N])
{
    Table t{script, {}, {}};
    for (const Words &w : words) {
        const QString language = QString::fromLatin1(w.language);
        t.languages.append(language);
        t.words.insert(language, splitWords(w.words));
    }
    return t;
}

const QList<Table> &tables()
{
    static const QList<Table> all = {
        makeTable(Script::Latin, latinWords),
        makeTable(Script::Cyrillic, cyrillicWords),
        makeTable(Script::Devanagari, devanagariWords),
    };
    return all;
}

Script scriptOfLanguage(const QString &language)
{
    for (const Table &t : tables()) {
        if (t.words.contains(language)) {
            return t.script;
        }
    }
    if (language == QLatin1String("ja")) {
        return Script::Han;
    }
    for (const Range &r : ranges) {
        if (onlyLanguage(r.script) == language) {
            return r.script;
        }
    }
    return Script::None;
}

bool isLetterOrMark(char32_t c)
{
    return QChar::isLetter(c) || QChar::isMark(c);
}

// Letters and the marks on them: Hindi's vowel signs are marks, and a word
// split at them is no word at all.
QStringList wordsOf(const QString &text, bool hyphens = false)
{
    QStringList out;
    QString word;
    auto flush = [&]() {
        while (hyphens && word.endsWith(QLatin1Char('-'))) {
            word.chop(1);
        }
        if (!word.isEmpty()) {
            out.append(word);
        }
        word.clear();
    };
    for (char32_t c : text.toUcs4()) {
        if (isLetterOrMark(c) || (hyphens && c == U'-' && !word.isEmpty())) {
            word.append(QString::fromUcs4(&c, 1));
        } else {
            flush();
        }
    }
    flush();
    return out;
}

// The tone-marked vowels of Latin Extended Additional and the horned o and
// u: no other language here writes them.
bool vietnamese(char32_t c)
{
    return (c >= 0x1EA0 && c <= 0x1EF9) || c == 0x1A0 || c == 0x1A1 || c == 0x1AF || c == 0x1B0;
}

QString firstIn(const QStringList &hints, Script script, const QString &otherwise)
{
    for (const QString &h : hints) {
        if (scriptOfLanguage(h) == script) {
            return h;
        }
    }
    return otherwise;
}
}

namespace LangDetect
{
Locale parseLocale(const QString &value)
{
    static const QRegularExpression re(QStringLiteral("^([A-Za-z]{2,3})(?:[_-]([A-Za-z]{2}|\\d{3}))?(?=$|[._@:-])"));
    const QRegularExpressionMatch m = re.match(value);
    if (!m.hasMatch()) {
        return {};
    }
    const QString language = m.captured(1).toLower();
    if (language == QLatin1String("zxx") || language == QLatin1String("und") || language == QLatin1String("mul")) {
        return {};
    }
    return {language, m.captured(2).toUpper()};
}

Locale uiLocale()
{
    for (const char *name : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) {
        for (const QString &value : QString::fromLocal8Bit(qgetenv(name)).split(QLatin1Char(':'))) {
            const Locale l = parseLocale(value);
            if (!l.language.isEmpty()) {
                return l;
            }
        }
    }
    return {};
}

QString detect(const QString &input, const QStringList &givenHints)
{
    const QString text = input.normalized(QString::NormalizationForm_C).toLower();
    const QList<uint> chars = text.toUcs4();
    QHash<Script, int> counts;
    for (char32_t c : chars) {
        if (!QChar::isLetter(c)) {
            continue;
        }
        const Script s = scriptOf(c);
        if (s == Script::None) {
            continue;
        }
        // One Chinese or Japanese character carries about a word.
        counts[s] += (s == Script::Han || s == Script::Kana || s == Script::Hangul) ? 2 : 1;
    }
    QStringList hints;
    for (const QString &h : givenHints) {
        if (!h.isEmpty()) {
            hints.append(h);
        }
    }
    if (counts.isEmpty()) {
        return hints.isEmpty() ? QStringLiteral("en") : hints.first();
    }
    Script script = Script::None;
    int most = -1;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        if (it.value() > most || (it.value() == most && it.key() < script)) {
            most = it.value();
            script = it.key();
        }
    }
    if (script == Script::Han || script == Script::Kana) {
        if (counts.value(Script::Kana) >= 2) {
            return QStringLiteral("ja");
        }
        // Japanese headings are often all kanji.
        return !hints.isEmpty() && hints.first() == QLatin1String("ja") ? QStringLiteral("ja") : QStringLiteral("zh");
    }
    const QString only = onlyLanguage(script);
    if (!only.isEmpty()) {
        return only;
    }

    const Table *table = nullptr;
    for (const Table &t : tables()) {
        if (t.script == script) {
            table = &t;
        }
    }
    QHash<QString, double> scores;
    for (const QString &l : table->languages) {
        scores.insert(l, 0);
    }
    for (const QString &word : wordsOf(text)) {
        for (const QString &l : table->languages) {
            if (table->words.value(l).contains(word)) {
                scores[l] += 1;
            }
        }
    }
    for (const Words &w : letters) {
        const QString l = QString::fromLatin1(w.language);
        if (!scores.contains(l)) {
            continue;
        }
        const QList<uint> marks = QString::fromUtf8(w.words).toUcs4();
        scores[l] += 0.5 * std::count_if(chars.cbegin(), chars.cend(), [&](char32_t c) {
            return marks.contains(c);
        });
    }
    if (script == Script::Latin) {
        scores[QStringLiteral("vi")] += std::count_if(chars.cbegin(), chars.cend(), vietnamese);
    }
    QStringList ranked = table->languages;
    std::sort(ranked.begin(), ranked.end(), [&](const QString &a, const QString &b) {
        return scores.value(a) != scores.value(b) ? scores.value(a) > scores.value(b) : a < b;
    });
    const double best = scores.value(ranked.at(0));
    const double second = scores.value(ranked.at(1));
    if (best >= 2 && best >= 1.5 * second) {
        return ranked.at(0);
    }
    if (best > 0) {
        for (const QString &h : hints) {
            if (scores.contains(h) && scores.value(h) >= best * 2 / 3) {
                return h;
            }
        }
        // A few words only one language uses, as in "The end" in an
        // Italian book, are still that language.
        if (best > second) {
            return ranked.at(0);
        }
    }
    const QString fallback = script == Script::Latin ? QStringLiteral("en") : script == Script::Cyrillic ? QStringLiteral("ru") : QStringLiteral("hi");
    return firstIn(hints, script, best > 0 ? ranked.at(0) : fallback);
}

QString speechLanguage(const QString &language, const QString &text, const QList<Locale> &preferred)
{
    QString country;
    for (const Locale &l : preferred) {
        if (l.language == language && !l.country.isEmpty()) {
            country = l.country;
            break;
        }
    }
    if (language == QLatin1String("pt")) {
        static const QSet<QString> portugal = splitWords(ptPortugal);
        static const QSet<QString> brazil = splitWords(ptBrazil);
        int pt = 0;
        int br = 0;
        QSet<QString> seen;
        for (const QString &w : wordsOf(text.normalized(QString::NormalizationForm_C).toLower(), true)) {
            if (seen.contains(w)) {
                continue;
            }
            seen.insert(w);
            pt += portugal.contains(w);
            br += brazil.contains(w);
        }
        if (pt != br) {
            country = pt > br ? QStringLiteral("PT") : QStringLiteral("BR");
        }
        // eSpeak's and Loomra OS's plain pt is Portugal's.
        return country == QLatin1String("PT") ? QStringLiteral("pt") : QStringLiteral("pt-BR");
    }
    if (language == QLatin1String("en")) {
        return country == QLatin1String("US") ? QStringLiteral("en-US") : QStringLiteral("en-GB");
    }
    // eSpeak has no Filipino voice; English is the fallback everywhere else.
    if (language == QLatin1String("fil")) {
        return QStringLiteral("en-GB");
    }
    return language;
}
}
