#include "permissions.h"

#include <KFileItem>
#include <KIO/ChmodJob>
#include <KIO/SimpleJob>
#include <KIO/StatJob>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

#include <cerrno>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace
{
const QString ownerKey = QStringLiteral("owner");
const QString groupKey = QStringLiteral("group");
const QString otherKey = QStringLiteral("other");

// "Sam (sam)" when the account has a full name, as Windows shows a person
// with their sign-in name beside it.
QString personName(const QString &login)
{
    const struct passwd *pw = ::getpwnam(QFile::encodeName(login).constData());
    if (!pw || !pw->pw_gecos) {
        return login;
    }
    const QString full = QString::fromLocal8Bit(pw->pw_gecos).section(QLatin1Char(','), 0, 0).trimmed();
    return full.isEmpty() || full == login ? login : QStringLiteral("%1 (%2)").arg(full, login);
}

QVariantMap entry(const QString &key, const QString &kind, const QString &name, const QString &display, int bits)
{
    return {{QStringLiteral("key"), key}, {QStringLiteral("kind"), kind}, {QStringLiteral("name"), name}, {QStringLiteral("display"), display}, {QStringLiteral("bits"), bits}};
}

// Drives formatted for Windows, and network shares, show made-up
// permissions that chmod can't change.
bool keepsPermissions(const QString &path)
{
    static const QList<QByteArray> without{"vfat", "msdos", "exfat", "ntfs", "ntfs3", "fuseblk", "cifs", "smb3", "fuse.sshfs", "9p"};
    return !without.contains(QStorageInfo(path).fileSystemType());
}

bool aclWorks(const QString &path)
{
    const ssize_t size = ::getxattr(QFile::encodeName(path).constData(), "system.posix_acl_access", nullptr, 0);
    return size >= 0 || (errno != ENOTSUP && errno != EOPNOTSUPP);
}

QString rwx(int bits)
{
    return QString(QLatin1Char(bits & 4 ? 'r' : '-')) + QLatin1Char(bits & 2 ? 'w' : '-') + QLatin1Char(bits & 1 ? 'x' : '-');
}

// Names go into the ACL text as they are; anything that could break the
// line format is refused.
bool safeName(const QString &name)
{
    if (name.isEmpty() || name.size() > 64) {
        return false;
    }
    for (const QChar c : name) {
        if (!(c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('-') || c == QLatin1Char('.') || c == QLatin1Char('$'))) {
            return false;
        }
    }
    return true;
}
}

Permissions::Permissions(QObject *parent)
    : QObject(parent)
{
}

void Permissions::setUrl(const QUrl &url)
{
    if (url == m_url) {
        return;
    }
    m_url = url;
    Q_EMIT urlChanged();
    reload();
}

void Permissions::reload()
{
    if (m_stat) {
        m_stat->kill();
    }
    m_entries.clear();
    m_saved.clear();
    m_supported = false;
    m_path.clear();
    m_owner.clear();
    m_group.clear();
    m_ownedByMe = false;
    m_loading = false;
    if (!m_url.isLocalFile()) {
        Q_EMIT changed();
        Q_EMIT entriesChanged();
        return;
    }
    m_path = QDir::toNativeSeparators(m_url.toLocalFile());
    m_supported = keepsPermissions(m_path);
    m_aclSupported = m_supported && aclWorks(m_path);
    m_loading = m_supported;
    Q_EMIT changed();
    Q_EMIT entriesChanged();
    if (!m_supported) {
        return;
    }
    auto job = KIO::stat(m_url, KIO::StatJob::SourceSide, KIO::StatDefaultDetails, KIO::HideProgressInfo);
    m_stat = job;
    connect(job, &KJob::result, this, [this, job] {
        if (m_stat != job) {
            return;
        }
        m_loading = false;
        if (job->error()) {
            m_supported = false;
            Q_EMIT changed();
            return;
        }
        const KFileItem item(job->statResult(), m_url);
        m_isDir = item.isDir();
        struct stat st;
        const bool stated = ::stat(QFile::encodeName(m_url.toLocalFile()).constData(), &st) == 0;
        read(item.ACL(), stated ? st.st_uid : uint(-1), item.group());
        Q_EMIT changed();
        Q_EMIT entriesChanged();
    });
}

