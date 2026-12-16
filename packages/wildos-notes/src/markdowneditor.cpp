#include "markdowneditor.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QMimeData>
#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>
#include <QUrl>

namespace
{
// Design sizes, in pixels before the system text size is applied.
constexpr qreal kBody = 14.5;
constexpr qreal kSmall = 12.5;
constexpr qreal kCode = 13;
constexpr int kDepthStep = 24;
constexpr int kCheckReserve = 28;
constexpr int kBulletReserve = 22;

constexpr int kNormal = 0;
constexpr int kFence = 1;
constexpr int kListBase = 100;

int listState(int depth, MarkdownLine::Kind kind)
{
    const int code = kind == MarkdownLine::Check ? 1 : kind == MarkdownLine::Ordered ? 2 : 0;
    return kListBase + depth * 10 + code;
}

MarkdownLine::Kind listStateKind(int state)
{
    const int code = (state - kListBase) % 10;
    return code == 1 ? MarkdownLine::Check : code == 2 ? MarkdownLine::Ordered : MarkdownLine::Bullet;
}

int listStateDepth(int state)
{
    return (state - kListBase) / 10;
}

const QRegularExpression &re(const char *pattern)
{
    // Each pattern is compiled once; the cache is keyed by its address.
    static QHash<const char *, QRegularExpression> compiled;
    auto it = compiled.find(pattern);
    if (it == compiled.end()) {
        it = compiled.insert(pattern, QRegularExpression(QString::fromUtf8(pattern), QRegularExpression::UseUnicodePropertiesOption));
    }
    return *it;
}

constexpr const char *kFencePattern = R"(^ {0,3}(```|~~~))";
constexpr const char *kCheckPattern = R"(^([ \t]*)[-*+][ \t]+\[([ xX])\](?:[ \t]+|$))";
constexpr const char *kRulePattern = R"(^ {0,3}([-*_])(?:[ \t]*\1){2,}[ \t]*$)";
constexpr const char *kBulletPattern = R"(^([ \t]*)([-*+])[ \t]+)";
constexpr const char *kOrderedPattern = R"(^([ \t]*)(\d{1,9})([.)])[ \t]+)";
constexpr const char *kHeadingPattern = R"(^(#{1,6})[ \t]+)";
constexpr const char *kImagePattern = R"(^[ \t]*!\[[^\]]*\]\(<?([^)>]+?)>?(?:[ \t]+"[^"]*")?\)[ \t]*$)";
constexpr const char *kTablePattern = R"(^[ \t]*\|)";
constexpr const char *kQuotePattern = R"(^[ \t]*>[ \t]?)";

int columns(QStringView ws)
{
    int cols = 0;
    for (const QChar c : ws) {
        cols += c == u'\t' ? 4 : 1;
    }
    return cols;
}

int leadingWhite(const QString &text)
{
    int n = 0;
    while (n < text.size() && (text[n] == u' ' || text[n] == u'\t')) {
        ++n;
    }
    return n;
}

// A mark tucked out of sight: a one pixel font, each character pulled back
// by its own width, so a hidden link address leaves no gap.
QTextCharFormat hiddenFormat()
{
    QTextCharFormat f;
    f.setProperty(QTextFormat::FontPixelSize, 1);
    f.setForeground(Qt::transparent);
    f.setFontLetterSpacingType(QFont::AbsoluteSpacing);
    return f;
}
}

namespace MarkdownState
{
int listReserve(int depth, MarkdownLine::Kind kind)
{
    return depth * kDepthStep + (kind == MarkdownLine::Check ? kCheckReserve : kind == MarkdownLine::Bullet ? kBulletReserve : 0);
}

bool applySpacing(QTextDocument *doc, qreal scale, bool join)
{
    return applySpacing(doc, scale, join, doc->begin(), doc->lastBlock());
}

bool applySpacing(QTextDocument *doc, qreal scale, bool join, const QTextBlock &first, const QTextBlock &last)
{
    // A blank line under a heading closes up to the list or text below
    // (about 14px heading to item); any other blank line leaves about 22px
    // between a paragraph and what follows.
    const qreal underHeading = std::round(4 * scale);
    const qreal between = std::round(12 * scale);
    QTextCursor cursor(doc);
    bool started = false;
    if (!first.isValid()) {
        return false;
    }
    QTextBlock previous = first.previous();
    const int lastNumber = last.isValid() ? last.blockNumber() : doc->blockCount() - 1;
    for (QTextBlock block = first; block.isValid() && block.blockNumber() <= lastNumber; previous = block, block = block.next()) {
        const int before = previous.isValid() && previous.userState() >= 0 ? previous.userState() : kNormal;
        const bool blank = before != kFence && leadingWhite(block.text()) == block.text().size() && block.next().isValid();
        int type = QTextBlockFormat::ProportionalHeight;
        qreal height = 150;
        if (blank) {
            type = QTextBlockFormat::FixedHeight;
            height = previous.isValid() && re(kHeadingPattern).match(previous.text()).hasMatch() ? underHeading : between;
        }
        QTextBlockFormat format = block.blockFormat();
        if (format.lineHeightType() == type && qFuzzyCompare(format.lineHeight(), height)) {
            continue;
        }
        if (!started) {
            join ? cursor.joinPreviousEditBlock() : cursor.beginEditBlock();
            started = true;
        }
        format.setLineHeight(height, type);
        cursor.setPosition(block.position());
        cursor.setBlockFormat(format);
    }
    if (started) {
        cursor.endEditBlock();
    }
    return started;
}

MarkdownLine analyse(const QString &text, int previousState, int *nextState)
{
    MarkdownLine line;
    int next = kNormal;
    const bool fence = re(kFencePattern).match(text).hasMatch();
    if (previousState == kFence) {
        line.kind = fence ? MarkdownLine::Fence : MarkdownLine::Code;
        *nextState = fence ? kNormal : kFence;
        return line;
    }
    if (fence) {
        line.kind = MarkdownLine::Fence;
        *nextState = kFence;
        return line;
    }
    line.indent = leadingWhite(text);
    if (line.indent == text.size()) {
        line.kind = MarkdownLine::Blank;
        *nextState = kNormal;
        return line;
    }
    line.depth = columns(QStringView(text).left(line.indent)) / 2;

    QRegularExpressionMatch m;
    if ((m = re(kCheckPattern).match(text)).hasMatch()) {
        line.kind = MarkdownLine::Check;
        line.checked = m.captured(2) != u" ";
        line.contentStart = m.capturedEnd(0);
        next = listState(line.depth, line.kind);
    } else if (re(kRulePattern).match(text).hasMatch()) {
        line.kind = MarkdownLine::Rule;
    } else if ((m = re(kBulletPattern).match(text)).hasMatch()) {
        line.kind = MarkdownLine::Bullet;
        line.contentStart = m.capturedEnd(0);
        next = listState(line.depth, line.kind);
    } else if ((m = re(kOrderedPattern).match(text)).hasMatch()) {
        line.kind = MarkdownLine::Ordered;
        line.level = m.captured(2).toInt();
        line.contentStart = m.capturedEnd(0);
        next = listState(line.depth, line.kind);
    } else if ((m = re(kHeadingPattern).match(text)).hasMatch()) {
        line.kind = MarkdownLine::Heading;
        line.level = m.capturedLength(1);
        line.contentStart = m.capturedEnd(0);
    } else if ((m = re(kImagePattern).match(text)).hasMatch()) {
        line.kind = MarkdownLine::Image;
        line.image = m.captured(1).trimmed();
    } else if (re(kTablePattern).match(text).hasMatch()) {
        line.kind = MarkdownLine::Table;
    } else if (previousState >= kListBase && line.indent > 0) {
        line.kind = MarkdownLine::Continuation;
        line.contentStart = line.indent;
        line.reserve = listReserve(listStateDepth(previousState), listStateKind(previousState));
        next = previousState;
    } else if ((m = re(kQuotePattern).match(text)).hasMatch()) {
        line.kind = MarkdownLine::Quote;
        line.contentStart = m.capturedEnd(0);
    } else {
        line.kind = MarkdownLine::Paragraph;
    }
    *nextState = next;
    return line;
}
}

