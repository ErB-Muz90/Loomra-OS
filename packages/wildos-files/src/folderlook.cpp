#include "folderlook.h"

#include "settings.h"

#include <KConfig>
#include <KConfigGroup>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QImageReader>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

namespace
{
const QString pictureGroup = QStringLiteral("X-WildOS");
const QString pictureKey = QStringLiteral("FolderPicture");
const QStringList pictureTypes{QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("bmp")};

QString directoryFile(const QString &folder)
{
    return folder + QStringLiteral("/.directory");
}

bool isPicture(const QString &path)
{
    const QFileInfo info(path);
    // A picture, not a device or a pipe a planted .directory could name,
    // and not one too big to draw as a thumbnail.
    return info.isFile() && info.size() > 0 && info.size() < 50LL * 1024 * 1024 && pictureTypes.contains(info.suffix().toLower());
}
}

FolderLookWatch *FolderLookWatch::instance()
{
    static auto *watch = new FolderLookWatch;
    return watch;
}

FolderLook::FolderLook(QObject *parent)
    : QObject(parent)
{
}

void FolderLook::setUrl(const QUrl &url)
{
    if (url == m_url) {
        return;
    }
    m_url = url;
    Q_EMIT urlChanged();
    const QFileInfo info(url.toLocalFile());
    m_available = url.isLocalFile() && info.isDir() && info.isWritable();
    m_kind = m_savedKind = Settings::instance()->folderTemplate(url);
    m_subfolders = m_savedSubfolders = Settings::instance()->folderTemplateForSubfolders(url);
    m_picture = m_savedPicture = url.isLocalFile() ? pictureFor(url.toLocalFile()) : QString();
    m_icon.clear();
    if (m_available && QFileInfo::exists(directoryFile(info.absoluteFilePath()))) {
        const KConfig config(directoryFile(info.absoluteFilePath()), KConfig::SimpleConfig);
        m_icon = config.group(QStringLiteral("Desktop Entry")).readEntry("Icon", QString());
    }
    m_savedIcon = m_icon;
    Q_EMIT changed();
}

void FolderLook::setKind(const QString &kind)
{
    if (kind != m_kind) {
        m_kind = kind;
        Q_EMIT changed();
    }
}

void FolderLook::setSubfolders(bool on)
{
    if (on != m_subfolders) {
        m_subfolders = on;
        Q_EMIT changed();
    }
}

QUrl FolderLook::picture() const
{
    return m_picture.isEmpty() ? QUrl() : QUrl::fromLocalFile(m_picture);
}

QString FolderLook::pictureFor(const QString &folder)
{
    const QString file = directoryFile(folder);
    if (!QFileInfo::exists(file)) {
        return {};
    }
    const KConfig config(file, KConfig::SimpleConfig);
    const QString name = config.group(pictureGroup).readEntry(pictureKey, QString());
    // Only a file of its own beside the .directory, never a path elsewhere.
    if (!name.startsWith(QStringLiteral(".folder.")) || name.contains(QLatin1Char('/'))) {
        return {};
    }
    const QString path = folder + QLatin1Char('/') + name;
    return isPicture(path) ? path : QString();
}

QString FolderLook::chooseImage(const QString &title) const
{
    const QString start = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString filter = QCoreApplication::translate("FolderLook", "Pictures (%1)").arg(QStringLiteral("*.") + pictureTypes.join(QStringLiteral(" *.")));
    return QFileDialog::getOpenFileName(nullptr, title, start, filter);
}

void FolderLook::choosePicture()
{
    const QString chosen = chooseImage(QCoreApplication::translate("FolderLook", "Choose a picture for this folder"));
    if (chosen.isEmpty()) {
        return;
    }
    if (!isPicture(chosen) || QImageReader(chosen).size().isEmpty()) {
        Q_EMIT failed(QCoreApplication::translate("FolderLook", "That file isn't a picture Files can show."));
        return;
    }
    m_picture = chosen;
    Q_EMIT changed();
}

void FolderLook::restorePicture()
{
    m_picture.clear();
    Q_EMIT changed();
}

