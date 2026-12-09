#include "keyboardname.h"

#include <KConfig>
#include <KConfigGroup>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QFile>
#include <QXmlStreamReader>

namespace
{
const QString service = QStringLiteral("org.kde.keyboard");
const QString path = QStringLiteral("/Layouts");
const QString interface = QStringLiteral("org.kde.KeyboardLayouts");

QDBusMessage ask(const QString &method)
{
    return QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(service, path, interface, method), QDBus::Block, 500);
}

// What xkeyboard-config says a layout is for: the languages it types
// (ISO 639, three letters) and the countries it is used in.
const QString rules = QStringLiteral("/usr/share/X11/xkb/rules/evdev.xml");
}

KeyboardName::KeyboardName(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(service, path, interface, QStringLiteral("layoutChanged"), this, SLOT(update()));
    bus.connect(service, path, interface, QStringLiteral("layoutListChanged"), this, SLOT(update()));
    update();
}

// Read once, the first time a plain layout needs its short name. A variant
// keeps the layout's language and country unless it names its own, as
// Canada's English one does.
KeyboardName::Xkb KeyboardName::xkb(const QString &layout, const QString &variant)
{
    if (!m_xkbRead) {
        m_xkbRead = true;
        QFile file(rules);
        if (file.open(QIODevice::ReadOnly)) {
            QXmlStreamReader xml(&file);
            QStringList stack;
            QString layoutName, variantName;
            QStringList layoutLanguages, layoutCountries, variantLanguages, variantCountries;
            bool inVariant = false;
            const auto entry = [](const QStringList &languages, const QStringList &countries) {
                Xkb item;
                item.language = languages.isEmpty() ? QString() : languages.constFirst().toUpper();
                // Windows writes Spanish as ESP rather than ISO's SPA.
                if (item.language == QLatin1String("SPA")) {
                    item.language = QStringLiteral("ESP");
                }
                // One country only: a layout used across many (Arabic,
                // Latin American Spanish) has no second line, as Windows.
                if (countries.size() == 1) {
                    // Windows writes the United Kingdom as UK.
                    item.country = countries.constFirst() == QLatin1String("GB") ? QStringLiteral("UK") : countries.constFirst().toUpper();
                }
                return item;
            };
            while (!xml.atEnd()) {
                xml.readNext();
                if (xml.isStartElement()) {
                    const QString tag = xml.name().toString();
                    const QString parent = stack.isEmpty() ? QString() : stack.constLast();
                    if (tag == QLatin1String("variant")) {
                        inVariant = true;
                        variantName.clear();
                        variantLanguages.clear();
                        variantCountries.clear();
                    } else if (tag == QLatin1String("layout")) {
                        inVariant = false;
                    } else if (tag == QLatin1String("configItem") && !inVariant) {
                        layoutLanguages.clear();
                        layoutCountries.clear();
                    } else if (tag == QLatin1String("name") && parent == QLatin1String("configItem")) {
                        (inVariant ? variantName : layoutName) = xml.readElementText().trimmed();
                        continue;
                    } else if (tag == QLatin1String("iso639Id")) {
                        (inVariant ? variantLanguages : layoutLanguages) << xml.readElementText().trimmed();
                        continue;
                    } else if (tag == QLatin1String("iso3166Id")) {
                        (inVariant ? variantCountries : layoutCountries) << xml.readElementText().trimmed();
                        continue;
                    }
                    stack << tag;
                } else if (xml.isEndElement()) {
                    if (!stack.isEmpty()) {
                        stack.removeLast();
                    }
                    const QString tag = xml.name().toString();
                    if (tag == QLatin1String("configItem")) {
                        if (inVariant) {
                            m_xkb.insert(layoutName + QLatin1Char('(') + variantName + QLatin1Char(')'),
                                         entry(variantLanguages.isEmpty() ? layoutLanguages : variantLanguages,
                                               variantCountries.isEmpty() ? layoutCountries : variantCountries));
                        } else {
                            m_xkb.insert(layoutName, entry(layoutLanguages, layoutCountries));
                        }
                    } else if (tag == QLatin1String("variant")) {
                        inVariant = false;
                    }
                }
            }
        }
    }
    if (!variant.isEmpty()) {
        const auto found = m_xkb.constFind(layout + QLatin1Char('(') + variant + QLatin1Char(')'));
        if (found != m_xkb.cend()) {
            return found.value();
        }
    }
    return m_xkb.value(layout);
}

