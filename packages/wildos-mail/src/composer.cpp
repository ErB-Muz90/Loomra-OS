#include "composer.h"
#include "formats.h"

#include <QTextDocumentFragment>
#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSettings>
#include <QTime>
#include <QUrl>
#include <QUuid>

#include <camel/camel.h>

#include "mailengine.h"

namespace
{
QString str(const gchar *s)
{
    return s ? QString::fromUtf8(s) : QString();
}

CamelMimePart *textPart(const QString &text, const char *subtype)
{
    CamelMimePart *part = camel_mime_part_new();
    const QByteArray bytes = text.toUtf8();
    const QByteArray type = QByteArray("text/") + subtype + "; charset=utf-8";
    camel_mime_part_set_content(part, bytes.constData(), bytes.size(), type.constData());
    camel_mime_part_set_encoding(part, CAMEL_TRANSFER_ENCODING_QUOTEDPRINTABLE);
    return part;
}

CamelInternetAddress *addresses(const QString &text)
{
    CamelInternetAddress *list = camel_internet_address_new();
    if (!text.trimmed().isEmpty()) {
        camel_address_unformat(CAMEL_ADDRESS(list), text.toUtf8().constData());
    }
    return list;
}

bool validAddresses(const QString &text, QString *bad)
{
    static const QRegularExpression email(QStringLiteral(R"(^[^@\s<>]+@[^@\s<>]+\.[^@\s<>]+$)"));
    CamelInternetAddress *list = addresses(text);
    bool ok = true;
    for (int i = 0; i < camel_address_length(CAMEL_ADDRESS(list)); ++i) {
        const gchar *a = nullptr;
        camel_internet_address_get(list, i, nullptr, &a);
        if (!email.match(str(a)).hasMatch()) {
            *bad = str(a);
            ok = false;
            break;
        }
    }
    g_object_unref(list);
    return ok;
}

// Photos lose everything but the picture: where they were taken, the camera
// and when. The picture is drawn the right way up first, since the rotation
// lives in the same data.
QByteArray cleanPhoto(const QByteArray &data, const QByteArray &format, const QByteArray &readFormat = {})
{
    QBuffer in;
    in.setData(data);
    in.open(QIODevice::ReadOnly);
    QImageReader reader(&in, readFormat.isEmpty() ? format : readFormat);
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    if (image.isNull()) {
        return {};
    }
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, format);
    writer.setQuality(92);
    return writer.write(image) ? out : QByteArray();
}

QString quoteHtml(const QString &header, const QString &quote)
{
    if (quote.isEmpty()) {
        return {};
    }
    QString body = quote.toHtmlEscaped();
    body.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    QString head = header.toHtmlEscaped();
    head.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    return QStringLiteral("<br><div>%1</div><blockquote style=\"margin:0 0 0 4px;padding-left:12px;border-left:2px solid #c3c8d4;color:#5c5e62\">%2</blockquote>")
        .arg(head, body);
}

QString quotePlain(const QString &header, const QString &quote)
{
    if (quote.isEmpty()) {
        return {};
    }
    QString out = QStringLiteral("\n\n") + header + QLatin1Char('\n');
    for (const QString &line : quote.split(QLatin1Char('\n'))) {
        out += QStringLiteral("> ") + line + QLatin1Char('\n');
    }
    return out;
}
}

Composer::Composer(QObject *parent)
    : QObject(parent)
{
    m_draftTimer.setSingleShot(true);
    m_draftTimer.setInterval(2000);
    connect(&m_draftTimer, &QTimer::timeout, this, &Composer::saveDraft);
}

QVariantList Composer::attachments() const
{
    QVariantList list;
    for (int i = 0; i < m_attachments.size(); ++i) {
        const Attachment &a = m_attachments[i];
        list.append(QVariantMap{{QStringLiteral("name"), a.name},
                                {QStringLiteral("size"), QLocale().formattedDataSize(a.data.size(), 0, QLocale::DataSizeTraditionalFormat)},
                                {QStringLiteral("type"), a.mimeType},
                                {QStringLiteral("photo"), a.photoCleaned},
                                {QStringLiteral("uncleaned"), a.photoUncleaned},
                                {QStringLiteral("index"), i}});
    }
    return list;
}