MarkdownHighlighter::MarkdownHighlighter(QTextDocument *document)
    : QSyntaxHighlighter(document)
{
}

MarkdownHighlighter::ImageInfo MarkdownHighlighter::imageFor(const QString &destination) const
{
    if (destination.contains(QStringLiteral("://")) || baseDir.isEmpty()) {
        return {};
    }
    const QString path = QDir(baseDir).absoluteFilePath(QUrl::fromPercentEncoding(destination.toUtf8()));
    const QFileInfo info(path);
    if (!info.isFile()) {
        return {};
    }
    const QString key = path + u'@' + QString::number(info.lastModified().toMSecsSinceEpoch()) + u'@' + QString::number(maxImageWidth);
    auto it = m_images.constFind(key);
    if (it != m_images.constEnd()) {
        return *it;
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QSize size = reader.size();
    ImageInfo image;
    if (size.isValid() && !size.isEmpty()) {
        size = size.scaled(QSize(std::min(size.width(), maxImageWidth), std::min(size.height(), 360)), Qt::KeepAspectRatio);
        image = {path, size.width(), size.height()};
    }
    m_images.insert(key, image);
    return image;
}

void MarkdownHighlighter::highlightBlock(const QString &text)
{
    const int previous = previousBlockState() < 0 ? kNormal : previousBlockState();
    int next = kNormal;
    const MarkdownLine line = MarkdownState::analyse(text, previous, &next);
    setCurrentBlockState(next);
    auto *data = static_cast<MarkdownBlockData *>(currentBlockUserData());
    if (!data) {
        data = new MarkdownBlockData;
        setCurrentBlockUserData(data);
    }
    data->kind = line.kind;
    data->indent = line.indent;
    data->checked = line.checked;
    data->imagePath.clear();
    data->imageWidth = 0;
    data->imageHeight = 0;
    data->spans.clear();
    data->shown.clear();
    if (text.isEmpty()) {
        return;
    }
    // Marks show only while the caret is in what they mark, so moving
    // through the text never shifts it sideways.
    const bool caretLine = currentBlock().blockNumber() == editingBlock;
    auto addSpan = [&](qsizetype from, qsizetype to, qsizetype open, qsizetype close, MarkdownBlockData::SpanKind kind) {
        data->spans.append({int(from), int(to), int(open), int(close), kind});
        const bool on = caretLine && editingOffset >= from && editingOffset <= to;
        if (on) {
            data->shown.append(int(data->spans.size()) - 1);
        }
        return on;
    };
    const qsizetype n = text.size();

    QTextCharFormat base;
    base.setForeground(ink);
    QList<QTextCharFormat> f(n, base);
    QList<bool> fixed(n, false);

    auto merge = [&](qsizetype from, qsizetype to, const QTextCharFormat &with) {
        for (qsizetype i = std::max<qsizetype>(0, from); i < std::min(to, n); ++i) {
            if (!fixed[i]) {
                f[i].merge(with);
            }
        }
    };
    QFont tinyFont(fontFamily);
    tinyFont.setPixelSize(1);
    const QFontMetricsF tiny(tinyFont);
    auto hide = [&](qsizetype from, qsizetype to, int reserve) {
        if (to <= from) {
            return;
        }
        for (qsizetype i = from; i < to; ++i) {
            f[i] = hiddenFormat();
            f[i].setFontLetterSpacing(-tiny.horizontalAdvance(text[i]));
            fixed[i] = true;
        }
        if (reserve > 0) {
            f[to - 1].setFontLetterSpacing(px(reserve) - tiny.horizontalAdvance(text[to - 1]));
        }
    };
    auto colour = [](const QColor &c) {
        QTextCharFormat x;
        x.setForeground(c);
        return x;
    };
    auto sized = [this](qreal size) {
        QTextCharFormat x;
        x.setProperty(QTextFormat::FontPixelSize, int(std::lround(px(size))));
        return x;
    };
    QTextCharFormat mono = sized(kCode);
    mono.setFontFamilies({monoFamily});
    mono.setFontFixedPitch(true);

    bool inline_ = true;
    switch (line.kind) {
    case MarkdownLine::Fence:
        merge(0, n, mono);
        merge(0, n, colour(inkSubtle));
        inline_ = false;
        break;
    case MarkdownLine::Code: {
        QTextCharFormat code = mono;
        code.setBackground(codeFill);
        merge(0, n, code);
        inline_ = false;
        break;
    }
    case MarkdownLine::Heading: {
        // Only with the caret among the marks themselves (Home, or Left
        // from the first word), so moving along the heading keeps it still.
        if (addSpan(0, line.contentStart - 1, line.contentStart, 0, MarkdownBlockData::HeadingMarks)) {
            merge(0, line.contentStart, colour(inkSubtle));
        } else {
            hide(0, line.contentStart, 0);
        }
        const qreal size = line.level == 1 ? 22 : line.level == 2 ? 17 : line.level == 3 ? 15.5 : kBody;
        QTextCharFormat heading = sized(size);
        heading.setFontWeight(line.level <= 2 ? 600 : 550);
        merge(0, n, heading);
        break;
    }
    case MarkdownLine::Check:
    case MarkdownLine::Bullet:
        if (line.depth > 0) {
            hide(0, line.indent, line.depth * kDepthStep);
        }
        hide(line.indent, line.contentStart, line.kind == MarkdownLine::Check ? kCheckReserve : kBulletReserve);
        if (line.checked) {
            QTextCharFormat done = colour(inkMuted);
            done.setFontStrikeOut(true);
            merge(line.contentStart, n, done);
        }
        break;
    case MarkdownLine::Ordered:
        merge(0, line.contentStart, colour(inkMuted));
        break;
    case MarkdownLine::Continuation: {
        hide(0, line.contentStart, line.reserve);
        QTextCharFormat note = sized(kSmall);
        note.setForeground(inkMuted);
        merge(line.contentStart, n, note);
        break;
    }
    case MarkdownLine::Table: {
        merge(0, n, mono);
        const bool divider = re(R"(^[\s|:-]+$)").match(text).hasMatch();
        for (qsizetype i = 0; i < n; ++i) {
            if (text[i] == u'|' || (divider && text[i] == u'-')) {
                f[i].setForeground(inkSubtle);
            }
        }
        inline_ = false;
        break;
    }
    case MarkdownLine::Image: {
        const ImageInfo image = imageFor(line.image);
        if (image.height <= 0) {
            merge(0, n, colour(inkMuted));
            inline_ = false;
            break;
        }
        // The line is made as tall as the picture with one large, clear
        // character, and the editor draws the picture over it. The link
        // stays hidden even with the caret on the line; the editor shows
        // it under the picture instead, so the picture never gives way.
        // Every line is set at one and a half times its height, so the
        // character is a third smaller than the picture is tall.
        data->imagePath = image.path;
        data->imageWidth = image.width;
        data->imageHeight = image.height;
        QFont probe(fontFamily);
        probe.setPixelSize(100);
        const qreal ratio = QFontMetricsF(probe).height() / 100.0 * 1.5;
        hide(0, n, 0);
        QTextCharFormat tall;
        tall.setProperty(QTextFormat::FontPixelSize, int(std::ceil((image.height + 12) / ratio)));
        tall.setForeground(Qt::transparent);
        tall.setFontLetterSpacingType(QFont::AbsoluteSpacing);
        tall.setFontLetterSpacing(0);
        f[line.indent] = tall;
        fixed[line.indent] = true;
        inline_ = false;
        break;
    }
    case MarkdownLine::Quote: {
        merge(0, line.contentStart, colour(inkSubtle));
        QTextCharFormat quote = colour(inkMuted);
        quote.setFontItalic(true);
        merge(line.contentStart, n, quote);
        break;
    }
    case MarkdownLine::Rule:
        merge(0, n, colour(inkSubtle));
        inline_ = false;
        break;
    case MarkdownLine::Paragraph:
        merge(0, n, colour(inkMuted));
        break;
    case MarkdownLine::Blank:
        inline_ = false;
        break;
    }

    if (inline_) {
        const qsizetype from = line.contentStart;
        QList<bool> code(n, false);
        auto marks = [&](qsizetype a, qsizetype b, bool on) {
            if (on) {
                merge(a, b, colour(inkSubtle));
            } else {
                hide(a, b, 0);
            }
        };
        auto spans = [&](const char *pattern, int markLength, const QTextCharFormat &style, MarkdownBlockData::SpanKind kind) {
            const bool isCode = kind == MarkdownBlockData::Code;
            auto it = re(pattern).globalMatch(text, from);
            while (it.hasNext()) {
                const auto m = it.next();
                const qsizetype a = m.capturedStart(0);
                const qsizetype b = m.capturedEnd(0);
                if (!isCode && (code[a] || code[b - 1])) {
                    continue;
                }
                merge(a + markLength, b - markLength, style);
                const bool on = addSpan(a, b, markLength, markLength, kind);
                marks(a, a + markLength, on);
                marks(b - markLength, b, on);
                if (isCode) {
                    for (qsizetype i = a; i < b; ++i) {
                        code[i] = true;
                    }
                }
            }
        };
        QTextCharFormat codeStyle = mono;
        codeStyle.setBackground(codeFill);
        spans(R"(`[^`]+`)", 1, codeStyle, MarkdownBlockData::Code);
        QTextCharFormat bold;
        bold.setFontWeight(600);
        spans(R"(\*\*(?=\S)(?:.+?)(?<=\S)\*\*)", 2, bold, MarkdownBlockData::Bold);
        spans(R"((?<![\w_])__(?=\S)(?:.+?)(?<=\S)__(?![\w_]))", 2, bold, MarkdownBlockData::Bold);
        QTextCharFormat italic;
        italic.setFontItalic(true);
        spans(R"((?<![*\w])\*(?=[^\s*])(?:[^*]+?)(?<=[^\s*])\*(?![*\w]))", 1, italic, MarkdownBlockData::Italic);
        spans(R"((?<![_\w])_(?=[^\s_])(?:[^_]+?)(?<=[^\s_])_(?![_\w]))", 1, italic, MarkdownBlockData::Italic);
        QTextCharFormat strike;
        strike.setFontStrikeOut(true);
        spans(R"(~~(?=\S)(?:.+?)(?<=\S)~~)", 2, strike, MarkdownBlockData::Strike);
        // Highlight, as Obsidian and Typora write it.
        QTextCharFormat highlight;
        if (highlightFill.isValid()) {
            highlight.setBackground(highlightFill);
        }
        spans(R"((?<!=)==(?=[^\s=])(?:.+?)(?<=[^\s=])==(?!=))", 2, highlight, MarkdownBlockData::Highlight);
        QTextCharFormat underline;
        underline.setFontUnderline(true);
        auto it = re(R"(<u>(.+?)</u>)").globalMatch(text, from);
        while (it.hasNext()) {
            const auto m = it.next();
            merge(m.capturedStart(1), m.capturedEnd(1), underline);
            const bool on = addSpan(m.capturedStart(0), m.capturedEnd(0), 3, 4, MarkdownBlockData::Underline);
            marks(m.capturedStart(0), m.capturedStart(1), on);
            marks(m.capturedEnd(1), m.capturedEnd(0), on);
        }

        // Links: the words in the link colour, the brackets and address
        // tucked away unless the caret is in the link.
        it = re(R"((!?)\[([^\]]*)\]\(([^)]*)\))").globalMatch(text, from);
        while (it.hasNext()) {
            const auto m = it.next();
            if (code[m.capturedStart(0)]) {
                continue;
            }
            if (!m.captured(1).isEmpty()) {
                merge(m.capturedStart(0), m.capturedEnd(0), colour(inkSubtle));
                continue;
            }
            merge(m.capturedStart(2), m.capturedEnd(2), colour(link));
            const bool on = addSpan(m.capturedStart(0), m.capturedEnd(0), 1, m.capturedEnd(0) - m.capturedEnd(2), MarkdownBlockData::Link);
            marks(m.capturedStart(0), m.capturedStart(2), on);
            marks(m.capturedEnd(2), m.capturedEnd(0), on);
        }
        it = re(R"((?<![(<\w])https?://[^\s<>()]+)").globalMatch(text, from);
        while (it.hasNext()) {
            const auto m = it.next();
            if (!code[m.capturedStart(0)]) {
                merge(m.capturedStart(0), m.capturedEnd(0), colour(link));
            }
        }
        QTextCharFormat tag;
        tag.setForeground(inkMuted);
        it = re(R"((?:^|(?<=[\s(\[,;]))#[\p{L}\p{N}_][\p{L}\p{N}_/-]*)").globalMatch(text, from);
        while (it.hasNext()) {
            const auto m = it.next();
            if (!code[m.capturedStart(0)]) {
                merge(m.capturedStart(0), m.capturedEnd(0), tag);
            }
        }
    }

    if (!findText.isEmpty() && findFill.isValid() && findCurrentFill.isValid()) {
        const int at = currentBlock().position();
        for (qsizetype i = text.indexOf(findText, 0, Qt::CaseInsensitive); i >= 0; i = text.indexOf(findText, i + findText.size(), Qt::CaseInsensitive)) {
            const QColor &fill = at + i == findCurrent ? findCurrentFill : findFill;
            for (qsizetype k = i; k < std::min(n, i + findText.size()); ++k) {
                if (!fixed[k]) {
                    f[k].setBackground(fill);
                }
            }
        }
    }

    qsizetype start = 0;
    for (qsizetype i = 1; i <= n; ++i) {
        if (i == n || !(f[i] == f[start])) {
            setFormat(int(start), int(i - start), f[start]);
            start = i;
        }
    }
}

MarkdownBlockData::MarkdownBlockData()
    : key([] {
        static quint64 next = 0;
        return ++next;
    }())
{
}

QList<int> MarkdownBlockData::revealedAt(int offset) const
{
    QList<int> on;
    for (int i = 0; i < spans.size(); ++i) {
        if (offset >= spans[i].from && offset <= spans[i].to) {
            on.append(i);
        }
    }
    return on;
}

MarkdownBlockData *MarkdownBlockData::of(const QTextBlock &block)
{
    return block.isValid() ? static_cast<MarkdownBlockData *>(block.userData()) : nullptr;
}

int MarkerModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant MarkerModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) {
        return {};
    }
    const Entry &e = m_rows[index.row()];
    switch (role) {
    case KindRole:
        return e.kind;
    case PosRole:
        return e.pos;
    case CheckedRole:
        return e.checked;
    case BlockRole:
        return e.block;
    case SourceRole:
        return e.source;
    case ImageWidthRole:
        return e.imageWidth;
    case ImageHeightRole:
        return e.imageHeight;
    case LineRole:
        return e.line;
    }
    return {};
}

