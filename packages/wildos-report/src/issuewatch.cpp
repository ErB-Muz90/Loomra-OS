#include "issuewatch.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace IssueWatch
{
Posted find(const QByteArray &json, const QString &zipName, const QDateTime &since)
{
    if (zipName.isEmpty()) {
        return {};
    }
    const QDateTime earliest = since.toUTC().addSecs(-120);
    // Only ever opened in the browser, so it must be an issue page of ours.
    static const QString prefix = QStringLiteral("https://github.com/wildorigins/wildos/issues/");
    for (const QJsonValue &value : QJsonDocument::fromJson(json).array()) {
        const QJsonObject issue = value.toObject();
        // The issues list includes pull requests.
        if (issue.contains(QLatin1String("pull_request"))) {
            continue;
        }
        const QDateTime created = QDateTime::fromString(issue.value(QLatin1String("created_at")).toString(), Qt::ISODate);
        if (!created.isValid() || created < earliest) {
            continue;
        }
        const bool named = issue.value(QLatin1String("body")).toString().contains(zipName);
        const QString url = issue.value(QLatin1String("html_url")).toString();
        const int number = issue.value(QLatin1String("number")).toInt();
        if (named && number > 0 && url == prefix + QString::number(number)) {
            return {number, url, created, hasZip(issue.value(QLatin1String("body")).toString())};
        }
    }
    return {};
}

bool hasZip(const QString &markdown)
{
    // user-attachments is where uploads go now; owner/repo/files is where
    // they went before, and older issues still link there.
    static const QRegularExpression link(QStringLiteral("https://github\\.com/(?:user-attachments|[\\w.-]+/[\\w.-]+)/files/\\d+/[^\\s()\\[\\]<>]+\\.zip(?=[\\s)\\]>\"]|$)"),
                                         QRegularExpression::CaseInsensitiveOption);
    return link.match(markdown).hasMatch();
}

bool attachedIn(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (document.isObject()) {
        return hasZip(document.object().value(QLatin1String("body")).toString());
    }
    for (const QJsonValue &value : document.array()) {
        if (hasZip(value.toObject().value(QLatin1String("body")).toString())) {
            return true;
        }
    }
    return false;
}
}
