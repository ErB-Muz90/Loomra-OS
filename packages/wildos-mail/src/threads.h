#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

// What working out conversations needs of a message, copied off the list
// so the work can run on another thread.
struct ThreadInput {
    QString key;
    // Camel's hashes of its Message-ID and of those it answers.
    quint64 id = 0;
    QList<quint64> references;
    QString topic;
    bool reply = false;
    qint64 date = 0;
    QList<uint> people;
};

// Which conversation each message is in, by key. Messages go together when
// one names another in In-Reply-To or References, or when both name the
// same earlier message. A reply that names nothing (some phones and web
// forms leave the headers out) joins the latest message with the same
// subject from the last 14 days that shares someone with it, other than
// the person reading. A conversation's number is the smallest Message-ID
// hash in it, which stays the same as messages come and go.
QHash<QString, quint64> buildThreads(const QList<ThreadInput> &rows, const QSet<uint> &own);