QHash<int, QByteArray> MarkerModel::roleNames() const
{
    return {
        {KindRole, "kind"},
        {PosRole, "pos"},
        {CheckedRole, "checked"},
        {BlockRole, "block"},
        {SourceRole, "source"},
        {ImageWidthRole, "imageWidth"},
        {ImageHeightRole, "imageHeight"},
        {LineRole, "line"},
    };
}

bool MarkerModel::update(const QList<Entry> &next)
{
    QHash<quint64, int> wanted;
    for (int i = 0; i < next.size(); ++i) {
        wanted.insert(next[i].key, i);
    }
    int kept = 0;
    for (const Entry &e : std::as_const(m_rows)) {
        kept += wanted.contains(e.key) ? 1 : 0;
    }
    // A note just loaded shares no line with the one before.
    auto reset = [&]() {
        beginResetModel();
        m_rows = next;
        endResetModel();
        return true;
    };
    if (kept == 0) {
        if (m_rows.isEmpty() && next.isEmpty()) {
            return false;
        }
        return reset();
    }
    bool any = false;
    for (int i = int(m_rows.size()) - 1; i >= 0; --i) {
        if (!wanted.contains(m_rows[i].key)) {
            beginRemoveRows({}, i, i);
            m_rows.removeAt(i);
            endRemoveRows();
            any = true;
        }
    }
    QSet<quint64> have;
    for (const Entry &e : std::as_const(m_rows)) {
        have.insert(e.key);
    }
    int changedFrom = -1;
    QList<int> changedRoles;
    auto flush = [&](int end) {
        if (changedFrom >= 0) {
            Q_EMIT dataChanged(index(changedFrom), index(end), changedRoles);
            changedFrom = -1;
            changedRoles.clear();
        }
    };
    for (int i = 0; i < next.size(); ++i) {
        const Entry &e = next[i];
        if (i < m_rows.size() && m_rows[i].key == e.key) {
            Entry &row = m_rows[i];
            QList<int> roles;
            if (row.kind != e.kind) {
                roles << KindRole;
            }
            if (row.pos != e.pos) {
                roles << PosRole;
            }
            if (row.checked != e.checked) {
                roles << CheckedRole;
            }
            if (row.block != e.block) {
                roles << BlockRole;
            }
            if (row.source != e.source) {
                roles << SourceRole;
            }
            if (row.imageWidth != e.imageWidth || row.imageHeight != e.imageHeight) {
                roles << ImageWidthRole << ImageHeightRole;
            }
            if (row.line != e.line) {
                roles << LineRole;
            }
            if (roles.isEmpty()) {
                flush(i - 1);
                continue;
            }
            row = e;
            any = true;
            if (changedFrom < 0) {
                changedFrom = i;
            }
            for (int r : std::as_const(roles)) {
                if (!changedRoles.contains(r)) {
                    changedRoles.append(r);
                }
            }
            continue;
        }
        flush(i - 1);
        if (have.contains(e.key)) {
            // Lines never change order, so this would be a bug; start over
            // rather than show the wrong marks.
            return reset();
        }
        beginInsertRows({}, i, i);
        m_rows.insert(i, e);
        endInsertRows();
        any = true;
    }
    flush(int(m_rows.size()) - 1);
    return any;
}