void Composer::start(const QVariantMap &data)
{
    m_accountId = data.value(QStringLiteral("accountId")).toString();
    if (m_accountId.isEmpty()) {
        m_accountId = MailEngine::instance()->defaultAccount();
    }
    m_fromAddress = data.value(QStringLiteral("from")).toString();
    m_replyTo.clear();
    m_importance.clear();
    m_readReceipt = false;
    m_deliveryReceipt = false;
    m_to = data.value(QStringLiteral("to")).toStringList().join(QStringLiteral(", "));
    m_cc = data.value(QStringLiteral("cc")).toStringList().join(QStringLiteral(", "));
    m_bcc.clear();
    m_subject = data.value(QStringLiteral("subject")).toString();
    m_quoteHeader = data.value(QStringLiteral("quoteHeader")).toString();
    m_quote = data.value(QStringLiteral("quote")).toString();
    m_inReplyTo = data.value(QStringLiteral("inReplyTo")).toString();
    m_references = data.value(QStringLiteral("references")).toString();
    m_calendarReply = data.value(QStringLiteral("calendarReply")).toString();
    m_bodyHtml.clear();
    m_bodyText.clear();
    m_attachments.clear();
    m_draftUid.clear();
    m_savedAt.clear();
    m_handedTo.clear();
    m_finished = std::make_shared<bool>(false);
    m_dirty = false;
    m_started = true;
    if (data.value(QStringLiteral("draft")).toBool()) {
        // A draft carried on: its own words, signature and quote already in
        // them, and saving or sending replaces it in Drafts.
        m_bcc = data.value(QStringLiteral("bcc")).toString();
        m_replyTo = data.value(QStringLiteral("replyTo")).toString();
        const QString importance = data.value(QStringLiteral("importance")).toString();
        m_importance = importance == QLatin1String("high") || importance == QLatin1String("low") ? importance : QString();
        m_bodyHtml = data.value(QStringLiteral("body")).toString();
        m_bodyText = data.value(QStringLiteral("plain")).toString();
        m_draftUid = data.value(QStringLiteral("draftUid")).toString();
        for (const QVariant &v : data.value(QStringLiteral("files")).toList()) {
            const QVariantMap f = v.toMap();
            Attachment a;
            a.name = f.value(QStringLiteral("name")).toString();
            a.mimeType = f.value(QStringLiteral("mimeType")).toString();
            a.data = f.value(QStringLiteral("data")).toByteArray();
            m_attachments.append(a);
        }
        Q_EMIT changed();
        Q_EMIT attachmentsChanged();
        Q_EMIT savedAtChanged();
        return;
    }
    // The account's signature for a new message, or for a reply or forward.
    const bool reply = !m_inReplyTo.isEmpty() || !m_quote.isEmpty();
    const QString signature = MailEngine::instance()->signatureFor(m_accountId, reply);
    if (!signature.trimmed().isEmpty()) {
        m_bodyHtml = QStringLiteral("<p></p><p></p>") + signature;
        m_bodyText = QStringLiteral("\n\n") + QTextDocumentFragment::fromHtml(signature).toPlainText();
    }
    Q_EMIT changed();
    Q_EMIT attachmentsChanged();
    Q_EMIT savedAtChanged();
}

void Composer::addAttachment(const QUrl &url)
{
    QFile file(url.toLocalFile());
    if (!file.open(QIODevice::ReadOnly)) {
        Q_EMIT problem(tr("That file couldn't be opened."));
        return;
    }
    if (file.size() > 25 * 1024 * 1024) {
        Q_EMIT problem(tr("That file is over 25 MB, more than most email providers accept."));
        return;
    }
    Attachment a;
    a.name = QFileInfo(file).fileName();
    a.mimeType = QMimeDatabase().mimeTypeForFile(file.fileName()).name();
    a.data = file.readAll();
    QByteArray format;
    if (a.mimeType == QLatin1String("image/jpeg")) {
        format = "jpeg";
    } else if (a.mimeType == QLatin1String("image/png")) {
        format = "png";
    } else if (a.mimeType == QLatin1String("image/webp")) {
        format = "webp";
    }
    if (!format.isEmpty()) {
        const QByteArray clean = cleanPhoto(a.data, format);
        if (!clean.isEmpty()) {
            a.data = clean;
            a.photoCleaned = true;
        }
    } else if (a.mimeType.startsWith(QLatin1String("image/")) && a.mimeType != QLatin1String("image/gif") && a.mimeType != QLatin1String("image/svg+xml")) {
        // Other photo formats (HEIC from iPhones, TIFF, RAW) go as JPEG, the
        // one way to be sure their location goes too.
        const QByteArray clean = cleanPhoto(a.data, "jpeg", QByteArray());
        if (!clean.isEmpty()) {
            a.data = clean;
            a.mimeType = QStringLiteral("image/jpeg");
            a.name = QFileInfo(a.name).completeBaseName() + QStringLiteral(".jpg");
            a.photoCleaned = true;
        }
    }
    a.photoUncleaned = a.mimeType.startsWith(QLatin1String("image/")) && !a.photoCleaned && a.mimeType != QLatin1String("image/gif")
        && a.mimeType != QLatin1String("image/svg+xml");
    m_attachments.append(a);
    Q_EMIT attachmentsChanged();
    touch();
}

