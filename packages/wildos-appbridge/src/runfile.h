#pragma once

#include "runcheck.h"

#include <QObject>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QRectF>
#include <QString>

// "Do you want to run this file?" for a Linux program, script or installer
// that didn't come from the Store, as Windows asks before an .exe from the
// internet runs. Scripts and installers run in Terminal so their questions
// can be answered; programs just start.
class RunFile : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // ask, or cannot (with message saying why)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QString fileName READ fileName CONSTANT)
    Q_PROPERTY(QString fromText READ fromText CONSTANT)
    // The site it was downloaded from, when the browser noted it.
    Q_PROPERTY(QString site READ site CONSTANT)
    // program, script or installer
    Q_PROPERTY(QString kind READ kind CONSTANT)
    Q_PROPERTY(bool canEdit READ canEdit CONSTANT)
    Q_PROPERTY(bool safeBox READ safeBox CONSTANT)

public:
    explicit RunFile(QObject *parent = nullptr);

    // Set before QML first asks for the singleton.
    static void setFile(const QString &path, bool safeBox);

    QString state() const { return m_state; }
    QString message() const { return m_message; }
    QString fileName() const;
    QString fromText() const;
    QString site() const { return m_site; }
    QString kind() const;
    bool canEdit() const;
    bool safeBox() const { return m_safeBox; }

    Q_INVOKABLE void run();
    Q_INVOKABLE void edit();
    Q_INVOKABLE void runInSafeBox();
    Q_INVOKABLE void close();
    Q_INVOKABLE void setDialogGeometry(QQuickWindow *window, const QRectF &rect, qreal radius);

Q_SIGNALS:
    void stateChanged();

private:
    void cannot(const QString &message);
    bool runProgram();
    bool runScript();

    static QString s_path;
    static bool s_safeBox;

    QString m_path;
    RunCheck::Kind m_kind = RunCheck::Kind::None;
    QString m_site;
    bool m_safeBox = false;
    QString m_state = QStringLiteral("ask");
    QString m_message;
};
