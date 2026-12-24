#include "fonts.h"

#include <QCollator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>

namespace
{
QString userFontDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/fonts");
}

// ~/.fonts is the older place for one account's fonts and fontconfig
// still reads it, so fonts there count as the user's too.
bool isUserFile(const QString &path)
{
    const QString legacy = QDir::homePath() + QStringLiteral("/.fonts/");
    return path.startsWith(userFontDir() + QLatin1Char('/')) || path.startsWith(legacy);
}

const QStringList fontSuffixes = {QStringLiteral("ttf"), QStringLiteral("otf"), QStringLiteral("ttc"), QStringLiteral("otc")};

// fontconfig's names for the languages a text face should cover: English,
// which every Loomra OS screen has some of, and the language Loomra OS is in
// ("pt-br" and "pt"), so a Japanese desktop can pick a Japanese font.
QStringList wantedLanguages()
{
    QStringList wanted{QStringLiteral("en")};
    const QStringList ui = QLocale().uiLanguages();
    if (!ui.isEmpty()) {
        const QString name = ui.constFirst().toLower().replace(QLatin1Char('_'), QLatin1Char('-'));
        wanted << name << name.section(QLatin1Char('-'), 0, 0);
    }
    wanted.removeDuplicates();
    return wanted;
}

// Faces that cover the letters but are not for reading menus in: symbol
// and dingbat sets (Standard Symbols PS, D050000L) and fixed-width faces
// that do not say so in their spacing (Noto Sans Mono's variable font).
bool unsuitableName(const QString &family)
{
    static const QRegularExpression pattern(QStringLiteral("\\b(mono|symbols?|dingbats?|emoji|icons?)\\b|^D050000L$"),
                                            QRegularExpression::CaseInsensitiveOption);
    return pattern.match(family).hasMatch();
}

// The family fontconfig reads from a file, or nothing when it is not a
// font it can use.
QString scanFamily(const QString &path)
{
    QProcess process;
    process.start(QStringLiteral("fc-scan"), {QStringLiteral("--format"), QStringLiteral("%{family[0]}\\n"), path});
    if (!process.waitForFinished(10000)) {
        process.kill();
        return {};
    }
    return QString::fromUtf8(process.readAllStandardOutput()).section(QLatin1Char('\n'), 0, 0).trimmed();
}
}

Fonts::Fonts(QObject *parent)
    : QObject(parent)
{
    reload();
}

void Fonts::setBusy(bool busy)
{
    if (m_busy != busy) {
        m_busy = busy;
        Q_EMIT busyChanged();
    }
}

void Fonts::reload()
{
    // Six lines a font, so a family name with any punctuation in it
    // cannot be mistaken for a separator. Spacing is missing for a
    // proportional font and colour for an old one, hence the defaults.
    auto process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process] {
        const QStringList lines = QString::fromUtf8(process->readAllStandardOutput()).split(QLatin1Char('\n'));
        process->deleteLater();

        struct Family {
            QSet<QString> styles;
            QStringList files;
            bool system = false;
            bool text = false;
        };
        const QStringList languages = wantedLanguages();
        QMap<QString, Family> byName;
        for (qsizetype i = 0; i + 5 < lines.size(); i += 6) {
            const QString file = lines.at(i);
            const QString name = lines.at(i + 1).trimmed();
            // Names starting with a dot are fontconfig's way of hiding a
            // font from lists like this one.
            if (name.isEmpty() || name.startsWith(QLatin1Char('.'))) {
                continue;
            }
            Family &family = byName[name];
            family.styles.insert(lines.at(i + 2).trimmed());
            if (isUserFile(file)) {
                if (!family.files.contains(file)) {
                    family.files << file;
                }
            } else {
                family.system = true;
            }
            // 0 is proportional; 90 dual width, 100 mono, 110 char cell.
            const bool proportional = lines.at(i + 3).trimmed().toInt() < 90;
            const bool colour = lines.at(i + 4).trimmed() == QLatin1String("True");
            const QStringList covered = lines.at(i + 5).trimmed().split(QLatin1Char('|'));
            const bool readable = std::any_of(languages.cbegin(), languages.cend(), [&covered](const QString &l) {
                return covered.contains(l);
            });
            if (proportional && !colour && readable && !unsuitableName(name)) {
                family.text = true;
            }
        }

        QVariantList list;
        QStringList text;
        m_userFiles.clear();
        for (auto it = byName.cbegin(); it != byName.cend(); ++it) {
            // A family with any file from the system stays: removing only
            // your copy would leave it installed anyway.
            const bool removable = !it->system && !it->files.isEmpty();
            if (removable) {
                m_userFiles.insert(it.key(), it->files);
            }
            list << QVariantMap{
                {QStringLiteral("family"), it.key()},
                {QStringLiteral("styles"), int(it->styles.size())},
                {QStringLiteral("removable"), removable},
            };
            if (it->text) {
                text << it.key();
            }
        }
        QCollator collator;
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        collator.setNumericMode(true);
        std::sort(list.begin(), list.end(), [&collator](const QVariant &a, const QVariant &b) {
            return collator.compare(a.toMap().value(QStringLiteral("family")).toString(), b.toMap().value(QStringLiteral("family")).toString()) < 0;
        });
        std::sort(text.begin(), text.end(), [&collator](const QString &a, const QString &b) {
            return collator.compare(a, b) < 0;
        });
        m_families = list;
        m_uiFamilies = text;
        Q_EMIT changed();
    });
    process->start(QStringLiteral("fc-list"),
                   {QStringLiteral("--format"), QStringLiteral("%{file}\\n%{family[0]}\\n%{style[0]}\\n%{spacing:-0}\\n%{color:-False}\\n%{lang}\\n")});
}

