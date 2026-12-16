#pragma once

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <optional>

// A message being written. QML fills in the fields; send() builds the
// message, puts it in the Outbox and lets the engine send it, so a message
// written offline simply waits there. Drafts save themselves a moment after
// each change.
class Composer : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString accountId MEMBER m_accountId NOTIFY changed)
    // "Name <address>" to send as: the account's own address or one of its
    // extra From addresses. Empty is the account's own.
    Q_PROPERTY(QString fromAddress MEMBER m_fromAddress NOTIFY changed)
    Q_PROPERTY(QString replyTo MEMBER m_replyTo NOTIFY changed)
    // "high", "low" or empty for normal.
    Q_PROPERTY(QString importance MEMBER m_importance NOTIFY changed)
    Q_PROPERTY(bool readReceipt MEMBER m_readReceipt NOTIFY changed)
    Q_PROPERTY(bool deliveryReceipt MEMBER m_deliveryReceipt NOTIFY changed)
    Q_PROPERTY(QString to MEMBER m_to NOTIFY changed)
    Q_PROPERTY(QString cc MEMBER m_cc NOTIFY changed)
    Q_PROPERTY(QString bcc MEMBER m_bcc NOTIFY changed)
    Q_PROPERTY(QString subject MEMBER m_subject NOTIFY changed)
    Q_PROPERTY(QString bodyHtml MEMBER m_bodyHtml NOTIFY changed)
    Q_PROPERTY(QString bodyText MEMBER m_bodyText NOTIFY changed)
    Q_PROPERTY(QString quoteHeader MEMBER m_quoteHeader NOTIFY changed)
    Q_PROPERTY(QString quote MEMBER m_quote NOTIFY changed)
    Q_PROPERTY(QString inReplyTo MEMBER m_inReplyTo NOTIFY changed)
    Q_PROPERTY(QString references MEMBER m_references NOTIFY changed)
    // An answer to an invitation, as iCalendar (METHOD:REPLY), sent as a
    // version of the message calendar programs read.
    Q_PROPERTY(QString calendarReply MEMBER m_calendarReply NOTIFY changed)
    // An automatic reply: marked so (RFC 3834) other programs don't answer it.
    Q_PROPERTY(bool autoReply MEMBER m_autoReply NOTIFY changed)
    Q_PROPERTY(QVariantList attachments READ attachments NOTIFY attachmentsChanged)
    Q_PROPERTY(QString savedAt READ savedAt NOTIFY savedAtChanged)
    Q_PROPERTY(bool sending READ sending NOTIFY sendingChanged)

public:
    explicit Composer(QObject *parent = nullptr);

    QVariantList attachments() const;
    QString savedAt() const
    {
        return m_savedAt;
    }
    bool sending() const
    {
        return m_sending;
    }

    // Starts from a reply or forward (MessageView.replyData) or empty.
    Q_INVOKABLE void start(const QVariantMap &data);
    Q_INVOKABLE void addAttachment(const QUrl &file);
    Q_INVOKABLE void removeAttachment(int index);
    // Checks the addresses first; answers through problem() when one won't
    // do.
    Q_INVOKABLE bool send();
    // Schedule send: the message waits in the Outbox until then.
    Q_INVOKABLE bool sendAt(const QDateTime &when);
    // Send with Undo: the message waits delaySeconds in the Outbox, and
    // undoSend() takes it back and puts everything back here as a draft.
    Q_INVOKABLE bool sendWithUndo(int delaySeconds);
    Q_INVOKABLE bool undoSend();
    // Undo send while another new message is open: the stopped one goes to
    // Drafts instead of replacing it.
    Q_INVOKABLE bool undoSendToDrafts();
    // Saved message templates, kept on this PC: [{id, name, html, subject}].
    Q_INVOKABLE QVariantList templates() const;
    Q_INVOKABLE void saveTemplate(const QString &name, const QString &subject, const QString &html);
    Q_INVOKABLE void removeTemplate(const QString &id);
    Q_INVOKABLE void discard();
    Q_INVOKABLE void touch();
    // Files the draft now if anything changed since it was last filed, so
    // closing the message and starting another straight away loses nothing.
    Q_INVOKABLE void flushDraft();
    // Carries on the message another composer was writing (Pop out): the
    // fields, attachments and its draft, which isn't saved twice.
    Q_INVOKABLE void takeOver(Composer *from);

Q_SIGNALS:
    void changed();
    // Just before a draft is built: the window copies what is in the editor
    // into the fields, so the draft is what was typed.
    void aboutToSave();
    void attachmentsChanged();
    void savedAtChanged();
    void sendingChanged();
    void sent();
    void templatesChanged();
    // A message sent with Undo is back as a draft.
    void restored();
    void problem(const QString &text);

private:
    struct Attachment {
        QString name;
        QString mimeType;
        QByteArray data;
        bool photoCleaned = false;
        // A photo whose details couldn't be taken out, said so on its tile.
        bool photoUncleaned = false;
    };

    // The message as bytes, ready to send or file as a draft.
    QByteArray build(bool draft, int *cleanedPhotos) const;
    bool check();
    bool queue(const QDateTime &when, QString *fileName);
    void saveDraft();
    void deleteDraft(const QString &uid);

    QString m_accountId;
    QString m_fromAddress, m_replyTo, m_importance;
    bool m_readReceipt = false;
    bool m_deliveryReceipt = false;
    // What was sent with Undo, to put back if asked.
    struct Snapshot {
        QString accountId, fromAddress, replyTo, importance, to, cc, bcc, subject, bodyHtml, bodyText, quoteHeader, quote, inReplyTo,
            references, fileName;
        bool readReceipt = false;
        bool deliveryReceipt = false;
        QList<Attachment> attachments;
    };
    std::optional<Snapshot> m_undo;
    void applySnapshot(const Snapshot &snap);
    QString m_to, m_cc, m_bcc, m_subject, m_bodyHtml, m_bodyText, m_quoteHeader, m_quote, m_inReplyTo, m_references;
    QString m_calendarReply;
    QList<Attachment> m_attachments;
    QString m_draftUid;
    QString m_savedAt;
    bool m_sending = false;
    bool m_started = false;
    bool m_autoReply = false;
    // Changed since the draft was last filed.
    bool m_dirty = false;
    QTimer m_draftTimer;
    // Where this message went on Pop out, so a draft still being filed
    // reaches the composer that has it now.
    QPointer<Composer> m_handedTo;
    // Set once the message is sent or thrown away. A draft still being filed
    // then is deleted when it lands, even if its window has closed since.
    std::shared_ptr<bool> m_finished = std::make_shared<bool>(false);
    static void deleteDraftIn(const QString &account, const QString &uid);
};
