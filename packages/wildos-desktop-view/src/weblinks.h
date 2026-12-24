#pragma once

#include <KIO/FavIconRequestJob>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QList>
#include <QMap>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <QStringDecoder>
#include <QStringList>
#include <QUrl>

// A web address dragged out of a browser (the address bar, the site icon in
// front of it, or a link on a page) becomes an Internet shortcut named after
// the page, as on Windows. Browsers offer the address several ways at once:
// text/uri-list for every app, text/x-moz-url ("address\ntitle", UTF-16 from
// Firefox) and text/plain. Chromium on Wayland also writes the title into
// text/uri-list on the line after the address.
namespace WebLinks
{
struct Link {
    QUrl url;
    QString title;
};

inline const QStringList &formats()
{
    static const QStringList list = {
        QStringLiteral("text/x-moz-url"),
        QStringLiteral("_NETSCAPE_URL"),
        QStringLiteral("text/uri-list"),
        QStringLiteral("text/x-moz-url-desc"),
        QStringLiteral("text/plain;charset=utf-8"),
        QStringLiteral("text/plain"),
    };
    return list;
}

inline bool isWeb(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https"));
}

// Firefox writes text/x-moz-url as UTF-16 without saying so; everything else
// is UTF-8.
inline QString decode(const QByteArray &bytes)
{
    if (bytes.size() >= 2) {
        const bool bom = (uchar(bytes.at(0)) == 0xFF && uchar(bytes.at(1)) == 0xFE) || (uchar(bytes.at(0)) == 0xFE && uchar(bytes.at(1)) == 0xFF);
        const bool nulls = bytes.size() % 2 == 0 && (bytes.at(1) == '\0' || bytes.at(0) == '\0');
        if (bom || nulls) {
            QStringDecoder utf16(bom ? QStringDecoder::Utf16 : (bytes.at(1) == '\0' ? QStringDecoder::Utf16LE : QStringDecoder::Utf16BE));
            QString text = utf16(bytes);
            return text.remove(QChar(0));
        }
    }
    return QString::fromUtf8(bytes).remove(QChar(0));
}

inline QStringList lines(const QByteArray &bytes)
{
    QStringList out;
    const QStringList split = decode(bytes).split(QLatin1Char('\n'));
    for (QString line : split) {
        line = line.trimmed();
        if (!line.isEmpty()) {
            out.append(line);
        }
    }
    return out;
}

inline QUrl asUrl(const QString &text)
{
    if (text.contains(QLatin1Char(' '))) {
        return {};
    }
    const QUrl url(text, QUrl::StrictMode);
    return url.isValid() && !url.scheme().isEmpty() ? url : QUrl();
}

// Images dragged off a page are saved as pictures, as on Windows; every
// other web address becomes a shortcut.
inline bool isPicture(const QUrl &url)
{
    const QString name = url.fileName();
    if (name.isEmpty() || !name.contains(QLatin1Char('.'))) {
        return false;
    }
    const QList<QMimeType> types = QMimeDatabase().mimeTypesForFileName(name);
    return !types.isEmpty() && types.constFirst().name().startsWith(QLatin1String("image/"));
}

inline void add(QList<Link> &links, const QUrl &url, const QString &title)
{
    for (Link &link : links) {
        if (link.url == url) {
            if (link.title.isEmpty()) {
                link.title = title;
            }
            return;
        }
    }
    links.append({url, title});
}

// The formats as the browser sent them, read straight from the drop:
// QMimeData would turn the title line in text/uri-list into an address.
using Data = QMap<QString, QByteArray>;

// The web addresses the drag carries, each with the page title when the
// browser gave one. Empty when it carries anything that is not a web
// address (files, a mail address), which is then dropped as before.
inline QList<Link> fromData(const Data &data)
{
    QList<Link> links;

    if (data.contains(QStringLiteral("text/uri-list"))) {
        qsizetype last = -1;
        for (const QString &line : lines(data.value(QStringLiteral("text/uri-list")))) {
            if (line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            const QUrl url = asUrl(line);
            if (url.isEmpty()) {
                if (last >= 0 && links.at(last).title.isEmpty()) {
                    links[last].title = QUrl::fromPercentEncoding(line.toUtf8());
                }
                last = -1;
                continue;
            }
            if (!isWeb(url)) {
                return {};
            }
            add(links, url, QString());
            for (qsizetype i = 0; i < links.size(); ++i) {
                if (links.at(i).url == url) {
                    last = i;
                }
            }
        }
    }

    for (const QString &format : {QStringLiteral("text/x-moz-url"), QStringLiteral("_NETSCAPE_URL")}) {
        if (!data.contains(format)) {
            continue;
        }
        const QStringList parts = lines(data.value(format));
        for (int i = 0; i < parts.size(); i += 2) {
            const QUrl url = asUrl(parts.at(i));
            if (url.isEmpty()) {
                continue;
            }
            if (!isWeb(url)) {
                return {};
            }
            add(links, url, i + 1 < parts.size() && asUrl(parts.at(i + 1)) != url ? parts.at(i + 1) : QString());
        }
    }

    if (links.isEmpty()) {
        for (const QString &format : {QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("text/plain")}) {
            if (!data.contains(format)) {
                continue;
            }
            const QStringList text = lines(data.value(format));
            if (text.size() == 1 && isWeb(asUrl(text.constFirst()))) {
                add(links, asUrl(text.constFirst()), QString());
            }
            break;
        }
    }

    if (links.size() == 1 && links.constFirst().title.isEmpty() && data.contains(QStringLiteral("text/x-moz-url-desc"))) {
        const QStringList desc = lines(data.value(QStringLiteral("text/x-moz-url-desc")));
        if (!desc.isEmpty()) {
            links.first().title = desc.constFirst();
        }
    }

    for (Link &link : links) {
        if (link.title == link.url.toString() || asUrl(link.title) == link.url) {
            link.title.clear();
        }
    }
    return links;
}

// The page title, or the site's name when there is none, made fit to be a
// file name.
inline QString fileBase(const Link &link)
{
    QString name = link.title.simplified();
    if (name.isEmpty()) {
        name = link.url.host();
        if (name.startsWith(QLatin1String("www."))) {
            name = name.mid(4);
        }
    }
    QString clean;
    for (const QChar c : std::as_const(name)) {
        clean.append(c == QLatin1Char('/') || c.category() == QChar::Other_Control ? QLatin1Char(' ') : c);
    }
    clean = clean.simplified();
    while (clean.startsWith(QLatin1Char('.'))) {
        clean.remove(0, 1);
    }
    if (clean.size() > 100) {
        clean = clean.left(100).trimmed();
    }
    return clean.isEmpty() ? QStringLiteral("Web page") : clean;
}

inline QByteArray escape(const QString &value)
{
    QString out;
    for (const QChar c : value) {
        if (c == QLatin1Char('\\')) {
            out += QStringLiteral("\\\\");
        } else if (c.category() == QChar::Other_Control) {
            out += QLatin1Char(' ');
        } else {
            out += c;
        }
    }
    return out.toUtf8();
}

// A Link entry is what the desktop and every file manager here follow when
// it is opened: the address goes to the default browser.
inline QByteArray desktopEntry(const Link &link, const QString &icon = QStringLiteral("text-html"))
{
    QByteArray data = "[Desktop Entry]\nType=Link\n";
    data += "Name=" + escape(link.title.simplified().isEmpty() ? fileBase(link) : link.title.simplified()) + '\n';
    data += "URL=" + link.url.toString(QUrl::FullyEncoded).toUtf8() + '\n';
    data += "Icon=" + escape(icon) + '\n';
    return data;
}

// The site's own icon, fetched once the shortcut is there. It is kept with
// Loomra OS's data, not in the cache, so clearing the cache does not blank the
// shortcut, and a shortcut the user has changed since is left alone.
inline void fetchIcon(const Link &link, const QString &file)
{
    auto *job = new KIO::FavIconRequestJob(link.url);
    QObject::connect(job, &KJob::result, job, [job, link, file] {
        if (job->error() || job->iconFile().isEmpty()) {
            return;
        }
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/wildos/favicons");
        const QString kept = dir + QLatin1Char('/') + link.url.host() + QStringLiteral(".png");
        QDir().mkpath(dir);
        QFile::remove(kept);
        if (!QFile::copy(job->iconFile(), kept)) {
            return;
        }
        QFile current(file);
        if (!current.open(QIODevice::ReadOnly) || current.readAll() != desktopEntry(link)) {
            return;
        }
        current.close();
        QSaveFile out(file);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(desktopEntry(link, kept));
            out.commit();
        }
    });
}

// The address in a Windows Internet shortcut (.url).
inline QUrl internetShortcut(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    bool inSection = false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            inSection = line.compare(QLatin1String("[InternetShortcut]"), Qt::CaseInsensitive) == 0;
            continue;
        }
        if (inSection && line.left(4).compare(QLatin1String("URL="), Qt::CaseInsensitive) == 0) {
            const QUrl url(line.mid(4).trimmed(), QUrl::TolerantMode);
            return url.isValid() && !url.scheme().isEmpty() && !url.isLocalFile() ? url : QUrl();
        }
    }
    return {};
}

inline bool isInternetShortcut(const QUrl &url)
{
    if (!url.isLocalFile()) {
        return false;
    }
    const QMimeType type = QMimeDatabase().mimeTypeForUrl(url);
    return type.inherits(QStringLiteral("application/x-mswinurl")) || url.fileName().endsWith(QLatin1String(".url"), Qt::CaseInsensitive);
}
}