MarkdownEditor::MarkdownEditor(QObject *parent)
    : QObject(parent)
    , m_markers(new MarkerModel(this))
{
    m_markerTimer.setSingleShot(true);
    m_markerTimer.setInterval(0);
    connect(&m_markerTimer, &QTimer::timeout, this, &MarkdownEditor::rebuildMarkers);
    m_spacingTimer.setSingleShot(true);
    m_spacingTimer.setInterval(0);
    connect(&m_spacingTimer, &QTimer::timeout, this, &MarkdownEditor::applyPendingSpacing);
    m_styleTimer.setSingleShot(true);
    m_styleTimer.setInterval(0);
    connect(&m_styleTimer, &QTimer::timeout, this, &MarkdownEditor::applyStyle);
}

QQuickTextDocument *MarkdownEditor::document() const
{
    return m_document;
}

void MarkdownEditor::setDocument(QQuickTextDocument *document)
{
    if (document == m_document) {
        return;
    }
    if (m_highlighter) {
        m_highlighter->setDocument(nullptr);
        m_highlighter->deleteLater();
        m_highlighter = nullptr;
    }
    m_document = document;
    m_hasDirty = false;
    m_dirtyFrom = QTextCursor();
    m_dirtyTo = QTextCursor();
    m_caretLine = QTextCursor();
    if (QTextDocument *doc = textDocument()) {
        m_highlighter = new MarkdownHighlighter(doc);
        m_dirtyFrom = QTextCursor(doc);
        m_dirtyTo = QTextCursor(doc);
        m_caretLine = QTextCursor(doc);
        connect(doc, &QTextDocument::contentsChanged, &m_markerTimer, qOverload<>(&QTimer::start));
        // Restyling reports a change too; the pass then finds those lines
        // already right and changes nothing.
        connect(doc, &QTextDocument::contentsChange, this, [this, doc](int position, int, int added) {
            if (m_spacing) {
                return;
            }
            const int end = std::min(position + added, doc->characterCount() - 1);
            if (!m_hasDirty) {
                m_dirtyFrom.setPosition(position);
                m_dirtyTo.setPosition(end);
                m_hasDirty = true;
            } else {
                if (position < m_dirtyFrom.position()) {
                    m_dirtyFrom.setPosition(position);
                }
                if (end > m_dirtyTo.position()) {
                    m_dirtyTo.setPosition(end);
                }
            }
            m_spacingTimer.start();
        });
        applyStyle();
    }
    Q_EMIT documentChanged();
}

QTextDocument *MarkdownEditor::textDocument() const
{
    return m_document ? m_document->textDocument() : nullptr;
}

int MarkdownEditor::cursorPosition() const
{
    return m_cursorPosition;
}

void MarkdownEditor::setCursorPosition(int position)
{
    if (position == m_cursorPosition) {
        return;
    }
    m_cursorPosition = position;
    syncCaretMarks();
    Q_EMIT cursorPositionChanged();
}

void MarkdownEditor::syncCaretMarks()
{
    QTextDocument *doc = textDocument();
    if (!doc || !m_highlighter) {
        return;
    }
    const QTextBlock block = doc->findBlock(m_cursorPosition);
    const int offset = block.isValid() ? m_cursorPosition - block.position() : -1;
    m_highlighter->editingBlock = block.isValid() ? block.blockNumber() : -1;
    m_highlighter->editingOffset = offset;
    // Only a line whose uncovered marks change is drawn again: most caret
    // moves change nothing at all.
    const QTextBlock old = m_caretLine.isNull() ? QTextBlock() : m_caretLine.block();
    if (old.isValid() && old != block) {
        const MarkdownBlockData *data = MarkdownBlockData::of(old);
        if (data && !data->shown.isEmpty()) {
            m_highlighter->rehighlightBlock(old);
        }
    }
    if (block.isValid()) {
        const MarkdownBlockData *data = MarkdownBlockData::of(block);
        if (!data || data->revealedAt(offset) != data->shown) {
            m_highlighter->rehighlightBlock(block);
        }
        if (!m_caretLine.isNull()) {
            m_caretLine.setPosition(block.position());
        }
    }
}

void MarkdownEditor::applyPendingSpacing()
{
    QTextDocument *doc = textDocument();
    if (!doc || !m_hasDirty) {
        return;
    }
    m_hasDirty = false;
    // A line's height depends on itself and the line above, so the pass
    // runs from the first changed line to the one after the last.
    const QTextBlock first = doc->findBlock(std::min(m_dirtyFrom.position(), m_dirtyTo.position()));
    QTextBlock last = doc->findBlock(std::max(m_dirtyFrom.position(), m_dirtyTo.position()));
    if (last.next().isValid()) {
        last = last.next();
    }
    m_spacing = true;
    MarkdownState::applySpacing(doc, m_scale, true, first, last);
    m_spacing = false;
}

QString MarkdownEditor::baseDir() const
{
    return m_baseDir;
}

