#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

// The newest note in Loomra OS Notes, for the Notes widget. Notes keeps each
// note as a Markdown file in a notebook folder under ~/Notes (wildos-notes
// NoteStore); the one changed last is the newest. Folders whose names start
// with a dot are Notes' own and never notebooks.
class LatestNote : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    // Notes is installed.
    Q_PROPERTY(bool available READ available CONSTANT)
    // Read the folder and follow changes only while the widget is shown.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    // The first lines under the title: { text, kind }, kind "todo", "done"
    // (a checklist line, ticked or not), "bullet" or "text".
    Q_PROPERTY(QVariantList lines READ lines NOTIFY changed)
    Q_PROPERTY(bool empty READ empty NOTIFY changed)

public:
    explicit LatestNote(QObject *parent = nullptr);

    bool available() const;
    bool active() const { return m_active; }
    void setActive(bool active);
    QString title() const { return m_title; }
    QVariantList lines() const { return m_lines; }
    bool empty() const { return m_path.isEmpty(); }

    Q_INVOKABLE void open() const;

Q_SIGNALS:
    void activeChanged();
    void changed();

private:
    void scan();
    void read(const QString &path);

    QString m_root;
    QFileSystemWatcher m_watcher;
    QTimer m_rescan;
    bool m_active = false;
    QString m_path;
    QString m_title;
    QVariantList m_lines;
};
