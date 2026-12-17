#pragma once

#include <QHash>
#include <QString>
#include <QtGlobal>

// Where one launch is on its way to the app's window, and how long each part
// usually takes on this PC. The agent says which stage Windows is at and what
// it has learned from earlier launches; wildos-rdp moves the stage on by
// itself for what only it sees (connecting, the app's window arriving). From
// that come the words the loading window shows, whether a stage is really
// taking longer than usual, and when the launch is overdue.
//
// Times are milliseconds on one steady clock, passed in, so the rules can be
// tested without waiting.
class LaunchProgress
{
public:
    enum Stage { Unknown = -1, Starting = 0, Preparing, SigningIn, Opening, Almost };

    static Stage stageOf(const QString &id);
    static QString idOf(Stage stage);

    // The launch reached wildos-rdp now; `stage` when already known.
    void begin(qint64 now, Stage stage = Unknown);

    // From the agent: the stage, seconds since the click, seconds left until
    // the app shows (-1 unknown) and the usual seconds of each stage on this
    // PC, by stage id. Never moves the stage back.
    void update(Stage stage, double elapsed, double remaining, const QHash<QString, double> &expected, qint64 now);
    // wildos-rdp's own news: true when it moved the stage on.
    bool advance(Stage stage, qint64 now);
    // The window the app showed went before it drew: the app is opening
    // again, which is the one time the stage goes back.
    void reopen(qint64 now);
    // The app is started afresh (#253: a stuck copy was ended first): it is
    // opening, and opening's time counts from now.
    void startAgain(qint64 now);

    Stage stage() const { return m_stage; }
    // Seconds in the stage so far.
    double inStage(qint64 now) const { return (now - m_stageAt) / 1000.0; }
    // The usual seconds for a stage on this PC, or -1.
    double expected(Stage stage) const;
    // When a stage counts as taking longer than usual, in seconds in it.
    double slowAfter(Stage stage) const;
    bool slow(qint64 now) const { return inStage(now) >= slowAfter(m_stage); }
    // Whole seconds left by the agent's estimate, or -1 when there is none
    // or it has run out (never a countdown below zero).
    int remaining(qint64 now) const;
    // How far along, 0 to 100, or -1 with no estimate.
    int percent(qint64 now) const;
    // Seconds since the click, as near as wildos-rdp knows it.
    double sinceClick(qint64 now) const { return (now - m_clickAt) / 1000.0; }
    // When the launch is overdue: twice its usual time, and never sooner
    // than half a minute past it; with nothing learned, a generous time for
    // the stage it is at.
    qint64 deadline() const;
    bool heardFromAgent() const { return m_heard; }

private:
    Stage m_stage = Unknown;
    qint64 m_begunAt = 0;
    qint64 m_stageAt = 0;
    qint64 m_clickAt = 0;
    bool m_heard = false;
    double m_remaining = -1;
    double m_total = -1;
    qint64 m_remainingAt = 0;
    QHash<QString, double> m_expected;
};
