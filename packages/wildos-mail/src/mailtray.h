#pragma once

#include <QObject>

class KStatusNotifierItem;
class QAction;

// Mail's icon in the taskbar's corner, as Outlook has, for as long as Mail
// runs: behind the arrow while its window is open, and out on the taskbar
// while Mail carries on with its window closed, so checking mail in the
// background is never invisible. A click opens Mail; its menu has Open
// Mail, Work offline and Quit Mail.
class MailTray : public QObject
{
    Q_OBJECT

public:
    explicit MailTray(QObject *parent = nullptr);

    void setWindowShown(bool shown);
    // The token the taskbar sent with the last click, for the window to
    // come forward with.
    QString activationToken() const;

Q_SIGNALS:
    void openRequested();
    void quitRequested();

private:
    void update();

    KStatusNotifierItem *m_item;
    QAction *m_offline;
    bool m_windowShown = false;
};
