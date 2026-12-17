#include "winmodelog.h"

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QRegularExpression>

namespace WinmodeLog
{
QString withoutPasswords(const QString &text)
{
    static const QRegularExpression secret(QStringLiteral("(/p:|password[\"']?\\s*[:=]\\s*[\"']?)[^\\s\"',}]+"),
                                           QRegularExpression::CaseInsensitiveOption);
    QString out = text;
    out.replace(secret, QStringLiteral("\\1[password]"));
    return out;
}

QString launches(const QByteArray &jsonl, int count, QStringList *failed)
{
    QList<QJsonObject> records;
    QHash<QString, qsizetype> where;
    for (const QByteArray &line : jsonl.split('\n')) {
        const QJsonObject rec = QJsonDocument::fromJson(line).object();
        if (rec.isEmpty()) {
            continue;
        }
        const QString id = rec.value(QStringLiteral("launch")).toString();
        if (!id.isEmpty() && where.contains(id)) {
            records[where.value(id)] = QJsonObject();
        }
        if (!id.isEmpty()) {
            where.insert(id, records.size());
        }
        records.append(rec);
    }
    QList<QJsonObject> kept;
    for (const QJsonObject &rec : records) {
        if (!rec.isEmpty()) {
            kept.append(rec);
        }
    }
    kept = kept.mid(qMax<qsizetype>(0, kept.size() - count));

    QStringList lines;
    for (const QJsonObject &rec : kept) {
        const QString id = rec.value(QStringLiteral("launch")).toString();
        const QString result = rec.value(QStringLiteral("result")).toString(QStringLiteral("visible"));
        QString app = rec.value(QStringLiteral("name")).toString();
        if (app.isEmpty()) {
            app = rec.value(QStringLiteral("app")).toString();
        }
        QString line = QStringLiteral("%1  %2  %3  from %4 via %5  ")
                           .arg(rec.value(QStringLiteral("at")).toString(), id.isEmpty() ? QStringLiteral("-") : id, app,
                                rec.value(QStringLiteral("from")).toString(QStringLiteral("?")), rec.value(QStringLiteral("via")).toString(QStringLiteral("?")));
        if (result == QLatin1String("visible")) {
            line += QStringLiteral("opened in %1 s").arg(rec.value(QStringLiteral("first_window")).toDouble());
        } else {
            line += QStringLiteral("%1 (%2").arg(result, rec.value(QStringLiteral("reason")).toString(QStringLiteral("unknown")));
            const QString stage = rec.value(QStringLiteral("failed_stage")).toString();
            if (!stage.isEmpty()) {
                line += QStringLiteral(" at ") + stage;
            }
            line += QStringLiteral(") after %1 s").arg(rec.value(QStringLiteral("ended")).toDouble());
            const QString error = rec.value(QStringLiteral("error")).toString();
            if (!error.isEmpty()) {
                line += QStringLiteral("; error: ") + error;
            }
            const QString said = rec.value(QStringLiteral("message")).toString();
            if (!said.isEmpty()) {
                line += QStringLiteral("; said: ") + said;
            }
            if (failed && !id.isEmpty() && rec.value(QStringLiteral("reason")).toString() != QLatin1String("cancelled")) {
                failed->prepend(id);
            }
        }
        lines << withoutPasswords(line);
    }
    return lines.join(QLatin1Char('\n'));
}

QString tail(const QByteArray &log, int count)
{
    QStringList lines = QString::fromUtf8(log).split(QLatin1Char('\n'));
    while (!lines.isEmpty() && lines.constLast().isEmpty()) {
        lines.removeLast();
    }
    return withoutPasswords(lines.mid(qMax<qsizetype>(0, lines.size() - count)).join(QLatin1Char('\n')));
}
}