void Composer::removeAttachment(int index)
{
    if (index >= 0 && index < m_attachments.size()) {
        m_attachments.removeAt(index);
        Q_EMIT attachmentsChanged();
        touch();
    }
}

void Composer::flushDraft()
{
    m_draftTimer.stop();
    if (m_dirty) {
        saveDraft();
    }
}

void Composer::takeOver(Composer *from)
{
    if (!from || from == this) {
        return;
    }
    m_draftTimer.stop();
    m_accountId = from->m_accountId;
    m_fromAddress = from->m_fromAddress;
    m_replyTo = from->m_replyTo;
    m_importance = from->m_importance;
    m_readReceipt = from->m_readReceipt;
    m_deliveryReceipt = from->m_deliveryReceipt;
    m_to = from->m_to;
    m_cc = from->m_cc;
    m_bcc = from->m_bcc;
    m_subject = from->m_subject;
    m_bodyHtml = from->m_bodyHtml;
    m_bodyText = from->m_bodyText;
    m_quoteHeader = from->m_quoteHeader;
    m_quote = from->m_quote;
    m_inReplyTo = from->m_inReplyTo;
    m_references = from->m_references;
    m_calendarReply = from->m_calendarReply;
    m_autoReply = from->m_autoReply;
    m_attachments = from->m_attachments;
    m_draftUid = from->m_draftUid;
    m_savedAt = from->m_savedAt;
    m_handedTo.clear();
    m_started = from->m_started;
    m_dirty = from->m_dirty;
    from->m_dirty = false;
    const bool pending = from->m_draftTimer.isActive();
    from->m_draftTimer.stop();
    from->m_started = false;
    from->m_draftUid.clear();
    from->m_handedTo = this;
    if (pending) {
        m_draftTimer.start();
    }
    Q_EMIT changed();
    Q_EMIT attachmentsChanged();
    Q_EMIT savedAtChanged();
}

void Composer::touch()
{
    if (m_started && !m_sending) {
        m_dirty = true;
        m_draftTimer.start();
    }
}

