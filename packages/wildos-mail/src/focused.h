#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <camel/camel.h>

class MailEngine;
class QQmlEngine;
class QJSEngine;
struct MessageRow;

// Outlook's Focused and Other for the Inbox, off unless turned on in
// Settings > Layout. Other takes mailing lists and bulk mail (List-Id,
// List-Unsubscribe, Precedence: bulk or list), no-reply senders and, for
// Gmail, what Gmail files under Promotions, Social, Updates and Forums.
// People in People and anyone mail went to from here stay Focused, and a
// sender can be sent to either for good from a message's menu. New mail
// notifies only for Focused while it is on, as Outlook does.
class FocusedInbox : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Focused)
    QML_SINGLETON

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    // True while the pivots apply: on, and an Inbox is on view rather than
    // search results.
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    // The pivot on view: true for Other.
    Q_PROPERTY(bool showingOther READ showingOther WRITE setShowingOther NOTIFY showingOtherChanged)

public:
    static FocusedInbox *instance();
    static FocusedInbox *create(QQmlEngine *, QJSEngine *);
    // Hooks the classifier to the engine's message list and folder.
    void attach(MailEngine *engine);

    bool enabled() const
    {
        return m_enabled;
    }
    void setEnabled(bool on);
    bool active() const
    {
        return m_active;
    }
    bool showingOther() const
    {
        return m_showingOther;
    }
    void setShowingOther(bool other);

    // Whether a listed message belongs in Other.
    Q_INVOKABLE bool isOther(const QString &key) const;
    // Always move to Focused (false) or Other (true): every message from
    // that sender, now and from now on.
    Q_INVOKABLE void alwaysMove(const QString &key, bool toOther);

    bool other(const MessageRow &row) const;
    // A new message that gets no notification because it is in Other.
    bool holdsBack(const MessageRow &row) const;
    // From the headers Camel keeps in its summary: a list or bulk sender.
    static bool bulk(CamelMessageInfo *info);

Q_SIGNALS:
    void enabledChanged();
    void activeChanged();
    void showingOtherChanged();

private:
    explicit FocusedInbox(QObject *parent = nullptr);
    void updateActive();
    void refilter();
    // Addresses that keep their mail Focused: People, everyone written to,
    // and the accounts' own. Built again at most every minute.
    const QSet<QString> &known() const;
    // Asks Gmail which Inbox messages it files outside Primary.
    void checkGmail();

    MailEngine *m_engine = nullptr;
    bool m_enabled = false;
    bool m_active = false;
    bool m_showingOther = false;
    // Address to true for Other, false for Focused.
    QHash<QString, bool> m_senders;
    // Keys of Gmail Inbox messages outside Primary, per account.
    QHash<QString, QSet<QString>> m_gmailOther;
    QTimer m_gmailTimer;
    mutable QSet<QString> m_known;
    mutable QDateTime m_knownAt;
};
