#pragma once

#include <QDBusContext>
#include <QDBusMessage>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>

#include <functional>

class CalendarEngine;

// Mail, Calendar, People and Tasks for other programs on this PC, such as an
// assistant, without opening a window: org.wildos.Mail.Data on the session
// bus, object /Data. One method, Call(method, json), answers with JSON; the
// methods are listed in dataservice.cpp. It lives in whichever copy of Mail
// is running (the window or the background copy), since only one may use the
// mail kept on this PC at a time.
class DataService : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wildos.Mail.Data")

public:
    explicit DataService(QObject *parent = nullptr);

    // The window takes the name over from the background copy; the
    // background copy lets it go when asked.
    bool publish(bool takeOver);

public Q_SLOTS:
    Q_SCRIPTABLE QString Call(const QString &method, const QString &json);

private:
    using Done = std::function<void(const QJsonValue &)>;
    using Fail = std::function<void(const QString &)>;

    void dispatch(const QString &method, const QJsonObject &args, const Done &done, const Fail &fail);

    void mailAccounts(const Done &done);
    void mailFolders(const QJsonObject &args, const Done &done);
    void mailList(const QJsonObject &args, const Done &done, const Fail &fail);
    void mailSearch(const QJsonObject &args, const Done &done, const Fail &fail);
    void mailRead(const QJsonObject &args, const Done &done, const Fail &fail);
    void mailSaveAttachments(const QJsonObject &args, const Done &done, const Fail &fail);
    void mailAct(const QJsonObject &args, const Done &done, const Fail &fail);
    void mailSend(const QJsonObject &args, const Done &done, const Fail &fail);

    void calendarList(const Done &done, const Fail &fail);
    void calendarEvents(const QJsonObject &args, const Done &done, const Fail &fail);
    void calendarEvent(const QJsonObject &args, const Done &done, const Fail &fail);
    void calendarSave(const QJsonObject &args, const Done &done, const Fail &fail);
    void calendarRemove(const QJsonObject &args, const Done &done, const Fail &fail);
    void calendarRespond(const QJsonObject &args, const Done &done, const Fail &fail);

    void peopleList(const QJsonObject &args, const Done &done, const Fail &fail);
    void peopleGet(const QJsonObject &args, const Done &done, const Fail &fail);
    void peopleSave(const QJsonObject &args, const Done &done, const Fail &fail);

    void tasksLists(const Done &done, const Fail &fail);
    void tasksList(const QJsonObject &args, const Done &done, const Fail &fail);
    void tasksAdd(const QJsonObject &args, const Done &done, const Fail &fail);
    void tasksUpdate(const QJsonObject &args, const Done &done, const Fail &fail);
    void tasksRemove(const QJsonObject &args, const Done &done, const Fail &fail);

    // Runs then() once ready() is true, or with ready() still false after
    // the wait; each caller says what not being ready means.
    void whenReady(const std::function<bool()> &ready, int waitMs, const std::function<void()> &then);
    // People and Tasks once their first load is in (whenReady, then settle).
    void peopleReady(const std::function<void()> &then);
    void tasksReady(const std::function<void()> &then);
    // Its own calendar engine, so asking for a month never moves the days
    // the Calendar window is showing.
    CalendarEngine *calendar();
    // Loads from..to in calendar() and runs then() when the events are in.
    void loadRange(const QDate &from, const QDate &to, const std::function<void()> &then);

    CalendarEngine *m_calendar = nullptr;
    bool m_peopleWarm = false;
    bool m_tasksWarm = false;
};