QByteArray Composer::build(bool draft, int *cleanedPhotos) const
{
    const Account *account = MailEngine::instance()->accountData(m_accountId);
    CamelMimeMessage *message = camel_mime_message_new();
    CamelInternetAddress *from = camel_internet_address_new();
    if (!m_fromAddress.trimmed().isEmpty() && account && MailEngine::instance()->fromAddresses(m_accountId).contains(m_fromAddress)) {
        camel_address_unformat(CAMEL_ADDRESS(from), m_fromAddress.toUtf8().constData());
    } else if (account) {
        camel_internet_address_add(from, account->fullName.toUtf8().constData(), account->email.toUtf8().constData());
    }
    camel_mime_message_set_from(message, from);
    if (!m_replyTo.trimmed().isEmpty()) {
        CamelInternetAddress *replyTo = addresses(m_replyTo);
        camel_mime_message_set_reply_to(message, replyTo);
        g_object_unref(replyTo);
    }
    // Read and delivery receipts go back to the address sending.
    gchar *self = camel_address_encode(CAMEL_ADDRESS(from));
    if (m_readReceipt && self) {
        camel_medium_set_header(CAMEL_MEDIUM(message), "Disposition-Notification-To", self);
    }
    if (m_deliveryReceipt && self) {
        camel_medium_set_header(CAMEL_MEDIUM(message), "Return-Receipt-To", self);
    }
    g_free(self);
    g_object_unref(from);
    // Importance as Outlook writes it, and the older X-Priority others read.
    if (m_importance == QLatin1String("high")) {
        camel_medium_set_header(CAMEL_MEDIUM(message), "Importance", "high");
        camel_medium_set_header(CAMEL_MEDIUM(message), "X-Priority", "1");
    } else if (m_importance == QLatin1String("low")) {
        camel_medium_set_header(CAMEL_MEDIUM(message), "Importance", "low");
        camel_medium_set_header(CAMEL_MEDIUM(message), "X-Priority", "5");
    }
    for (const auto &[type, text] : {std::pair{CAMEL_RECIPIENT_TYPE_TO, m_to}, std::pair{CAMEL_RECIPIENT_TYPE_CC, m_cc}, std::pair{CAMEL_RECIPIENT_TYPE_BCC, m_bcc}}) {
        CamelInternetAddress *list = addresses(text);
        camel_mime_message_set_recipients(message, type, list);
        g_object_unref(list);
    }
    camel_mime_message_set_subject(message, m_subject.toUtf8().constData());
    camel_mime_message_set_date(message, CAMEL_MESSAGE_DATE_CURRENT, 0);
    // A random id at the sender's own domain: nothing about this PC or the
    // program in it.
    const QString domain = account ? account->email.section(QLatin1Char('@'), 1) : QStringLiteral("localhost");
    camel_mime_message_set_message_id(message, (QUuid::createUuid().toString(QUuid::Id128) + QLatin1Char('@') + domain).toUtf8().constData());
    if (!m_inReplyTo.isEmpty()) {
        camel_medium_set_header(CAMEL_MEDIUM(message), "In-Reply-To", ('<' + m_inReplyTo.toUtf8() + '>').constData());
        camel_medium_set_header(CAMEL_MEDIUM(message), "References", m_references.toUtf8().constData());
    }
    if (m_autoReply) {
        camel_medium_set_header(CAMEL_MEDIUM(message), "Auto-Submitted", "auto-replied");
    }
    // No X-Mailer: what program wrote the mail is nobody's business.
    if (draft) {
        camel_medium_set_header(CAMEL_MEDIUM(message), "X-Wildos-Draft-Account", m_accountId.toUtf8().constData());
    }

    // Plain and HTML versions of the same words, so every mail program
    // shows them.
    CamelMultipart *alternative = camel_multipart_new();
    camel_data_wrapper_set_mime_type(CAMEL_DATA_WRAPPER(alternative), "multipart/alternative");
    camel_multipart_set_boundary(alternative, nullptr);
    CamelMimePart *plain = textPart(m_bodyText + quotePlain(m_quoteHeader, m_quote), "plain");
    QString html = m_bodyHtml;
    const QString quote = quoteHtml(m_quoteHeader, m_quote);
    if (html.contains(QLatin1String("</body>"))) {
        html.replace(QLatin1String("</body>"), quote + QStringLiteral("</body>"));
    } else {
        html += quote;
    }
    // Pictures in the message (a signature's logo) travel inside it, each a
    // part of its own that the HTML names by Content-ID, as every mail
    // program sends them.
    static const QRegularExpression picture(QStringLiteral("src=\"data:(image/[a-zA-Z0-9.+-]+);base64,([A-Za-z0-9+/=\\s]+)\""));
    QList<QPair<QByteArray, QByteArray>> pictures;
    for (auto m = picture.match(html); m.hasMatch(); m = picture.match(html)) {
        const QByteArray cid = QUuid::createUuid().toString(QUuid::Id128).toLatin1() + "@wildos";
        pictures.append({m.captured(1).toLatin1(), QByteArray::fromBase64(m.captured(2).toLatin1())});
        html.replace(m.capturedStart(), m.capturedLength(), QStringLiteral("src=\"cid:%1\"").arg(QString::fromLatin1(cid)));
        pictures.last().first += QByteArray("\x1f") + cid;
    }
    CamelMimePart *rich = textPart(html, "html");
    camel_multipart_add_part(alternative, plain);
    if (QSettings().value(QStringLiteral("writing/plain"), false).toBool() && m_calendarReply.isEmpty()) {
        // Plain text only, as chosen in Settings, Writing.
    } else if (pictures.isEmpty()) {
        camel_multipart_add_part(alternative, rich);
    } else {
        CamelMultipart *related = camel_multipart_new();
        camel_data_wrapper_set_mime_type(CAMEL_DATA_WRAPPER(related), "multipart/related");
        camel_multipart_set_boundary(related, nullptr);
        camel_multipart_add_part(related, rich);
        for (const auto &[typeAndCid, data] : std::as_const(pictures)) {
            const QList<QByteArray> parts = typeAndCid.split('\x1f');
            CamelMimePart *part = camel_mime_part_new();
            camel_mime_part_set_content(part, data.constData(), data.size(), parts.value(0).constData());
            camel_mime_part_set_content_id(part, parts.value(1).constData());
            camel_mime_part_set_disposition(part, "inline");
            camel_mime_part_set_encoding(part, CAMEL_TRANSFER_ENCODING_BASE64);
            camel_multipart_add_part(related, part);
            g_object_unref(part);
        }
        CamelMimePart *holder = camel_mime_part_new();
        camel_medium_set_content(CAMEL_MEDIUM(holder), CAMEL_DATA_WRAPPER(related));
        camel_multipart_add_part(alternative, holder);
        g_object_unref(holder);
        g_object_unref(related);
    }
    g_object_unref(plain);
    g_object_unref(rich);
    if (!m_calendarReply.isEmpty()) {
        CamelMimePart *calendar = camel_mime_part_new();
        const QByteArray ics = m_calendarReply.toUtf8();
        // A reply, or Propose new time's counter.
        const QByteArray type = ics.contains("METHOD:COUNTER") ? "text/calendar; method=COUNTER; charset=utf-8" : "text/calendar; method=REPLY; charset=utf-8";
        camel_mime_part_set_content(calendar, ics.constData(), ics.size(), type.constData());
        camel_mime_part_set_encoding(calendar, CAMEL_TRANSFER_ENCODING_QUOTEDPRINTABLE);
        camel_multipart_add_part(alternative, calendar);
        g_object_unref(calendar);
    }

    int cleaned = 0;
    if (m_attachments.isEmpty()) {
        camel_medium_set_content(CAMEL_MEDIUM(message), CAMEL_DATA_WRAPPER(alternative));
    } else {
        CamelMultipart *mixed = camel_multipart_new();
        camel_data_wrapper_set_mime_type(CAMEL_DATA_WRAPPER(mixed), "multipart/mixed");
        camel_multipart_set_boundary(mixed, nullptr);
        CamelMimePart *body = camel_mime_part_new();
        camel_medium_set_content(CAMEL_MEDIUM(body), CAMEL_DATA_WRAPPER(alternative));
        camel_multipart_add_part(mixed, body);
        g_object_unref(body);
        for (const Attachment &a : m_attachments) {
            CamelMimePart *part = camel_mime_part_new();
            camel_mime_part_set_content(part, a.data.constData(), a.data.size(), a.mimeType.toUtf8().constData());
            camel_mime_part_set_filename(part, a.name.toUtf8().constData());
            camel_mime_part_set_disposition(part, "attachment");
            camel_mime_part_set_encoding(part, CAMEL_TRANSFER_ENCODING_BASE64);
            camel_multipart_add_part(mixed, part);
            g_object_unref(part);
            cleaned += a.photoCleaned ? 1 : 0;
        }
        camel_medium_set_content(CAMEL_MEDIUM(message), CAMEL_DATA_WRAPPER(mixed));
        g_object_unref(mixed);
    }
    g_object_unref(alternative);
    if (cleanedPhotos) {
        *cleanedPhotos = cleaned;
    }

    GByteArray *bytes = g_byte_array_new();
    CamelStream *stream = camel_stream_mem_new_with_byte_array(bytes);
    camel_data_wrapper_write_to_stream_sync(CAMEL_DATA_WRAPPER(message), stream, nullptr, nullptr);
    QByteArray out(reinterpret_cast<const char *>(bytes->data), int(bytes->len));
    g_object_unref(stream);
    g_object_unref(message);
    return out;
}

