#include "focused.h"

#include "mailengine.h"
#include "models.h"
#include "peopleengine.h"

#include <QJSEngine>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>

#include <gio/gio.h>

#include <algorithm>
#include <memory>
#include <vector>

namespace
{
const QChar keySep = QLatin1Char('\x1f');

// Camel keeps only the headers it needs for the list. These two say a
// message went to many people at once; asking evolution-data-server to keep
// them as well (it holds three such names at most) makes them part of each
// message's summary from now on.
void keepBulkHeaders()
{
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    GSettingsSchema *schema = source ? g_settings_schema_source_lookup(source, "org.gnome.evolution-data-server", TRUE) : nullptr;
    if (!schema) {
        return;
    }
    const bool hasKey = g_settings_schema_has_key(schema, "camel-message-info-user-headers");
    g_settings_schema_unref(schema);
    if (!hasKey) {
        return;
    }
    GSettings *settings = g_settings_new("org.gnome.evolution-data-server");
    gchar **current = g_settings_get_strv(settings, "camel-message-info-user-headers");
    QStringList list;
    for (gchar **it = current; it && *it; ++it) {
        list.append(QString::fromUtf8(*it));
    }
    g_strfreev(current);
    bool changed = false;
    for (const QString &wanted : {QStringLiteral("List-Unsubscribe"), QStringLiteral("Precedence")}) {
        // An entry may be "Display name|Header".
        const bool there = std::any_of(list.cbegin(), list.cend(), [&wanted](const QString &entry) {
            return entry.section(QLatin1Char('|'), -1).trimmed().compare(wanted, Qt::CaseInsensitive) == 0;
        });
        if (!there && list.size() < 3) {
            list.append(wanted);
            changed = true;
        }
    }
    if (changed) {
        QList<QByteArray> bytes;
        std::vector<const gchar *> values;
        for (const QString &entry : std::as_const(list)) {
            bytes.append(entry.toUtf8());
        }
        for (const QByteArray &b : std::as_const(bytes)) {
            values.push_back(b.constData());
        }
        values.push_back(nullptr);
        g_settings_set_strv(settings, "camel-message-info-user-headers", values.data());
    }
    g_object_unref(settings);
}

bool noReply(const QString &address)
{
    static const QRegularExpression pattern(QStringLiteral("^(no|do[-_.]?not)[-_.]?reply([-_.+][^@]*)?@"), QRegularExpression::CaseInsensitiveOption);
    return pattern.match(address).hasMatch();
}
}

FocusedInbox *FocusedInbox::instance()
{
    static FocusedInbox *focused = new FocusedInbox();
    return focused;
}

FocusedInbox *FocusedInbox::create(QQmlEngine *, QJSEngine *)
{
    FocusedInbox *focused = instance();
    QJSEngine::setObjectOwnership(focused, QJSEngine::CppOwnership);
    return focused;
}

FocusedInbox::FocusedInbox(QObject *parent)
    : QObject(parent)
{
    QSettings settings;
    m_enabled = settings.value(QStringLiteral("mail/focusedInbox"), false).toBool();
    const QVariantMap senders = settings.value(QStringLiteral("mail/focusedSenders")).toMap();
    for (auto it = senders.cbegin(); it != senders.cend(); ++it) {
        m_senders.insert(it.key(), it.value().toBool());
    }
    keepBulkHeaders();
    // Gmail's categories change as mail is read and filed elsewhere; every
    // five minutes keeps up without asking the server often.
    connect(&m_gmailTimer, &QTimer::timeout, this, &FocusedInbox::checkGmail);
}

void FocusedInbox::attach(MailEngine *engine)
{
    m_engine = engine;
    engine->messages()->pivot = [this](const MessageRow &row) {
        return !m_active || other(row) == m_showingOther;
    };
    connect(engine, &MailEngine::folderChanged, this, &FocusedInbox::updateActive);
    connect(engine, &MailEngine::searchChanged, this, &FocusedInbox::updateActive);
    // Newly connected accounts, and new mail in a Gmail Inbox.
    const auto soon = [this]() {
        if (m_enabled) {
            m_gmailTimer.start(3000);
        }
    };
    connect(engine, &MailEngine::accountsChanged, this, soon);
    connect(engine, &MailEngine::newMail, this, soon);
    connect(engine, &MailEngine::newMailGroup, this, soon);
    if (m_enabled) {
        m_gmailTimer.start(10000);
    }
    updateActive();
}

void FocusedInbox::setEnabled(bool on)
{
    if (on == m_enabled) {
        return;
    }
    m_enabled = on;
    QSettings().setValue(QStringLiteral("mail/focusedInbox"), on);
    m_showingOther = false;
    if (on) {
        checkGmail();
    } else {
        m_gmailTimer.stop();
    }
    Q_EMIT enabledChanged();
    Q_EMIT showingOtherChanged();
    updateActive();
}

void FocusedInbox::setShowingOther(bool other)
{
    if (other == m_showingOther) {
        return;
    }
    m_showingOther = other;
    Q_EMIT showingOtherChanged();
    if (m_active) {
        refilter();
    }
}