void MarkdownEditor::setBaseDir(const QString &dir)
{
    if (dir == m_baseDir) {
        return;
    }
    m_baseDir = dir;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setInk(const QColor &value)
{
    if (m_ink == value) {
        return;
    }
    m_ink = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setInkMuted(const QColor &value)
{
    if (m_inkMuted == value) {
        return;
    }
    m_inkMuted = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setInkSubtle(const QColor &value)
{
    if (m_inkSubtle == value) {
        return;
    }
    m_inkSubtle = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setLink(const QColor &value)
{
    if (m_link == value) {
        return;
    }
    m_link = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setCodeFill(const QColor &value)
{
    if (m_codeFill == value) {
        return;
    }
    m_codeFill = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setFontFamily(const QString &value)
{
    if (m_fontFamily == value) {
        return;
    }
    m_fontFamily = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setScale(qreal value)
{
    if (m_scale == value) {
        return;
    }
    m_scale = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setMaxImageWidth(int value)
{
    if (m_maxImageWidth == value) {
        return;
    }
    m_maxImageWidth = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setHighlightFill(const QColor &value)
{
    if (m_highlightFill == value) {
        return;
    }
    m_highlightFill = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setFindFill(const QColor &value)
{
    if (m_findFill == value) {
        return;
    }
    m_findFill = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

void MarkdownEditor::setFindCurrentFill(const QColor &value)
{
    if (m_findCurrentFill == value) {
        return;
    }
    m_findCurrentFill = value;
    Q_EMIT styleChanged();
    m_styleTimer.start();
}

QString MarkdownEditor::findText() const
{
    return m_findText;
}

void MarkdownEditor::setFindText(const QString &text)
{
    if (text == m_findText) {
        return;
    }
    m_findText = text;
    if (m_highlighter) {
        m_highlighter->findText = text;
        m_highlighter->rehighlight();
    }
    Q_EMIT findChanged();
}

int MarkdownEditor::findCurrent() const
{
    return m_findCurrent;
}

void MarkdownEditor::setFindCurrent(int position)
{
    if (position == m_findCurrent) {
        return;
    }
    const int before = m_findCurrent;
    m_findCurrent = position;
    QTextDocument *doc = textDocument();
    if (m_highlighter && doc) {
        m_highlighter->findCurrent = position;
        if (!m_findText.isEmpty()) {
            const QTextBlock was = before >= 0 ? doc->findBlock(before) : QTextBlock();
            const QTextBlock now = position >= 0 ? doc->findBlock(position) : QTextBlock();
            if (was.isValid()) {
                m_highlighter->rehighlightBlock(was);
            }
            if (now.isValid() && now != was) {
                m_highlighter->rehighlightBlock(now);
            }
        }
    }
    Q_EMIT findChanged();
}

void MarkdownEditor::applyStyle()
{
    if (!m_highlighter) {
        return;
    }
    m_highlighter->ink = m_ink;
    m_highlighter->inkMuted = m_inkMuted;
    m_highlighter->inkSubtle = m_inkSubtle;
    m_highlighter->link = m_link;
    m_highlighter->codeFill = m_codeFill;
    m_highlighter->fontFamily = m_fontFamily;
    m_highlighter->monoFamily = QStringLiteral("monospace");
    m_highlighter->scale = m_scale;
    m_highlighter->baseDir = m_baseDir;
    m_highlighter->maxImageWidth = m_maxImageWidth;
    m_highlighter->highlightFill = m_highlightFill;
    m_highlighter->findFill = m_findFill;
    m_highlighter->findCurrentFill = m_findCurrentFill;
    m_highlighter->findText = m_findText;
    m_highlighter->findCurrent = m_findCurrent;
    m_highlighter->rehighlight();
    rebuildMarkers();
}

MarkerModel *MarkdownEditor::markers() const
{
    return m_markers;
}

MarkdownLine MarkdownEditor::lineAt(const QTextBlock &block) const
{
    const QTextBlock previous = block.previous();
    const int state = previous.isValid() && previous.userState() >= 0 ? previous.userState() : kNormal;
    int next = 0;
    return MarkdownState::analyse(block.text(), state, &next);
}

void MarkdownEditor::rebuildMarkers()
{
    // What each line holds was found when it was drawn, so this only reads
    // it back; the model then reports just the rows that changed.
    QList<MarkerModel::Entry> entries;
    QTextDocument *doc = textDocument();
    if (doc && m_highlighter) {
        for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
            const MarkdownBlockData *data = MarkdownBlockData::of(block);
            if (!data) {
                continue;
            }
            MarkerModel::Entry e;
            e.key = data->key;
            e.pos = block.position() + data->indent;
            e.block = block.blockNumber();
            if (data->kind == MarkdownLine::Check) {
                e.kind = QStringLiteral("check");
                e.checked = data->checked;
            } else if (data->kind == MarkdownLine::Bullet) {
                e.kind = QStringLiteral("bullet");
            } else if (data->kind == MarkdownLine::Image && data->imageHeight > 0) {
                e.kind = QStringLiteral("image");
                e.source = QUrl::fromLocalFile(data->imagePath).toString();
                e.imageWidth = data->imageWidth;
                e.imageHeight = data->imageHeight;
                e.line = block.text().trimmed();
            } else {
                continue;
            }
            entries.append(e);
        }
    }
    if (m_markers->update(entries)) {
        Q_EMIT markersChanged();
    }
    // An edit that left the caret where it was may still have moved the
    // marks around it.
    syncCaretMarks();
}

QString MarkdownEditor::text() const
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return {};
    }
    QString raw = doc->toRawText();
    raw.replace(QChar::ParagraphSeparator, u'\n');
    return raw;
}

void MarkdownEditor::setText(const QString &text)
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return;
    }
    if (m_highlighter) {
        m_highlighter->editingBlock = -1;
        m_highlighter->editingOffset = -1;
    }
    m_spacing = true;
    doc->setPlainText(text);
    MarkdownState::applySpacing(doc, m_scale, false);
    m_spacing = false;
    m_hasDirty = false;
    m_spacingTimer.stop();
    doc->clearUndoRedoStacks();
    rebuildMarkers();
}

int MarkdownEditor::cursorBlock() const
{
    return m_highlighter ? m_highlighter->editingBlock : -1;
}

int MarkdownEditor::clampCursor(int position, int previous) const
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return position;
    }
    const QTextBlock block = doc->findBlock(position);
    if (!block.isValid()) {
        return position;
    }
    const MarkdownLine line = lineAt(block);
    const bool hidesStart = line.kind == MarkdownLine::Check || line.kind == MarkdownLine::Bullet || line.kind == MarkdownLine::Continuation;
    const int contentStart = block.position() + line.contentStart;
    if (hidesStart && position < contentStart) {
        if (previous >= contentStart && position < previous && block.position() > 0) {
            return block.position() - 1;
        }
        return contentStart;
    }
    return position;
}

int MarkdownEditor::handleReturn(int position, bool shift)
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return -1;
    }
    const QTextBlock block = doc->findBlock(position);
    MarkdownLine line = lineAt(block);
    const QString text = block.text();
    const QString indent = text.left(line.indent);
    QTextCursor cursor(doc);
    cursor.setPosition(position);

    if (line.kind == MarkdownLine::Continuation) {
        // Enter under an item starts the next item of the same list.
        const QTextBlock previous = block.previous();
        const int state = previous.isValid() ? previous.userState() : kNormal;
        if (state < kListBase) {
            return -1;
        }
        line.kind = listStateKind(state);
        const QString itemIndent = QString(listStateDepth(state) * 2, u' ');
        const QString prefix = shift ? indent : itemIndent + (line.kind == MarkdownLine::Check ? QStringLiteral("- [ ] ") : QStringLiteral("- "));
        cursor.insertText(u'\n' + prefix);
        return cursor.position();
    }
    if (line.kind != MarkdownLine::Bullet && line.kind != MarkdownLine::Check && line.kind != MarkdownLine::Ordered) {
        return -1;
    }
    if (shift) {
        // A line under the item, lined up with its text.
        cursor.insertText(u'\n' + indent + QStringLiteral("  "));
        return cursor.position();
    }
    const QString content = text.mid(line.contentStart);
    if (content.trimmed().isEmpty() && position >= block.position() + line.contentStart) {
        // Enter on an empty item ends the list, with a blank line after it
        // so what comes next is not read as part of the last item.
        cursor.setPosition(block.position());
        cursor.setPosition(block.position() + text.size(), QTextCursor::KeepAnchor);
        cursor.insertText(line.depth > 0 ? QString() : QString(u'\n'));
        return cursor.position();
    }
    QString marker;
    if (line.kind == MarkdownLine::Check) {
        marker = QStringLiteral("- [ ] ");
    } else if (line.kind == MarkdownLine::Bullet) {
        marker = text.mid(line.indent, 1) + u' ';
    } else {
        const auto m = re(kOrderedPattern).match(text);
        marker = QString::number(m.captured(2).toInt() + 1) + m.captured(3) + u' ';
    }
    cursor.insertText(u'\n' + indent + marker);
    return cursor.position();
}

int MarkdownEditor::handleBackspace(int position)
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return -1;
    }
    const QTextBlock block = doc->findBlock(position);
    const MarkdownLine line = lineAt(block);
    const int contentStart = block.position() + line.contentStart;
    if (position != contentStart) {
        return -1;
    }
    QTextCursor cursor(doc);
    if (line.kind == MarkdownLine::Check || line.kind == MarkdownLine::Bullet || line.kind == MarkdownLine::Ordered) {
        // Backspace at the start of an item's text takes the box or bullet
        // away and leaves the words.
        cursor.setPosition(block.position() + line.indent);
        cursor.setPosition(contentStart, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        return cursor.position();
    }
    if (line.kind == MarkdownLine::Heading) {
        // The marks are hidden, so Backspace before the first word makes
        // the heading plain text rather than eating a space nobody sees.
        cursor.setPosition(block.position());
        cursor.setPosition(contentStart, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        return cursor.position();
    }
    if (line.kind == MarkdownLine::Continuation && block.previous().isValid()) {
        cursor.setPosition(block.previous().position() + block.previous().length() - 1);
        cursor.setPosition(contentStart, QTextCursor::KeepAnchor);
        cursor.insertText(QStringLiteral(" "));
        return cursor.position() - 1;
    }
    return -1;
}

int MarkdownEditor::handleTab(int position, bool back)
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return -1;
    }
    const QTextBlock block = doc->findBlock(position);
    const MarkdownLine line = lineAt(block);
    if (line.kind != MarkdownLine::Check && line.kind != MarkdownLine::Bullet && line.kind != MarkdownLine::Ordered) {
        return -1;
    }
    QTextCursor cursor(doc);
    cursor.setPosition(block.position());
    if (back) {
        const int remove = std::min(2, line.indent);
        if (remove == 0) {
            return position;
        }
        cursor.setPosition(block.position() + remove, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        return std::max(block.position(), position - remove);
    }
    cursor.insertText(QStringLiteral("  "));
    return position + 2;
}

void MarkdownEditor::toggleCheck(int markerPosition)
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return;
    }
    const QTextBlock block = doc->findBlock(markerPosition);
    const MarkdownLine line = lineAt(block);
    if (line.kind != MarkdownLine::Check) {
        return;
    }
    const int box = block.text().indexOf(u'[', line.indent);
    if (box < 0) {
        return;
    }
    QTextCursor cursor(doc);
    cursor.setPosition(block.position() + box + 1);
    cursor.setPosition(block.position() + box + 2, QTextCursor::KeepAnchor);
    cursor.insertText(line.checked ? QStringLiteral(" ") : QStringLiteral("x"));
}