bool Composer::check()
{
    if (m_to.trimmed().isEmpty() && m_cc.trimmed().isEmpty() && m_bcc.trimmed().isEmpty()) {
        Q_EMIT problem(tr("Add someone to send this to."));
        return false;
    }
    for (const QString &field : {m_to, m_cc, m_bcc, m_replyTo}) {
        QString bad;
        if (!validAddresses(field, &bad)) {
            Q_EMIT problem(tr("\"%1\" doesn't look like an email address.").arg(bad));
            return false;
        }
    }
    if (!MailEngine::instance()->accountData(m_accountId)) {
        Q_EMIT problem(tr("Add an account to send mail from."));
        return false;
    }
    return true;
}

bool Composer::queue(const QDateTime &when, QString *fileName)
{
    if (!check()) {
        return false;
    }
    m_draftTimer.stop();
    m_sending = true;
    Q_EMIT sendingChanged();
    int cleaned = 0;
    const QByteArray message = build(false, &cleaned);
    MailEngine *engine = MailEngine::instance();
    engine->countCleanedPhotos(cleaned);
    QStringList everyone;
    for (const QString &field : {m_to, m_cc, m_bcc}) {
        everyone << field.split(QLatin1Char(','), Qt::SkipEmptyParts);
    }
    engine->rememberRecipients(everyone);
    const QString name = engine->queueOutbox(m_accountId, message, when);
    if (fileName) {
        *fileName = name;
    }
    if (!when.isValid()) {
        engine->sendOutbox();
    }
    deleteDraft(m_draftUid);
    m_draftUid.clear();
    m_started = false;
    *m_finished = true;
    m_sending = false;
    Q_EMIT sendingChanged();
    Q_EMIT sent();
    return true;
}