void Fonts::refreshCache(const QString &title, const QString &message, bool failed)
{
    setBusy(true);
    auto process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process, title, message, failed] {
        process->deleteLater();
        setBusy(false);
        reload();
        Q_EMIT finished(title, message, failed);
    });
    process->start(QStringLiteral("fc-cache"), {QStringLiteral("-f"), userFontDir()});
}

void Fonts::install(const QList<QUrl> &files)
{
    if (m_busy || files.isEmpty()) {
        return;
    }
    const QString dir = userFontDir();
    QDir().mkpath(dir);

    QStringList installed;
    QStringList refused;
    for (const QUrl &url : files) {
        const QString path = url.toLocalFile();
        const QFileInfo info(path);
        if (!fontSuffixes.contains(info.suffix().toLower())) {
            refused << info.fileName();
            continue;
        }
        const QString family = scanFamily(path);
        if (family.isEmpty()) {
            refused << info.fileName();
            continue;
        }
        const QString target = dir + QLatin1Char('/') + info.fileName();
        if (QFileInfo(target).canonicalFilePath() == info.canonicalFilePath()) {
            installed << family;
            continue;
        }
        // A newer copy of a font you installed before replaces it.
        QFile::remove(target);
        if (QFile::copy(path, target)) {
            installed << family;
        } else {
            refused << info.fileName();
        }
    }
    installed.removeDuplicates();

    if (installed.isEmpty()) {
        Q_EMIT finished(tr("No fonts were installed"),
                        (refused.size() == 1 ? tr("%1 is not a font file this computer can use.")
                                             : tr("%1 are not font files this computer can use."))
                            .arg(refused.join(QStringLiteral(", "))),
                        true);
        return;
    }
    QString message = installed.size() == 1 ? tr("%1 is ready in apps you open from now on.").arg(installed.constFirst())
                                            : tr("%1 are ready in apps you open from now on.").arg(installed.join(QStringLiteral(", ")));
    if (!refused.isEmpty()) {
        message = tr("%1 %2 could not be installed.").arg(message, refused.join(QStringLiteral(", ")));
    }
    refreshCache(installed.size() == 1 ? tr("Font installed") : tr("Fonts installed"), message, false);
}

void Fonts::remove(const QString &family)
{
    if (m_busy || !m_userFiles.contains(family)) {
        return;
    }
    bool ok = true;
    for (const QString &file : m_userFiles.value(family)) {
        // Only ever a file in your own font folders.
        if (isUserFile(file) && QFile::exists(file) && !QFile::remove(file)) {
            ok = false;
        }
    }
    if (!ok) {
        Q_EMIT finished(tr("The font was not removed"), tr("Some of %1's files could not be deleted.").arg(family), true);
        reload();
        return;
    }
    refreshCache(tr("Font removed"), tr("%1 is gone from apps you open from now on.").arg(family), false);
}