void FocusedInbox::updateActive()
{
    const bool active = m_enabled && m_engine && m_engine->folderRole() == QLatin1String("inbox") && !m_engine->searching();
    if (active == m_active) {
        return;
    }
    m_active = active;
    Q_EMIT activeChanged();
    refilter();
}

void FocusedInbox::refilter()
{
    if (m_engine) {
        m_engine->messages()->refilter();
    }
}

const QSet<QString> &FocusedInbox::known() const
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (m_knownAt.isValid() && m_knownAt.secsTo(now) < 60) {
        return m_known;
    }
    m_knownAt = now;
    m_known.clear();
    static const QRegularExpression named(QStringLiteral("<([^>]+)>"));
    for (const QString &entry : QSettings().value(QStringLiteral("mail/recipients")).toStringList()) {
        const auto m = named.match(entry);
        m_known.insert((m.hasMatch() ? m.captured(1) : entry).trimmed().toLower());
    }
    if (m_engine) {
        for (const QVariant &a : m_engine->accountList()) {
            const QVariantMap account = a.toMap();
            m_known.insert(account.value(QStringLiteral("email")).toString().toLower());
        }
    }
    if (PeopleEngine *people = PeopleEngine::instance()) {
        for (const QVariant &p : people->list(QStringLiteral("all"), {}, {})) {
            const QVariantMap person = p.toMap();
            if (person.value(QStringLiteral("hasEmail")).toBool()) {
                m_known.insert(person.value(QStringLiteral("detail")).toString().toLower());
            }
        }
    }
    m_known.remove(QString());
    return m_known;
}

bool FocusedInbox::bulk(CamelMessageInfo *info)
{
    const gchar *list = camel_message_info_get_mlist(info);
    if (list && *list) {
        return true;
    }
    if (camel_message_info_get_user_header(info, "List-Unsubscribe")) {
        return true;
    }
    const QByteArray precedence = QByteArray(camel_message_info_get_user_header(info, "Precedence")).trimmed().toLower();
    return precedence == "bulk" || precedence == "list" || precedence == "junk";
}

bool FocusedInbox::other(const MessageRow &row) const
{
    const QString address = row.fromAddress.toLower();
    if (const auto it = m_senders.constFind(address); it != m_senders.cend()) {
        return it.value();
    }
    if (known().contains(address)) {
        return false;
    }
    if (row.list || row.bulk || noReply(address)) {
        return true;
    }
    return m_gmailOther.value(row.accountId).contains(row.key());
}

bool FocusedInbox::holdsBack(const MessageRow &row) const
{
    return m_enabled && other(row);
}

bool FocusedInbox::isOther(const QString &key) const
{
    const MessageRow *row = m_engine ? m_engine->row(key) : nullptr;
    return row && other(*row);
}

void FocusedInbox::alwaysMove(const QString &key, bool toOther)
{
    const QString address = m_engine ? m_engine->senderOf(key).toLower() : QString();
    if (address.isEmpty()) {
        return;
    }
    m_senders.insert(address, toOther);
    QVariantMap saved;
    for (auto it = m_senders.cbegin(); it != m_senders.cend(); ++it) {
        saved.insert(it.key(), it.value());
    }
    QSettings().setValue(QStringLiteral("mail/focusedSenders"), saved);
    if (m_active) {
        refilter();
    }
}

void FocusedInbox::checkGmail()
{
    if (!m_enabled || !m_engine) {
        return;
    }
    m_gmailTimer.start(5 * 60 * 1000);
    for (const QVariant &a : m_engine->accountList()) {
        const QVariantMap account = a.toMap();
        if (account.value(QStringLiteral("provider")).toString() != QLatin1String("gmail") || !account.value(QStringLiteral("connected")).toBool()) {
            continue;
        }
        const QString id = account.value(QStringLiteral("id")).toString();
        auto found = std::make_shared<QSet<QString>>();
        auto answered = std::make_shared<bool>(false);
        MailEngine *engine = m_engine;
        QPointer<FocusedInbox> self(this);
        engine->run([engine, id, found, answered]() {
            CamelFolder *inbox = engine->roleFolderSync(id, QStringLiteral("inbox"), nullptr);
            if (!inbox) {
                return;
            }
            // Camel hands a body search on Gmail to Gmail's own search
            // (X-GM-RAW), which understands its categories. Anywhere else the
            // words match nothing, which leaves everything Focused.
            GPtrArray *uids = camel_folder_search_by_expression(inbox, "(match-all (body-contains \"-category:primary\"))", nullptr, nullptr);
            if (!uids) {
                return;
            }
            const QString prefix = id + keySep + QString::fromUtf8(camel_folder_get_full_name(inbox)) + keySep;
            for (guint i = 0; i < uids->len; ++i) {
                found->insert(prefix + QString::fromUtf8(static_cast<const char *>(uids->pdata[i])));
            }
            camel_folder_search_free(inbox, uids);
            *answered = true;
        }, [self, id, found, answered]() {
            if (!self || !*answered || self->m_gmailOther.value(id) == *found) {
                return;
            }
            self->m_gmailOther.insert(id, *found);
            if (self->m_active) {
                self->refilter();
            }
        });
    }
}
