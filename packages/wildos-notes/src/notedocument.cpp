#include "notedocument.h"
#include "regionlocale.h"
#include "markdowneditor.h"
#include "notestore.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImageReader>
#include <QLocale>
#include <QPageSize>
#include <QPdfWriter>
#include <QPrintDialog>
#include <QPrinter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

namespace
{
// As wide as a picture is drawn in the note, in points on the page.
constexpr int maxPictureWidth = 480;

void fillPrintable(QTextDocument &out, const QString &markdown, const QString &dir)
{
    // Pictures are linked by a path from the note's folder.
    out.setBaseUrl(QUrl::fromLocalFile(dir + u'/'));
    QFont font(QStringLiteral("Albert Sans"));
    font.setPointSizeF(11);
    out.setDefaultFont(font);
    out.setMarkdown(markdown);

    // Qt's Markdown has no highlight; Notes writes it ==like this==.
    static const QRegularExpression highlight(QStringLiteral(R"((?<!=)==(?=[^\s=])(.+?)(?<=[^\s=])==(?!=))"));
    for (QTextCursor found = out.find(highlight); !found.isNull(); found = out.find(highlight, found.position())) {
        const QString marked = found.selectedText();
        QTextCharFormat format = found.charFormat();
        format.setBackground(QColor(255, 236, 120));
        found.insertText(marked.mid(2, marked.size() - 4), format);
    }

    struct Picture {
        int position;
        int length;
        QTextImageFormat format;
    };
    QList<Picture> large;
    for (QTextBlock block = out.begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().isImageFormat()) {
                continue;
            }
            QTextImageFormat format = fragment.charFormat().toImageFormat();
            const QSize size = QImageReader(out.baseUrl().resolved(QUrl(format.name())).toLocalFile()).size();
            if (size.width() > maxPictureWidth && size.height() > 0) {
                format.setWidth(maxPictureWidth);
                format.setHeight(double(maxPictureWidth) * size.height() / size.width());
                large.append({fragment.position(), fragment.length(), format});
            }
        }
    }
    for (const Picture &picture : std::as_const(large)) {
        QTextCursor cursor(&out);
        cursor.setPosition(picture.position);
        cursor.setPosition(picture.position + picture.length, QTextCursor::KeepAnchor);
        cursor.setCharFormat(picture.format);
    }
}
}

NoteDocument::NoteDocument(QObject *parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(600);
    connect(&m_timer, &QTimer::timeout, this, &NoteDocument::save);
    // Reading the whole text out of the editor and looking for tags in it
    // waits for a pause in typing, not every key.
    m_pullTimer.setSingleShot(true);
    m_pullTimer.setInterval(300);
    connect(&m_pullTimer, &QTimer::timeout, this, &NoteDocument::pullBody);
    m_slowTimer.setSingleShot(true);
    m_slowTimer.setInterval(1000);
    connect(&m_slowTimer, &QTimer::timeout, this, [this]() {
        if (m_dirty) {
            m_slow = true;
            Q_EMIT savedChanged();
        }
    });
    NoteStore *store = NoteStore::instance();
    connect(store, &NoteStore::fileChanged, this, &NoteDocument::reloadFromDisk);
    connect(store, &NoteStore::pathMoved, this, [this](const QString &from, const QString &to) {
        if (m_path.isEmpty()) {
            return;
        }
        if (from.endsWith(u'/') && m_path.startsWith(from)) {
            m_path = to + m_path.mid(from.size());
        } else if (m_path == from) {
            m_path = to;
        } else {
            return;
        }
        Q_EMIT pathChanged();
    });
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &NoteDocument::save);
}

NoteDocument::~NoteDocument()
{
    save();
}

QString NoteDocument::path() const
{
    return m_path;
}

QString NoteDocument::notebook() const
{
    return m_path.isEmpty() ? QString() : NoteStore::instance()->notebookOf(m_path);
}

QString NoteDocument::noteDir() const
{
    return m_path.isEmpty() ? QString() : QFileInfo(m_path).absolutePath();
}

bool NoteDocument::isOpen() const
{
    return !m_path.isEmpty();
}

QString NoteDocument::title() const
{
    const QString heading = NoteFile::headingText(m_parts.titleLine);
    if (!heading.isEmpty() || m_createdHere) {
        return heading;
    }
    return m_fileTitle;
}

void NoteDocument::setTitle(const QString &title)
{
    if (m_path.isEmpty() || readOnly() || title == this->title()) {
        return;
    }
    if (!m_parts.titleLine.isEmpty() || m_fresh || m_createdHere) {
        NoteFile::setTitle(m_parts, title);
    } else {
        m_fileTitle = title;
    }
    m_fresh = false;
    m_renamePending = true;
    Q_EMIT titleChanged();
    changed();
}

