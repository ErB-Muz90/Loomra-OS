#pragma once

#include <QElapsedTimer>
#include <QIcon>
#include <QPainterPath>
#include <QPointF>
#include <QSizeF>
#include <QString>

#include <utility>

class QPainter;

// The window a Windows app opens in while Windows mode gets it ready
// (boards 9.11 to 9.13, WinAppLaunch*.dc.html): a title bar with the app's
// icon, name and the "Windows" chip, and the W from start-up drawing
// itself, a light running laps round it while Windows connects. The line
// under the app's name says what is happening now (Rail decides the words
// from the launch's real stage); when a stage takes clearly longer than it
// usually does on this PC, it says why and offers a way out.
//
// The timings are the board's: its keyframes are percentages of a 9 s
// loop, evaluated here against the real moment of the click, so the
// sequence looks the same however long Windows takes. The app's arrival is
// a short crossfade drawn by RailWindow, so the app takes input at once.
class LoadingView
{
public:
    enum class Hit { None, Drag, Minimise, Maximise, Close, Cancel, Details, Retry, EndAndReopen, KeepWaiting };

    LoadingView();

    void start(const QString &appName, const QIcon &icon, bool reducedMotion);
    // What is happening now ("Signing in to Windows") and, apart from it,
    // anything that changes every second ("about 20 s left"): a new `words`
    // fades in over the old, a new `extra` simply replaces it.
    void setStatus(const QString &words, const QString &extra);
    // Taking longer than usual: the reason in plain words, and how far
    // along it is (0 to 100) when there is anything to measure; -1 for no
    // bar.
    void setSlow(bool slow);
    void setReason(const QString &reason, int percent, const QString &progress);
    // The app's window is here and only has to draw: from now on opening is
    // not slow, whatever the clock says (unless it already showed as slow).
    void arrive() { m_arrived = !slow(); }
    // The launch is over without the app: the loading window says why and
    // offers Try again and Close (the slow state's layout).
    void setEnded(const QString &heading, const QString &reason);
    // The app came after all.
    void clearEnded();
    bool ended() const { return m_ended; }
    // The app is already running in Windows with no window (#253): the
    // loading window asks whether to end it and open the app again, or
    // keep waiting (the slow state's layout, the light still).
    void setAsking(const QString &heading, const QString &question);
    void clearAsking() { m_asking = false; }
    bool asking() const { return m_asking; }
    // The window it took was not the app's after all.
    void unarrive() { m_arrived = false; }

    // Whether anything moves, so the window keeps asking for frames.
    bool animating() const;
    bool slow() const;
    // The window has finished fading in (wlwin), so its frame stays as it is.
    bool settled() const { return m_still || seconds() > 0.3; }

    // The frame, glow and title bar (background) and the W and its words
    // (foreground), so a caller can keep the first and redraw the second.
    void paint(QPainter &p, const QSizeF &size, bool background = true, bool foreground = true) const;
    // What changes while the light runs its laps: the mark, and the line
    // under it until opening turns slow.
    QRectF steadyArea(const QSizeF &size) const;
    Hit hitTest(const QPointF &at, const QSizeF &size) const;
    void setHover(Hit hit) { m_hover = hit; }
    Hit hover() const { return m_hover; }

private:
    double seconds() const;
    double introPercent() const;
    void paintTitleBar(QPainter &p, const QSizeF &size) const;
    void paintMark(QPainter &p, const QPointF &origin, double x, double t) const;
    QRectF buttonRect(Hit which, const QSizeF &size) const;
    // The two buttons of the slow, ended and asking states, with what each
    // does.
    std::pair<std::pair<QString, Hit>, std::pair<QString, Hit>> buttons() const;

    QElapsedTimer m_clock;
    QString m_app;
    QIcon m_icon;
    bool m_still = false;
    QString m_words;
    QString m_extra;
    QString m_previousWords;
    double m_wordsAt = -1;
    bool m_slow = false;
    bool m_arrived = false;
    bool m_ended = false;
    bool m_asking = false;
    QString m_endedHeading;
    QString m_reason;
    int m_percent = -1;
    QString m_progress;
    Hit m_hover = Hit::None;
    QPainterPath m_w;
    QPainterPath m_spark;
    double m_length = 441;
    // The reason's height, measured once for the slow state's steady area.
    mutable QString m_measured;
    mutable double m_measuredHeight = 0;
};