int MarkdownEditor::toggleHeading(int position)
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return position;
    }
    const QTextBlock block = doc->findBlock(position);
    const MarkdownLine line = lineAt(block);
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    const int offset = position - block.position();
    int shift = 0;
    // The title is the note's only first-level heading, so the button goes
    // from a heading to a subheading to plain text.
    if (line.kind == MarkdownLine::Heading) {
        cursor.setPosition(block.position());
        cursor.setPosition(block.position() + line.contentStart, QTextCursor::KeepAnchor);
        if (line.level < 3) {
            cursor.insertText(QStringLiteral("### "));
            shift = 4 - line.contentStart;
        } else {
            cursor.removeSelectedText();
            shift = -line.contentStart;
        }
    } else {
        int strip = 0;
        if (line.kind == MarkdownLine::Check || line.kind == MarkdownLine::Bullet || line.kind == MarkdownLine::Ordered || line.kind == MarkdownLine::Quote) {
            strip = line.contentStart;
        }
        cursor.setPosition(block.position());
        cursor.setPosition(block.position() + strip, QTextCursor::KeepAnchor);
        cursor.insertText(QStringLiteral("## "));
        shift = 3 - strip;
    }
    cursor.endEditBlock();
    return std::max(block.position(), block.position() + offset + shift);
}

QVariantMap MarkdownEditor::toggleList(int start, int end, const QString &kind)
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return {};
    }
    const bool check = kind == u"check";
    const bool ordered = kind == u"ordered";
    const MarkdownLine::Kind want = check ? MarkdownLine::Check : ordered ? MarkdownLine::Ordered : MarkdownLine::Bullet;
    QTextBlock first = doc->findBlock(std::min(start, end));
    const QTextBlock last = doc->findBlock(std::max(start, end));
    const bool single = first == last;
    bool all = true;
    for (QTextBlock b = first; b.isValid(); b = b.next()) {
        const MarkdownLine line = lineAt(b);
        if (line.kind != MarkdownLine::Blank || single) {
            all = all && line.kind == want;
        }
        if (b == last) {
            break;
        }
    }
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    int delta = 0;
    int firstDelta = 0;
    // A numbered list goes on from the item just above it, as Word's does.
    int number = 1;
    if (ordered && first.previous().isValid() && lineAt(first.previous()).kind == MarkdownLine::Ordered) {
        number = lineAt(first.previous()).level + 1;
    }
    for (QTextBlock b = first; b.isValid(); b = b.next()) {
        const MarkdownLine line = lineAt(b);
        const bool isLast = b == last;
        if (line.kind == MarkdownLine::Blank && !single) {
            if (isLast) {
                break;
            }
            continue;
        }
        int strip = 0;
        if (line.kind == MarkdownLine::Check || line.kind == MarkdownLine::Bullet || line.kind == MarkdownLine::Ordered) {
            strip = line.contentStart - line.indent;
        }
        const QString marker = all ? QString() : check ? QStringLiteral("- [ ] ") : ordered ? QString::number(number++) + QStringLiteral(". ") : QStringLiteral("- ");
        cursor.setPosition(b.position() + line.indent);
        cursor.setPosition(b.position() + line.indent + strip, QTextCursor::KeepAnchor);
        cursor.insertText(marker);
        const int change = int(marker.size()) - strip;
        if (b == first) {
            firstDelta = change;
        }
        delta += change;
        if (isLast) {
            break;
        }
    }
    cursor.endEditBlock();
    const int from = std::max(first.position(), std::min(start, end) + firstDelta);
    return {{QStringLiteral("start"), from}, {QStringLiteral("end"), std::max(start, end) + delta}};
}

QVariantMap MarkdownEditor::wrap(int start, int end, const QString &open, const QString &close)
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return {};
    }
    const int a = std::min(start, end);
    const int b = std::max(start, end);
    QTextCursor cursor(doc);
    if (a == b) {
        static const QHash<QString, MarkdownBlockData::SpanKind> kinds{
            {QStringLiteral("**"), MarkdownBlockData::Bold},
            {QStringLiteral("*"), MarkdownBlockData::Italic},
            {QStringLiteral("~~"), MarkdownBlockData::Strike},
            {QStringLiteral("=="), MarkdownBlockData::Highlight},
            {QStringLiteral("<u>"), MarkdownBlockData::Underline},
        };
        const QTextBlock block = doc->findBlock(a);
        const MarkdownBlockData *data = MarkdownBlockData::of(block);
        const auto kind = kinds.constFind(open);
        const int offset = a - block.position();
        if (data && kind != kinds.constEnd()) {
            for (const MarkdownBlockData::Span &span : data->spans) {
                if (span.kind != *kind || offset < span.from + span.open || offset > span.to - span.close) {
                    continue;
                }
                const int at = block.position();
                cursor.beginEditBlock();
                cursor.setPosition(at + span.to - span.close);
                cursor.setPosition(at + span.to, QTextCursor::KeepAnchor);
                cursor.removeSelectedText();
                cursor.setPosition(at + span.from);
                cursor.setPosition(at + span.from + span.open, QTextCursor::KeepAnchor);
                cursor.removeSelectedText();
                cursor.endEditBlock();
                return {{QStringLiteral("start"), a - span.open}, {QStringLiteral("end"), a - span.open}};
            }
        }
    }
    const QString all = text();
    cursor.beginEditBlock();
    QVariantMap result;
    if (a >= open.size() && all.mid(a - open.size(), open.size()) == open && all.mid(b, close.size()) == close) {
        cursor.setPosition(b);
        cursor.setPosition(b + int(close.size()), QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        cursor.setPosition(a - int(open.size()));
        cursor.setPosition(a, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        result = {{QStringLiteral("start"), a - int(open.size())}, {QStringLiteral("end"), b - int(open.size())}};
    } else {
        cursor.setPosition(b);
        cursor.insertText(close);
        cursor.setPosition(a);
        cursor.insertText(open);
        result = {{QStringLiteral("start"), a + int(open.size())}, {QStringLiteral("end"), b + int(open.size())}};
    }
    cursor.endEditBlock();
    return result;
}

QVariantMap MarkdownEditor::insertLink(int start, int end)
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return {};
    }
    const int a = std::min(start, end);
    const int b = std::max(start, end);
    QString words = text().mid(a, b - a);
    QString address = QStringLiteral("https://");
    if (re(R"(^https?://\S+$)").match(words).hasMatch()) {
        address = words;
    }
    if (words.isEmpty()) {
        words = tr("link");
    }
    QTextCursor cursor(doc);
    cursor.setPosition(a);
    cursor.setPosition(b, QTextCursor::KeepAnchor);
    cursor.insertText(u'[' + words + QStringLiteral("](") + address + u')');
    const int addressStart = a + int(words.size()) + 3;
    return {{QStringLiteral("start"), addressStart}, {QStringLiteral("end"), addressStart + int(address.size())}};
}