bool Composer::send()
{
    m_undo.reset();
    return queue({}, nullptr);
}

bool Composer::sendAt(const QDateTime &when)
{
    m_undo.reset();
    return queue(when.isValid() ? when : QDateTime::currentDateTime(), nullptr);
}

bool Composer::sendWithUndo(int delaySeconds)
{
    if (delaySeconds <= 0) {
        return send();
    }
    Snapshot snap{m_accountId, m_fromAddress, m_replyTo, m_importance, m_to, m_cc, m_bcc, m_subject, m_bodyHtml, m_bodyText, m_quoteHeader,
                  m_quote, m_inReplyTo, m_references, {}, m_readReceipt, m_deliveryReceipt, m_attachments};
    QString name;
    if (!queue(QDateTime::currentDateTime().addSecs(delaySeconds), &name)) {
        return false;
    }
    snap.fileName = name;
    m_undo = snap;
    return true;
}

void Composer::applySnapshot(const Snapshot &snap)
{
    m_accountId = snap.accountId;
    m_fromAddress = snap.fromAddress;
    m_replyTo = snap.replyTo;
    m_importance = snap.importance;
    m_readReceipt = snap.readReceipt;
    m_deliveryReceipt = snap.deliveryReceipt;
    m_to = snap.to;
    m_cc = snap.cc;
    m_bcc = snap.bcc;
    m_subject = snap.subject;
    m_bodyHtml = snap.bodyHtml;
    m_bodyText = snap.bodyText;
    m_quoteHeader = snap.quoteHeader;
    m_quote = snap.quote;
    m_inReplyTo = snap.inReplyTo;
    m_references = snap.references;
    m_attachments = snap.attachments;
    m_draftUid.clear();
    m_savedAt.clear();
    m_handedTo.clear();
    m_finished = std::make_shared<bool>(false);
    m_started = true;
}

bool Composer::undoSend()
{
    if (!m_undo || !MailEngine::instance()->cancelOutbox(m_undo->accountId, m_undo->fileName)) {
        m_undo.reset();
        return false;
    }
    const Snapshot snap = *m_undo;
    m_undo.reset();
    applySnapshot(snap);
    Q_EMIT changed();
    Q_EMIT attachmentsChanged();
    Q_EMIT savedAtChanged();
    Q_EMIT restored();
    // Filed as a draft straight away, so it is safe even if Mail closes.
    saveDraft();
    return true;
}

bool Composer::undoSendToDrafts()
{
    if (!m_undo || !MailEngine::instance()->cancelOutbox(m_undo->accountId, m_undo->fileName)) {
        m_undo.reset();
        return false;
    }
    // A new message is open in this composer, so the stopped one is filed
    // in Drafts by a composer of its own rather than taking its place.
    auto *other = new Composer(MailEngine::instance());
    other->applySnapshot(*m_undo);
    m_undo.reset();
    connect(other, &Composer::savedAtChanged, other, &QObject::deleteLater);
    other->saveDraft();
    return true;
}

QVariantList Composer::templates() const
{
    return QSettings().value(QStringLiteral("mail/templates")).toList();
}

void Composer::saveTemplate(const QString &name, const QString &subject, const QString &html)
{
    QVariantList list = templates();
    list.append(QVariantMap{{QStringLiteral("id"), QUuid::createUuid().toString(QUuid::Id128)},
                            {QStringLiteral("name"), name.trimmed().isEmpty() ? tr("Template") : name.trimmed()},
                            {QStringLiteral("subject"), subject},
                            {QStringLiteral("html"), html}});
    QSettings().setValue(QStringLiteral("mail/templates"), list);
    Q_EMIT templatesChanged();
}