void FolderLook::setIcon(const QString &icon)
{
    m_icon = icon;
    Q_EMIT changed();
}

void FolderLook::browseIcon()
{
    const QString chosen = chooseImage(QCoreApplication::translate("FolderLook", "Choose an icon for this folder"));
    if (chosen.isEmpty()) {
        return;
    }
    if (!isPicture(chosen) || QImageReader(chosen).size().isEmpty()) {
        Q_EMIT failed(QCoreApplication::translate("FolderLook", "That file isn't a picture Files can show."));
        return;
    }
    setIcon(chosen);
}

void FolderLook::restoreIcon()
{
    setIcon(QString());
}

QStringList FolderLook::themeIcons() const
{
    QSet<QString> names;
    QStringList themes{QIcon::themeName(), QIcon::fallbackThemeName(), QStringLiteral("breeze")};
    themes.removeAll(QString());
    themes.removeDuplicates();
    const QStringList roots = QIcon::themeSearchPaths();
    for (const QString &theme : std::as_const(themes)) {
        for (const QString &root : roots) {
            const QString dir = root + QLatin1Char('/') + theme;
            if (!QFileInfo(dir).isDir()) {
                continue;
            }
            QDirIterator it(dir, {QStringLiteral("*.svg"), QStringLiteral("*.png")}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QFileInfo found = it.nextFileInfo();
                const QString name = found.completeBaseName();
                if (found.path().contains(QStringLiteral("/places")) && name.startsWith(QStringLiteral("folder")) && !name.endsWith(QStringLiteral("-symbolic"))) {
                    names.insert(name);
                }
            }
        }
    }
    QStringList list(names.cbegin(), names.cend());
    std::sort(list.begin(), list.end());
    // The plain folder first, as Windows puts it first.
    list.removeAll(QStringLiteral("folder"));
    list.prepend(QStringLiteral("folder"));
    return list.mid(0, 240);
}

void FolderLook::apply()
{
    if (!m_available) {
        return;
    }
    const QString folder = QFileInfo(m_url.toLocalFile()).absoluteFilePath();
    if (m_kind != m_savedKind || m_subfolders != m_savedSubfolders) {
        Settings::instance()->setFolderTemplate(m_url, m_kind, m_subfolders);
    }
    if (m_picture == m_savedPicture && m_icon == m_savedIcon) {
        return;
    }
    KConfig config(directoryFile(folder), KConfig::SimpleConfig);
    if (m_picture != m_savedPicture) {
        KConfigGroup group = config.group(pictureGroup);
        if (!m_savedPicture.isEmpty()) {
            QFile::remove(m_savedPicture);
        }
        if (m_picture.isEmpty()) {
            group.deleteEntry(pictureKey);
        } else {
            // Written whole under its final name, so a picture half copied
            // never shows.
            const QString name = QStringLiteral(".folder.") + QFileInfo(m_picture).suffix().toLower();
            QFile source(m_picture);
            QSaveFile copy(folder + QLatin1Char('/') + name);
            if (source.open(QIODevice::ReadOnly) && copy.open(QIODevice::WriteOnly)) {
                while (!source.atEnd()) {
                    copy.write(source.read(1 << 20));
                }
            }
            if (!copy.commit()) {
                Q_EMIT failed(QCoreApplication::translate("FolderLook", "The picture couldn't be copied into the folder."));
            } else {
                group.writeEntry(pictureKey, name);
            }
        }
        if (group.keyList().isEmpty()) {
            group.deleteGroup();
        }
    }
    if (m_icon != m_savedIcon) {
        KConfigGroup group = config.group(QStringLiteral("Desktop Entry"));
        if (m_icon.isEmpty()) {
            group.deleteEntry("Icon");
        } else {
            group.writeEntry("Icon", m_icon);
        }
        if (group.keyList().isEmpty()) {
            group.deleteGroup();
        }
    }
    config.sync();
    // Nothing left to say: no empty .directory is left behind.
    if (config.groupList().isEmpty()) {
        QFile::remove(directoryFile(folder));
    }
    Q_EMIT FolderLookWatch::instance()->changed(m_url);
}