void Permissions::read(const KACL &acl, uint ownerId, const QString &group)
{
    const struct passwd *pw = ::getpwuid(ownerId);
    m_owner = pw ? QString::fromLocal8Bit(pw->pw_name) : QString::number(ownerId);
    m_group = group;
    m_ownedByMe = ownerId == ::getuid();
    m_extended = acl.isExtended();

    m_entries.append(entry(ownerKey, QStringLiteral("owner"), m_owner, personName(m_owner), acl.ownerPermissions()));
    const auto users = acl.allUserPermissions();
    for (const auto &[name, bits] : users) {
        m_entries.append(entry(QStringLiteral("user:") + name, QStringLiteral("user"), name, personName(name), bits));
    }
    m_entries.append(entry(groupKey, QStringLiteral("group"), m_group, m_group, acl.owningGroupPermissions()));
    const auto groups = acl.allGroupPermissions();
    for (const auto &[name, bits] : groups) {
        m_entries.append(entry(QStringLiteral("group:") + name, QStringLiteral("namedgroup"), name, name, bits));
    }
    m_entries.append(entry(otherKey, QStringLiteral("other"), QString(), QCoreApplication::translate("Permissions", "Everyone else"), acl.othersPermissions()));
    m_saved = m_entries;
}

void Permissions::setBits(const QString &key, int bits)
{
    for (QVariant &v : m_entries) {
        QVariantMap e = v.toMap();
        if (e.value(QStringLiteral("key")).toString() == key) {
            e[QStringLiteral("bits")] = bits & 7;
            v = e;
            Q_EMIT entriesChanged();
            return;
        }
    }
}

void Permissions::addEntry(const QString &kind, const QString &name)
{
    if ((kind != QLatin1String("user") && kind != QLatin1String("namedgroup")) || !safeName(name) || !m_aclSupported) {
        return;
    }
    const QString key = (kind == QLatin1String("user") ? QStringLiteral("user:") : QStringLiteral("group:")) + name;
    for (const QVariant &v : std::as_const(m_entries)) {
        if (v.toMap().value(QStringLiteral("key")).toString() == key) {
            return;
        }
    }
    // As on Windows, someone added can read (and go into a folder) until
    // more is ticked.
    const QVariantMap added = entry(key, kind, name, kind == QLatin1String("user") ? personName(name) : name, m_isDir ? 5 : 4);
    // People after the owner, groups after the item's group: the order
    // the ACL itself keeps.
    qsizetype at = 0;
    for (qsizetype i = 0; i < m_entries.size(); ++i) {
        const QString k = m_entries.at(i).toMap().value(QStringLiteral("kind")).toString();
        if (k == QLatin1String("owner") || k == QLatin1String("user") || (kind == QLatin1String("namedgroup") && (k == QLatin1String("group") || k == QLatin1String("namedgroup")))) {
            at = i + 1;
        }
    }
    m_entries.insert(at, added);
    Q_EMIT entriesChanged();
}

void Permissions::removeEntry(const QString &key)
{
    for (qsizetype i = 0; i < m_entries.size(); ++i) {
        const QVariantMap e = m_entries.at(i).toMap();
        const QString kind = e.value(QStringLiteral("kind")).toString();
        if (e.value(QStringLiteral("key")).toString() == key && (kind == QLatin1String("user") || kind == QLatin1String("namedgroup"))) {
            m_entries.removeAt(i);
            Q_EMIT entriesChanged();
            return;
        }
    }
}

void Permissions::reset()
{
    m_entries = m_saved;
    Q_EMIT entriesChanged();
}

QUrl Permissions::adminUrl() const
{
    QUrl url;
    url.setScheme(QStringLiteral("admin"));
    url.setPath(QDir::cleanPath(m_url.toLocalFile()));
    return url;
}

void Permissions::watch(KJob *job)
{
    m_job = job;
    Q_EMIT busyChanged();
    connect(job, &KJob::result, this, [this, job] {
        m_job = nullptr;
        Q_EMIT busyChanged();
        if (job->error() == KIO::ERR_USER_CANCELED) {
            reset();
        } else if (job->error()) {
            Q_EMIT failed(job->error() == KIO::ERR_ACCESS_DENIED || job->error() == KIO::ERR_CANNOT_CHMOD
                              ? QCoreApplication::translate("Permissions", "The permissions couldn't be changed. You may need an administrator's permission.")
                              : job->errorString());
            reload();
        } else {
            reload();
            Q_EMIT applied();
        }
    });
}