bool NoteDocument::pinned() const
{
    return NoteFile::pinned(m_parts);
}

void NoteDocument::setPinned(bool pinned)
{
    if (m_path.isEmpty() || readOnly() || pinned == this->pinned()) {
        return;
    }
    NoteFile::setPinned(m_parts, pinned);
    Q_EMIT metaChanged();
    changed();
    // The list moves the note up at once rather than after the pause.
    save();
}

QString NoteDocument::colour() const
{
    return NoteFile::colour(m_parts);
}

void NoteDocument::setColour(const QString &colour)
{
    if (m_path.isEmpty() || readOnly() || colour == this->colour()) {
        return;
    }
    NoteFile::setColour(m_parts, colour);
    Q_EMIT metaChanged();
    changed();
    save();
}

QStringList NoteDocument::tags() const
{
    return m_tags;
}

bool NoteDocument::saved() const
{
    return !m_dirty && !m_bodyStale;
}

bool NoteDocument::saving() const
{
    return m_slow;
}

MarkdownEditor *NoteDocument::editor() const
{
    return m_editor;
}

void NoteDocument::setEditor(MarkdownEditor *editor)
{
    if (editor == m_editor) {
        return;
    }
    pullBody();
    m_editor = editor;
    Q_EMIT editorChanged();
}

QString NoteDocument::editedText() const
{
    return NoteStore::editedText(m_modified);
}

bool NoteDocument::readOnly() const
{
    return !m_parts.valid;
}

bool NoteDocument::load(const QString &path)
{
    if (path == m_path) {
        return true;
    }
    close();
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return false;
    }
    m_written = file.readAll();
    m_parts = NoteFile::parse(m_written);
    m_path = QFileInfo(path).absoluteFilePath();
    m_fileTitle = QFileInfo(path).completeBaseName();
    m_modified = QFileInfo(path).lastModified();
    m_fresh = false;
    m_createdHere = false;
    m_dirty = false;
    m_renamePending = false;
    updateTags();
    Q_EMIT pathChanged();
    Q_EMIT titleChanged();
    Q_EMIT metaChanged();
    Q_EMIT savedChanged();
    Q_EMIT bodyReplaced();
    return true;
}

bool NoteDocument::create(const QString &notebook)
{
    const QString path = NoteStore::instance()->createNote(notebook);
    if (path.isEmpty() || !load(path)) {
        return false;
    }
    m_fresh = true;
    m_createdHere = true;
    Q_EMIT titleChanged();
    return true;
}

QString NoteDocument::body()
{
    pullBody();
    return m_parts.body;
}

void NoteDocument::bodyEdited()
{
    if (m_path.isEmpty() || readOnly()) {
        return;
    }
    const bool was = saved();
    m_bodyStale = true;
    m_pullTimer.start();
    if (was) {
        Q_EMIT savedChanged();
    }
}

void NoteDocument::pullBody()
{
    m_pullTimer.stop();
    if (!m_bodyStale) {
        return;
    }
    m_bodyStale = false;
    if (m_editor) {
        setBody(m_editor->text());
    }
    if (!m_dirty) {
        // Only the styling changed, or typing was undone.
        Q_EMIT savedChanged();
    }
}

void NoteDocument::setBody(const QString &body)
{
    if (m_path.isEmpty() || readOnly() || body == m_parts.body) {
        return;
    }
    m_parts.body = body;
    if (m_fresh) {
        // Text typed under an empty title still gives the note a heading
        // once a title is typed; until then the file name stands in.
        m_fresh = false;
        Q_EMIT titleChanged();
    }
    changed();
}

void NoteDocument::changed()
{
    const bool was = m_dirty;
    m_dirty = true;
    m_timer.start();
    updateTags();
    if (!was) {
        Q_EMIT savedChanged();
    }
}

void NoteDocument::updateTags()
{
    const QStringList tags = NoteFile::tags(m_parts.titleLine + u'\n' + m_parts.body);
    if (tags != m_tags) {
        m_tags = tags;
        Q_EMIT tagsChanged();
    }
}