int MarkdownEditor::insertTable(int position)
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return position;
    }
    const QTextBlock block = doc->findBlock(position);
    QTextCursor cursor(doc);
    QString table = tr("| Column 1 | Column 2 | Column 3 |") + QStringLiteral("\n| --- | --- | --- |\n|  |  |  |");
    if (block.text().trimmed().isEmpty()) {
        cursor.setPosition(block.position());
        cursor.setPosition(block.position() + block.length() - 1, QTextCursor::KeepAnchor);
    } else {
        cursor.setPosition(block.position() + block.length() - 1);
        table.prepend(QStringLiteral("\n\n"));
    }
    const int start = cursor.selectionStart();
    cursor.insertText(table);
    return start + int(table.lastIndexOf(QStringLiteral("|  |"))) + 2;
}

QString MarkdownEditor::copyIntoNote(const QString &source) const
{
    const QFileInfo from(source);
    const QDir folder(m_baseDir + QStringLiteral("/Images"));
    folder.mkpath(QStringLiteral("."));
    QString target = folder.filePath(from.fileName());
    for (int i = 2; QFileInfo::exists(target); ++i) {
        if (QFileInfo(target).size() == from.size() && QFileInfo(target).absoluteFilePath() != from.absoluteFilePath()) {
            QFile a(target);
            QFile b(source);
            if (a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly) && a.readAll() == b.readAll()) {
                break;
            }
        }
        target = folder.filePath(from.completeBaseName() + u' ' + QString::number(i) + u'.' + from.suffix());
    }
    if (!QFileInfo::exists(target) && !QFile::copy(source, target)) {
        return {};
    }
    return target;
}

int MarkdownEditor::insertImageLine(int position, const QString &target, const QString &alt)
{
    QTextDocument *doc = textDocument();
    const QString name = QFileInfo(target).fileName();
    const QString link = QStringLiteral("Images/") + QString::fromUtf8(QUrl::toPercentEncoding(name));
    const QString line = QStringLiteral("![") + alt + QStringLiteral("](") + link + u')';
    const QTextBlock block = doc->findBlock(position);
    QTextCursor cursor(doc);
    if (block.text().trimmed().isEmpty()) {
        cursor.setPosition(block.position());
        cursor.setPosition(block.position() + block.length() - 1, QTextCursor::KeepAnchor);
        cursor.insertText(line + u'\n');
    } else {
        cursor.setPosition(block.position() + block.length() - 1);
        cursor.insertText(u'\n' + line + u'\n');
    }
    return cursor.position();
}

int MarkdownEditor::insertImage(int position, const QUrl &file)
{
    QTextDocument *doc = textDocument();
    const QString source = file.toLocalFile();
    if (!doc || m_baseDir.isEmpty() || !QFileInfo(source).isFile()) {
        return -1;
    }
    const QString target = copyIntoNote(source);
    if (target.isEmpty()) {
        return -1;
    }
    return insertImageLine(position, target, QFileInfo(source).completeBaseName());
}

namespace
{
QString markdownFromHtml(const QString &html);
}

bool MarkdownEditor::clipboardHasFormatting() const
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    return mime && (mime->hasHtml() || mime->hasImage() || mime->hasUrls());
}

int MarkdownEditor::paste(int start, int end, bool plain)
{
    QTextDocument *doc = textDocument();
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!doc || !mime) {
        return -1;
    }
    const int a = std::min(start, end);
    const int b = std::max(start, end);
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    cursor.setPosition(a);
    cursor.setPosition(b, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    int to = -1;
    const QString html = !plain && mime->hasHtml() ? markdownFromHtml(mime->html()) : QString();
    if (!plain && html.trimmed().isEmpty() && !m_baseDir.isEmpty()) {
        // Pictures copied in Files come as their files.
        QList<QUrl> pictures;
        for (const QUrl &url : mime->urls()) {
            if (url.isLocalFile() && re(R"(\.(png|jpe?g|gif|webp|bmp|svg)$)").match(url.toLocalFile().toLower()).hasMatch()) {
                pictures.append(url);
            }
        }
        if (!pictures.isEmpty()) {
            int at = a;
            for (const QUrl &url : std::as_const(pictures)) {
                const int next = insertImage(at, url);
                if (next >= 0) {
                    at = to = next;
                }
            }
        } else if (mime->hasImage()) {
            // A copied picture (Copy image in a browser, a screenshot) is
            // saved beside the note, named by when it was pasted.
            const QImage image = qvariant_cast<QImage>(mime->imageData());
            if (!image.isNull()) {
                const QDir folder(m_baseDir + QStringLiteral("/Images"));
                folder.mkpath(QStringLiteral("."));
                // The Picture button's own word, already translated.
                const QString stem = QCoreApplication::translate("EditorPane", "Picture") + u' ' + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH.mm.ss"));
                QString target = folder.filePath(stem + QStringLiteral(".png"));
                for (int i = 2; QFileInfo::exists(target); ++i) {
                    target = folder.filePath(stem + u' ' + QString::number(i) + QStringLiteral(".png"));
                }
                if (image.save(target, "PNG")) {
                    to = insertImageLine(a, target, QFileInfo(target).completeBaseName());
                }
            }
        }
    }
    if (to < 0) {
        QString insert = html.trimmed().isEmpty() ? mime->text() : html;
        insert.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
        if (!insert.isEmpty()) {
            cursor.setPosition(a);
            cursor.insertText(insert);
            to = cursor.position();
        }
    }
    cursor.endEditBlock();
    return to < 0 && a != b ? a : to;
}

QString MarkdownEditor::linkAt(int position) const
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return {};
    }
    const QTextBlock block = doc->findBlock(position);
    const QString text = block.text();
    const int offset = position - block.position();
    auto it = re(R"(\[([^\]]*)\]\(<?([^)>\s]*)>?[^)]*\)|https?://[^\s<>()]+)").globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        if (offset < m.capturedStart(0) || offset > m.capturedEnd(0)) {
            continue;
        }
        const QString address = m.captured(2).isEmpty() ? m.captured(0) : m.captured(2);
        if (address.contains(QStringLiteral("://")) || address.startsWith(QStringLiteral("mailto:"))) {
            return address;
        }
        if (!m_baseDir.isEmpty()) {
            return QUrl::fromLocalFile(QDir(m_baseDir).absoluteFilePath(QUrl::fromPercentEncoding(address.toUtf8()))).toString();
        }
    }
    return {};
}

QString MarkdownEditor::lineKind(int position) const
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return {};
    }
    switch (lineAt(doc->findBlock(position)).kind) {
    case MarkdownLine::Heading:
        return QStringLiteral("heading");
    case MarkdownLine::Bullet:
        return QStringLiteral("bullet");
    case MarkdownLine::Check:
        return QStringLiteral("check");
    case MarkdownLine::Ordered:
        return QStringLiteral("ordered");
    default:
        return {};
    }
}

