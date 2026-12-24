#pragma once

#include <QObject>
#include <QQmlEngine>

// Every warning and error a Loomra OS app shows in a Dialog, kept so Settings
// can list them later, as Windows keeps its message boxes in the event log.
// One JSON object per line in $XDG_STATE_HOME/wildos/errors.jsonl
// (~/.local/state/wildos/errors.jsonl):
//
//   {"when":"2026-12-04T10:15:02.123Z","severity":"error",
//    "app":"wildos-files","desktop":"org.wildos.files","name":"Files",
//    "title":"Couldn't copy","body":"There isn't enough space on USB."}
//
// Lines are only ever added at the end. Once the file passes 256 KiB the
// oldest lines go, leaving about half of it.
class MessageLog : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit MessageLog(QObject *parent = nullptr);

    // severity is "warning" or "error"; anything else is not kept.
    Q_INVOKABLE void record(const QString &severity, const QString &title, const QString &body) const;
    // Puts plain text on the clipboard (Ctrl+C on a dialog).
    Q_INVOKABLE void copy(const QString &text) const;
};
