// Picking this report's issue out of GitHub's list of the newest ones. The
// replies are trimmed copies of what /repos/wildorigins/wildos/issues sends.

#include "issuewatch.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

class IssueWatchTest : public QObject
{
    Q_OBJECT

private:
    const QDateTime opened = QDateTime::fromString(QStringLiteral("2026-11-14T10:00:00Z"), Qt::ISODate);
    const QString zip = QStringLiteral("wildos-report-1000.zip");

    static QByteArray issue(int number, const QString &created, const QString &body, bool pull = false)
    {
        QJsonObject object{{QStringLiteral("number"), number},
                           {QStringLiteral("html_url"),
                            QStringLiteral("https://github.com/wildorigins/wildos/%1/%2").arg(pull ? QStringLiteral("pull") : QStringLiteral("issues")).arg(number)},
                           {QStringLiteral("created_at"), created},
                           {QStringLiteral("body"), body}};
        if (pull) {
            object.insert(QStringLiteral("pull_request"), QJsonObject());
        }
        return QJsonDocument(object).toJson(QJsonDocument::Compact);
    }

    static QByteArray list(const QList<QByteArray> &issues)
    {
        QByteArray out = "[";
        for (qsizetype i = 0; i < issues.size(); ++i) {
            out += (i > 0 ? "," : "") + issues.at(i);
        }
        return out + "]";
    }

private Q_SLOTS:
    void findsTheIssueThatNamesTheZip()
    {
        const QByteArray reply = list({issue(58, QStringLiteral("2026-11-14T10:04:10Z"), QStringLiteral("Something else")),
                                       issue(57, QStringLiteral("2026-11-14T10:03:00Z"), QStringLiteral("Files froze. Drag `wildos-report-1000.zip` here."))});
        const IssueWatch::Posted posted = IssueWatch::find(reply, zip, opened);
        QCOMPARE(posted.number, 57);
        QCOMPARE(posted.url, QStringLiteral("https://github.com/wildorigins/wildos/issues/57"));
    }

    void findsItByTheAttachedFile()
    {
        const QByteArray reply = list({issue(57, QStringLiteral("2026-11-14T10:03:00Z"),
                                             QStringLiteral("[wildos-report-1000.zip](https://github.com/user-attachments/files/1/wildos-report-1000.zip)"))});
        const IssueWatch::Posted posted = IssueWatch::find(reply, zip, opened);
        QCOMPARE(posted.number, 57);
        QVERIFY(posted.attached);
        QCOMPARE(posted.created, QDateTime::fromString(QStringLiteral("2026-11-14T10:03:00Z"), Qt::ISODate));
    }

    void namedButNotAttached()
    {
        const QByteArray reply = list({issue(57, QStringLiteral("2026-11-14T10:03:00Z"),
                                             QStringLiteral("**Report:** drag `wildos-report-1000.zip` from your Downloads folder into this box."))});
        const IssueWatch::Posted posted = IssueWatch::find(reply, zip, opened);
        QCOMPARE(posted.number, 57);
        QVERIFY(!posted.attached);
    }

    void seesAttachedZips()
    {
        QVERIFY(IssueWatch::hasZip(QStringLiteral("[wildos-report-1541.zip](https://github.com/user-attachments/files/36508241/wildos-report-1541.zip)")));
        QVERIFY(IssueWatch::hasZip(QStringLiteral("Here https://github.com/user-attachments/files/1/renamed.ZIP")));
        QVERIFY(IssueWatch::hasZip(QStringLiteral("[x.zip](https://github.com/wildorigins/wildos/files/123/x.zip)")));
        QVERIFY(IssueWatch::hasZip(QStringLiteral("<a href=\"https://github.com/user-attachments/files/9/wildos-report-1000-2.zip\">zip</a>")));
    }

    void ignoresWhatIsNotAnAttachedZip()
    {
        QVERIFY(!IssueWatch::hasZip(QStringLiteral("drag `wildos-report-1000.zip` from your Downloads folder")));
        QVERIFY(!IssueWatch::hasZip(QStringLiteral("[Uploading wildos-report-1000.zip\u2026]()")));
        QVERIFY(!IssueWatch::hasZip(QStringLiteral("![video](https://github.com/user-attachments/assets/0b1c-4d)")));
        QVERIFY(!IssueWatch::hasZip(QStringLiteral("https://github.com/user-attachments/files/1/log.txt")));
        QVERIFY(!IssueWatch::hasZip(QStringLiteral("https://github.com/user-attachments/files/1/x.zip.txt")));
        QVERIFY(!IssueWatch::hasZip(QStringLiteral("https://example.com/files/1/x.zip")));
        QVERIFY(!IssueWatch::hasZip(QString()));
    }

    void findsAZipInTheIssueOrItsComments()
    {
        QVERIFY(!IssueWatch::attachedIn(issue(57, QStringLiteral("2026-11-14T10:03:00Z"), QStringLiteral("no zip"))));
        QVERIFY(IssueWatch::attachedIn(issue(57, QStringLiteral("2026-11-14T10:03:00Z"),
                                             QStringLiteral("[a.zip](https://github.com/user-attachments/files/5/a.zip)"))));
        const QByteArray comments = "[{\"body\":\"Thanks for the report\"},"
                                    "{\"body\":\"[wildos-report-1000.zip](https://github.com/user-attachments/files/7/wildos-report-1000.zip)\"}]";
        QVERIFY(IssueWatch::attachedIn(comments));
        QVERIFY(!IssueWatch::attachedIn("[{\"body\":\"Thanks\"}]"));
        QVERIFY(!IssueWatch::attachedIn("[]"));
        QVERIFY(!IssueWatch::attachedIn("{\"message\":\"API rate limit exceeded\"}"));
        QVERIFY(!IssueWatch::attachedIn("not json"));
    }

    void ignoresAnOlderIssueWithTheSameName()
    {
        const QByteArray reply = list({issue(40, QStringLiteral("2026-11-13T10:03:00Z"), QStringLiteral("wildos-report-1000.zip"))});
        QCOMPARE(IssueWatch::find(reply, zip, opened).number, 0);
    }

    void allowsAClockSlightlyAhead()
    {
        const QByteArray reply = list({issue(57, QStringLiteral("2026-11-14T09:59:00Z"), QStringLiteral("wildos-report-1000.zip"))});
        QCOMPARE(IssueWatch::find(reply, zip, opened).number, 57);
    }

    void ignoresPullRequests()
    {
        const QByteArray reply = list({issue(59, QStringLiteral("2026-11-14T10:03:00Z"), QStringLiteral("wildos-report-1000.zip"), true)});
        QCOMPARE(IssueWatch::find(reply, zip, opened).number, 0);
    }

    void ignoresAnotherNumberedZip()
    {
        const QByteArray reply = list({issue(57, QStringLiteral("2026-11-14T10:03:00Z"), QStringLiteral("wildos-report-1000-2.zip"))});
        QCOMPARE(IssueWatch::find(reply, zip, opened).number, 0);
    }

    void survivesNonsense()
    {
        QCOMPARE(IssueWatch::find("{\"message\":\"API rate limit exceeded\"}", zip, opened).number, 0);
        QCOMPARE(IssueWatch::find("not json", zip, opened).number, 0);
        QCOMPARE(IssueWatch::find(list({}), QString(), opened).number, 0);
    }
};

QTEST_GUILESS_MAIN(IssueWatchTest)
#include "issuewatch_test.moc"