QStringList MarkdownEditor::formatsAt(int position) const
{
    QTextDocument *doc = textDocument();
    if (!doc) {
        return {};
    }
    const QTextBlock block = doc->findBlock(position);
    const MarkdownBlockData *data = MarkdownBlockData::of(block);
    if (!data) {
        return {};
    }
    const int offset = position - block.position();
    QStringList on;
    for (const MarkdownBlockData::Span &span : data->spans) {
        if (offset < span.from + span.open || offset > span.to - span.close) {
            continue;
        }
        QString name;
        switch (span.kind) {
        case MarkdownBlockData::Bold:
            name = QStringLiteral("bold");
            break;
        case MarkdownBlockData::Italic:
            name = QStringLiteral("italic");
            break;
        case MarkdownBlockData::Underline:
            name = QStringLiteral("underline");
            break;
        case MarkdownBlockData::Strike:
            name = QStringLiteral("strike");
            break;
        case MarkdownBlockData::Highlight:
            name = QStringLiteral("highlight");
            break;
        default:
            continue;
        }
        if (!on.contains(name)) {
            on.append(name);
        }
    }
    return on;
}

void MarkdownEditor::undo()
{
    if (QTextDocument *doc = textDocument()) {
        m_spacing = true;
        doc->undo();
        m_spacing = false;
        m_hasDirty = false;
        m_spacingTimer.stop();
    }
}

void MarkdownEditor::redo()
{
    if (QTextDocument *doc = textDocument()) {
        m_spacing = true;
        doc->redo();
        m_spacing = false;
        m_hasDirty = false;
        m_spacingTimer.stop();
    }
}

namespace
{
// Inline text of one block as Notes writes it: **bold**, *italic*,
// <u>underline</u>, ~~strike~~, `code` and [links](address). Spaces stay
// outside the marks, where Markdown needs them.
QString inlineMarkdown(const QTextBlock &block, bool *formatted)
{
    QString out;
    for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid()) {
            continue;
        }
        const QTextCharFormat format = fragment.charFormat();
        QString text = fragment.text();
        text.remove(QChar::ObjectReplacementCharacter);
        text.replace(QChar::LineSeparator, u'\n').replace(QChar::Nbsp, u' ');
        if (text.isEmpty()) {
            continue;
        }
        qsizetype lead = 0;
        while (lead < text.size() && text[lead].isSpace()) {
            ++lead;
        }
        qsizetype tail = text.size();
        while (tail > lead && text[tail - 1].isSpace()) {
            --tail;
        }
        if (tail <= lead) {
            out += text;
            continue;
        }
        QString core = text.mid(lead, tail - lead);
        const bool link = format.isAnchor() && !format.anchorHref().isEmpty() && !format.anchorHref().startsWith(u'#');
        if (format.fontFixedPitch() || format.fontFamilies().toStringList().contains(QStringLiteral("monospace"))) {
            core = u'`' + core + u'`';
        } else {
            if (format.fontStrikeOut()) {
                core = QStringLiteral("~~") + core + QStringLiteral("~~");
            }
            if (format.fontUnderline() && !link) {
                core = QStringLiteral("<u>") + core + QStringLiteral("</u>");
            }
            if (format.fontItalic()) {
                core = u'*' + core + u'*';
            }
            if (format.fontWeight() >= QFont::DemiBold) {
                core = QStringLiteral("**") + core + QStringLiteral("**");
            }
        }
        if (link) {
            core = u'[' + core + QStringLiteral("](") + format.anchorHref() + u')';
        }
        if (core.size() != tail - lead) {
            *formatted = true;
        }
        out += text.left(lead) + core + text.mid(tail);
    }
    // Two runs of the same emphasis side by side read as one.
    for (const char *mark : {"**", "~~"}) {
        const QString pair = QString::fromLatin1(mark) + QString::fromLatin1(mark);
        out.remove(pair);
    }
    return out;
}

// Formatted text from the clipboard (a web page, Word, Mail) as Notes'
// own Markdown: headings, lists, quotes, tables and inline emphasis. Qt's
// toMarkdown wraps lines at 80 columns, which would break every pasted
// paragraph into short lines here, so the document is walked instead.
// Empty when there is no formatting to keep: text copied in Notes itself
// comes with HTML too, and its plain text keeps its lines exactly.
QString markdownFromHtml(const QString &html)
{
    QTextDocument doc;
    doc.setHtml(html);
    bool formatted = false;
    QStringList lines;
    bool lastWasItem = false;
    QSet<QTextTable *> tablesDone;
    auto separate = [&](bool item) {
        if (!lines.isEmpty() && !(item && lastWasItem) && !lines.last().isEmpty()) {
            lines.append(QString());
        }
        lastWasItem = item;
    };
    for (QTextBlock block = doc.begin(); block.isValid(); block = block.next()) {
        QTextCursor at(block);
        if (QTextTable *table = at.currentTable()) {
            if (tablesDone.contains(table)) {
                continue;
            }
            tablesDone.insert(table);
            formatted = true;
            separate(false);
            for (int r = 0; r < table->rows(); ++r) {
                QStringList cells;
                for (int c = 0; c < table->columns(); ++c) {
                    const QTextTableCell cell = table->cellAt(r, c);
                    QStringList parts;
                    for (QTextFrame::iterator it = cell.begin(); !it.atEnd(); ++it) {
                        if (it.currentBlock().isValid()) {
                            parts.append(inlineMarkdown(it.currentBlock(), &formatted).simplified());
                        }
                    }
                    cells.append(parts.join(u' ').replace(u'|', QStringLiteral("\\|")));
                }
                lines.append(QStringLiteral("| ") + cells.join(QStringLiteral(" | ")) + QStringLiteral(" |"));
                if (r == 0) {
                    lines.append(QStringLiteral("|") + QStringLiteral(" --- |").repeated(table->columns()));
                }
            }
            continue;
        }
        const QString text = inlineMarkdown(block, &formatted);
        if (text.trimmed().isEmpty()) {
            continue;
        }
        const QTextBlockFormat format = block.blockFormat();
        if (QTextList *list = block.textList()) {
            formatted = true;
            separate(true);
            const QTextListFormat lf = list->format();
            const QString indent(std::max(0, lf.indent() - 1) * 2, u' ');
            const bool numbered = lf.style() == QTextListFormat::ListDecimal || lf.style() == QTextListFormat::ListLowerAlpha || lf.style() == QTextListFormat::ListUpperAlpha
                || lf.style() == QTextListFormat::ListLowerRoman || lf.style() == QTextListFormat::ListUpperRoman;
            QString marker = numbered ? QString::number(list->itemNumber(block) + 1) + QStringLiteral(". ") : QStringLiteral("- ");
            if (format.marker() == QTextBlockFormat::MarkerType::Checked) {
                marker = QStringLiteral("- [x] ");
            } else if (format.marker() == QTextBlockFormat::MarkerType::Unchecked) {
                marker = QStringLiteral("- [ ] ");
            }
            const QStringList parts = text.split(u'\n');
            lines.append(indent + marker + parts.first().trimmed());
            for (qsizetype i = 1; i < parts.size(); ++i) {
                lines.append(indent + QStringLiteral("  ") + parts[i].trimmed());
            }
            continue;
        }
        separate(false);
        QString prefix;
        if (format.headingLevel() > 0) {
            prefix = QString(std::min(format.headingLevel(), 6), u'#') + u' ';
        } else if (format.hasProperty(QTextFormat::BlockQuoteLevel) && format.intProperty(QTextFormat::BlockQuoteLevel) > 0) {
            prefix = QStringLiteral("> ");
        }
        formatted = formatted || !prefix.isEmpty();
        const QStringList parts = text.split(u'\n');
        for (const QString &part : parts) {
            QString line = part;
            if (format.headingLevel() > 0) {
                // A heading's own weight is not emphasis.
                line.remove(QStringLiteral("**"));
            }
            lines.append(prefix + line.trimmed());
        }
    }
    // A single fragment (a few words from a page) goes in where the caret
    // is, without lines of its own.
    return formatted ? lines.join(u'\n') : QString();
}
}