void Permissions::apply(bool asAdmin)
{
    if (m_job || !m_supported || !m_url.isLocalFile() || (!m_ownedByMe && !asAdmin)) {
        return;
    }
    int owner = 0;
    int group = 0;
    int other = 0;
    QStringList users;
    QStringList groups;
    int mask = 0;
    for (const QVariant &v : std::as_const(m_entries)) {
        const QVariantMap e = v.toMap();
        const QString kind = e.value(QStringLiteral("kind")).toString();
        const int bits = e.value(QStringLiteral("bits")).toInt() & 7;
        const QString name = e.value(QStringLiteral("name")).toString();
        if (kind == QLatin1String("owner")) {
            owner = bits;
        } else if (kind == QLatin1String("group")) {
            group = bits;
        } else if (kind == QLatin1String("other")) {
            other = bits;
        } else if (safeName(name)) {
            (kind == QLatin1String("user") ? users : groups).append(QStringLiteral("%1:%2:%3").arg(kind == QLatin1String("user") ? QStringLiteral("user") : QStringLiteral("group"), name, rwx(bits)));
            mask |= bits;
        }
    }
    struct stat st;
    const int special = ::stat(QFile::encodeName(m_url.toLocalFile()).constData(), &st) == 0 ? int(st.st_mode & 07000) : 0;
    const bool extended = !users.isEmpty() || !groups.isEmpty();
    mask |= group;
    // With named entries the group bits of the mode are the ACL's mask.
    const int mode = special | (owner << 6) | ((extended ? mask : group) << 3) | other;

    if (asAdmin) {
        // kio-admin changes the mode only; named entries keep what they had.
        watch(KIO::chmod(adminUrl(), mode));
        return;
    }
    QString acl = QStringLiteral("user::") + rwx(owner) + QLatin1Char('\n');
    for (const QString &u : std::as_const(users)) {
        acl += u + QLatin1Char('\n');
    }
    acl += QStringLiteral("group::") + rwx(group) + QLatin1Char('\n');
    for (const QString &g : std::as_const(groups)) {
        acl += g + QLatin1Char('\n');
    }
    if (extended) {
        acl += QStringLiteral("mask::") + rwx(mask) + QLatin1Char('\n');
    }
    acl += QStringLiteral("other::") + rwx(other) + QLatin1Char('\n');
    KIO::SimpleJob *job = KIO::chmod(m_url, mode);
    // The file worker writes this ACL after the mode. Only sent when there
    // is or was an ACL, so drives without ACL support get a plain chmod.
    if (extended || m_extended) {
        job->addMetaData(QStringLiteral("ACL_STRING"), acl);
    }
    watch(job);
}

void Permissions::changeOwner(const QString &user)
{
    if (m_job || !m_supported || !safeName(user) || user == m_owner || !::getpwnam(QFile::encodeName(user).constData())) {
        return;
    }
    // Only an administrator can give an item away, on Linux as on Windows.
    watch(KIO::chown(adminUrl(), user, m_group));
}

QVariantList Permissions::accounts() const
{
    QVariantList people;
    QVariantList groups;
    QStringList seen;
    ::setpwent();
    while (const struct passwd *pw = ::getpwent()) {
        // People who sign in: ordinary accounts, not the system's own.
        if (pw->pw_uid < 1000 || pw->pw_uid >= 60000) {
            continue;
        }
        const QString name = QString::fromLocal8Bit(pw->pw_name);
        if (safeName(name) && !seen.contains(name)) {
            seen.append(name);
            people.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("user")}, {QStringLiteral("name"), name}, {QStringLiteral("display"), personName(name)}});
        }
    }
    ::endpwent();
    seen.clear();
    ::setgrent();
    while (const struct group *gr = ::getgrent()) {
        const QString name = QString::fromLocal8Bit(gr->gr_name);
        // Groups people share: "users" and those made for people, not one
        // per system service.
        if ((gr->gr_gid < 1000 && name != QLatin1String("users")) || gr->gr_gid >= 60000 || !safeName(name) || seen.contains(name)) {
            continue;
        }
        seen.append(name);
        groups.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("namedgroup")}, {QStringLiteral("name"), name}, {QStringLiteral("display"), name}});
    }
    ::endgrent();
    return people + groups;
}