void Composer::removeTemplate(const QString &id)
{
    QVariantList list = templates();
    list.removeIf([&id](const QVariant &t) {
        return t.toMap().value(QStringLiteral("id")).toString() == id;
    });
    QSettings().setValue(QStringLiteral("mail/templates"), list);
    Q_EMIT templatesChanged();
}

void Composer::discard()
{
    m_draftTimer.stop();
    deleteDraft(m_draftUid);
    m_draftUid.clear();
    m_started = false;
    *m_finished = true;
}

void Composer::saveDraft()
{
    m_draftTimer.stop();
    if (!m_started || m_accountId.isEmpty()) {
        return;
    }
    Q_EMIT aboutToSave();
    m_dirty = false;
    const QByteArray bytes = build(true, nullptr);
    const QString account = m_accountId;
    const QString previous = m_draftUid;
    auto uid = std::make_shared<QString>();
    auto ok = std::make_shared<bool>(false);
    MailEngine *engine = MailEngine::instance();
    engine->run([engine, account, bytes, previous, uid, ok]() {
        CamelFolder *drafts = engine->roleFolderSync(account, QStringLiteral("drafts"), nullptr);
        if (!drafts) {
            return;
        }
        CamelMimeMessage *message = camel_mime_message_new();
        CamelStream *stream = camel_stream_mem_new_with_buffer(bytes.constData(), bytes.size());
        camel_data_wrapper_construct_from_stream_sync(CAMEL_DATA_WRAPPER(message), stream, nullptr, nullptr);
        g_object_unref(stream);
        CamelMessageInfo *info = camel_message_info_new(nullptr);
        camel_message_info_set_flags(info, CAMEL_MESSAGE_DRAFT | CAMEL_MESSAGE_SEEN, CAMEL_MESSAGE_DRAFT | CAMEL_MESSAGE_SEEN);
        gchar *appended = nullptr;
        *ok = camel_folder_append_message_sync(drafts, message, info, &appended, nullptr, nullptr);
        *uid = str(appended);
        g_free(appended);
        g_object_unref(info);
        g_object_unref(message);
        if (*ok && !previous.isEmpty()) {
            camel_folder_set_message_flags(drafts, previous.toUtf8().constData(), CAMEL_MESSAGE_DELETED, CAMEL_MESSAGE_DELETED);
        }
        camel_folder_synchronize_sync(drafts, TRUE, nullptr, nullptr);
    }, [this, self = QPointer<Composer>(this), uid, ok, previous, account, finished = m_finished]() {
        if (!*ok) {
            return;
        }
        // Its window has closed. Sent or thrown away first: the draft goes.
        // Closed while still being written: it stays in Drafts.
        if (!self) {
            if (*finished) {
                deleteDraftIn(account, *uid);
            }
            return;
        }
        // Popped out while this draft was being filed: the new window's
        // composer replaces it from here on.
        if (!m_started && m_handedTo && m_handedTo->m_started && m_handedTo->m_draftUid == previous) {
            m_handedTo->m_draftUid = *uid;
            m_handedTo->m_savedAt = Formats::time(QDateTime::currentDateTime());
            Q_EMIT m_handedTo->savedAtChanged();
            return;
        }
        // Sent or thrown away while this draft was being filed.
        if (!m_started) {
            deleteDraft(*uid);
            return;
        }
        m_draftUid = *uid;
        m_savedAt = Formats::time(QDateTime::currentDateTime());
        Q_EMIT savedAtChanged();
    });
}

void Composer::deleteDraft(const QString &uid)
{
    deleteDraftIn(m_accountId, uid);
}

void Composer::deleteDraftIn(const QString &account, const QString &uid)
{
    if (uid.isEmpty()) {
        return;
    }
    MailEngine *engine = MailEngine::instance();
    engine->run([engine, account, uid]() {
        if (CamelFolder *drafts = engine->roleFolderSync(account, QStringLiteral("drafts"), nullptr)) {
            camel_folder_set_message_flags(drafts, uid.toUtf8().constData(), CAMEL_MESSAGE_DELETED, CAMEL_MESSAGE_DELETED);
            camel_folder_synchronize_sync(drafts, TRUE, nullptr, nullptr);
        }
    });
}