void NoteDocument::save()
{
    m_timer.stop();
    pullBody();
    if (!m_dirty || m_path.isEmpty() || readOnly()) {
        return;
    }
    const QByteArray bytes = NoteFile::serialize(m_parts);
    if (bytes == m_written && !m_renamePending) {
        // Typed and taken back: the file already says this.
        m_dirty = false;
        m_slowTimer.stop();
        m_slow = false;
        Q_EMIT savedChanged();
        return;
    }
    if (!m_slowTimer.isActive() && !m_slow) {
        m_slowTimer.start();
    }
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        // Kept as changed, so the next pause tries again.
        m_timer.start();
        return;
    }
    m_written = bytes;
    m_dirty = false;
    m_slowTimer.stop();
    m_slow = false;

    const QString oldPath = m_path;
    if (m_renamePending) {
        m_renamePending = false;
        QString want = NoteFile::headingText(m_parts.titleLine);
        if (want.isEmpty()) {
            want = m_fileTitle;
        }
        if (!want.trimmed().isEmpty()) {
            const QFileInfo info(m_path);
            const QString base = NoteFile::safeFileName(want);
            if (base != info.completeBaseName()) {
                const QString target = NoteStore::freePath(info.absolutePath(), base, m_path);
                if (target != m_path && QFile::rename(m_path, target)) {
                    m_path = target;
                    m_fileTitle = QFileInfo(target).completeBaseName();
                }
            }
        }
    }
    m_modified = QFileInfo(m_path).lastModified();
    NoteStore::instance()->noteWritten(oldPath, m_path);
    if (m_path != oldPath) {
        Q_EMIT pathChanged();
    }
    Q_EMIT savedChanged();
}

void NoteDocument::close()
{
    if (m_path.isEmpty()) {
        return;
    }
    save();
    const QString path = m_path;
    const bool empty = m_createdHere && m_written.isEmpty() && m_parts.body.isEmpty() && m_parts.titleLine.isEmpty();
    m_path.clear();
    m_parts = NoteParts();
    m_written.clear();
    m_fresh = false;
    m_createdHere = false;
    m_dirty = false;
    m_bodyStale = false;
    m_slow = false;
    m_slowTimer.stop();
    m_tags.clear();
    if (empty && QFileInfo(path).size() == 0) {
        // Only a note made here a moment ago and never typed in.
        QFile::remove(path);
        NoteStore::instance()->rescan();
    }
    Q_EMIT pathChanged();
    Q_EMIT titleChanged();
    Q_EMIT metaChanged();
    Q_EMIT tagsChanged();
    Q_EMIT savedChanged();
}

QString NoteDocument::markdown()
{
    pullBody();
    NoteParts plain = m_parts;
    plain.frontMatter.clear();
    plain.bom.clear();
    plain.crlf = false;
    return QString::fromUtf8(NoteFile::serialize(plain));
}

QString NoteDocument::printable()
{
    QString text = markdown();
    // A note titled by its file name has no heading of its own to print.
    if (m_parts.titleLine.isEmpty() && !title().isEmpty()) {
        text.prepend(QStringLiteral("# ") + title() + QStringLiteral("\n\n"));
    }
    return text;
}

bool NoteDocument::print()
{
    if (m_path.isEmpty()) {
        return false;
    }
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(title());
    QPrintDialog dialog(&printer);
    dialog.setWindowTitle(tr("Print %1").arg(title()));
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    QTextDocument out;
    fillPrintable(out, printable(), noteDir());
    out.print(&printer);
    return true;
}

bool NoteDocument::exportPdf(const QUrl &url)
{
    const QString target = url.toLocalFile();
    if (m_path.isEmpty() || target.isEmpty()) {
        return false;
    }
    // Written beside the target and moved over it only when whole.
    QSaveFile file(target);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    {
        QPdfWriter writer(&file);
        writer.setTitle(title());
        writer.setCreator(QStringLiteral("Loomra OS Notes"));
        // The paper chosen in Settings > Language and region.
        writer.setPageSize(QPageSize(RegionLocale::letterPaper() ? QPageSize::Letter : QPageSize::A4));
        QTextDocument out;
        fillPrintable(out, printable(), noteDir());
        out.print(&writer);
    }
    return file.commit();
}

QUrl NoteDocument::pdfUrl() const
{
    QString name = NoteFile::safeFileName(title());
    if (name.isEmpty()) {
        name = QFileInfo(m_path).completeBaseName();
    }
    return QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + u'/' + name + QStringLiteral(".pdf"));
}

void NoteDocument::reloadFromDisk(const QString &path)
{
    if (path != m_path || m_dirty || m_bodyStale) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QByteArray bytes = file.readAll();
    if (bytes == m_written) {
        return;
    }
    m_written = bytes;
    m_parts = NoteFile::parse(bytes);
    m_modified = QFileInfo(path).lastModified();
    m_fresh = false;
    updateTags();
    Q_EMIT titleChanged();
    Q_EMIT metaChanged();
    Q_EMIT savedChanged();
    Q_EMIT bodyReplaced();
}