void KeyboardName::update()
{
    const QDBusMessage reply = ask(QStringLiteral("getLayout"));
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return;
    }
    const uint index = reply.arguments().constFirst().toUInt();
    // Read afresh each time: Settings changes the list while this runs.
    const KConfig kxkbrc(QStringLiteral("kxkbrc"), KConfig::NoGlobals);
    const KConfigGroup group = kxkbrc.group(QStringLiteral("Layout"));
    const QStringList methods = group.readEntry("WildOSInputMethods", QString()).split(QLatin1Char(','));
    const QStringList variants = group.readEntry("VariantList", QString()).split(QLatin1Char(','));
    struct Method {
        const char *name;
        const char *language;
        const char *country;
    };
    // The same names as Settings' Typing methods page (keyboard.cpp), and
    // the language and country the method types for.
    static const QHash<QString, Method> known = {
        {QStringLiteral("telex"), {QT_TR_NOOP("Vietnamese (Telex)"), "VIE", "VN"}},
        {QStringLiteral("vni"), {QT_TR_NOOP("Vietnamese (VNI)"), "VIE", "VN"}},
        {QStringLiteral("pinyin"), {QT_TR_NOOP("Chinese (Simplified, Pinyin)"), "ZHO", "CN"}},
        {QStringLiteral("zhuyin"), {QT_TR_NOOP("Chinese (Traditional, Zhuyin)"), "ZHO", "TW"}},
        {QStringLiteral("japanese"), {QT_TR_NOOP("Japanese"), "JPN", "JP"}},
        {QStringLiteral("korean"), {QT_TR_NOOP("Korean"), "KOR", "KR"}},
        {QStringLiteral("bangla-avro"), {QT_TR_NOOP("Bangla (Avro Phonetic)"), "BEN", "BD"}},
        {QStringLiteral("hindi"), {QT_TR_NOOP("Hindi (phonetic)"), "HIN", "IN"}},
        {QStringLiteral("marathi"), {QT_TR_NOOP("Marathi (phonetic)"), "MAR", "IN"}},
        {QStringLiteral("tamil"), {QT_TR_NOOP("Tamil (phonetic)"), "TAM", "IN"}},
        {QStringLiteral("telugu"), {QT_TR_NOOP("Telugu (phonetic)"), "TEL", "IN"}},
    };

    // getLayoutsList gives (short name, display name, long name) for each:
    // the short name is the xkb layout (gb, us), the display name only what
    // Settings or the keyboard module wrote as a label.
    QStringList xkbLayouts, longNames;
    const QDBusMessage list = ask(QStringLiteral("getLayoutsList"));
    if (list.type() == QDBusMessage::ReplyMessage && !list.arguments().isEmpty()) {
        const QDBusArgument items = list.arguments().constFirst().value<QDBusArgument>();
        items.beginArray();
        while (!items.atEnd()) {
            QString layout, displayName, longName;
            items.beginStructure();
            items >> layout >> displayName >> longName;
            items.endStructure();
            xkbLayouts << layout;
            longNames << longName;
        }
        items.endArray();
    }
    // The short names are only drawn with more than one keyboard, so the
    // layout list is not read at all for the many people who have one.
    const bool several = xkbLayouts.size() > 1;
    QVariantList layouts;
    for (int i = 0; i < xkbLayouts.size(); ++i) {
        QVariantMap entry;
        const auto method = known.constFind(methods.value(i).trimmed());
        if (method != known.cend()) {
            entry.insert(QStringLiteral("name"), tr(method->name));
            entry.insert(QStringLiteral("language"), QString::fromLatin1(method->language));
            entry.insert(QStringLiteral("country"), QString::fromLatin1(method->country));
        } else {
            const Xkb info = several ? xkb(xkbLayouts.at(i), variants.value(i).trimmed()) : Xkb();
            entry.insert(QStringLiteral("name"), longNames.at(i));
            entry.insert(QStringLiteral("language"), info.language.isEmpty() ? xkbLayouts.at(i).left(3).toUpper() : info.language);
            entry.insert(QStringLiteral("country"), info.country);
        }
        layouts << entry;
    }
    if (layouts != m_layouts) {
        m_layouts = layouts;
        Q_EMIT layoutsChanged();
    }
    const int current = index < uint(layouts.size()) ? int(index) : -1;
    if (current != m_current) {
        m_current = current;
        Q_EMIT currentChanged();
    }
    const QString name = current >= 0 ? layouts.at(current).toMap().value(QStringLiteral("name")).toString() : QString();
    if (name != m_name) {
        m_name = name;
        Q_EMIT nameChanged();
    }
}

void KeyboardName::choose(int index)
{
    if (index < 0 || index >= m_layouts.size()) {
        return;
    }
    QDBusMessage call = QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("setLayout"));
    call << uint(index);
    // KWin's layoutChanged brings the new one back here.
    QDBusConnection::sessionBus().asyncCall(call);
}
