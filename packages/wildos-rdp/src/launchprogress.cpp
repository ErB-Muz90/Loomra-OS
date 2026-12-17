#include "launchprogress.h"

#include <algorithm>
#include <cmath>

namespace
{
const char *const ids[] = {"starting", "preparing", "signing_in", "opening", "almost"};

// With nothing learned yet: well past what each stage takes on a slow PC
// (a cold boot's 40 to 60 s, a first sign-in's 10 s), so "taking longer"
// is never said of an ordinary start.
double defaultSlow(LaunchProgress::Stage stage)
{
    switch (stage) {
    case LaunchProgress::Starting: return 90;
    case LaunchProgress::Preparing: return 60;
    case LaunchProgress::SigningIn: return 25;
    case LaunchProgress::Opening: return 25;
    case LaunchProgress::Almost: return 10;
    case LaunchProgress::Unknown: break;
    }
    return 25;
}

// Seconds from entering a stage to the launch being overdue, when no total
// is known.
double defaultDeadline(LaunchProgress::Stage stage)
{
    switch (stage) {
    case LaunchProgress::Starting: return 240;
    case LaunchProgress::Preparing: return 180;
    case LaunchProgress::SigningIn: return 90;
    case LaunchProgress::Opening: return 60;
    case LaunchProgress::Almost: return 30;
    case LaunchProgress::Unknown: break;
    }
    return 240;
}
}

LaunchProgress::Stage LaunchProgress::stageOf(const QString &id)
{
    for (int i = 0; i < int(std::size(ids)); ++i) {
        if (id == QLatin1String(ids[i])) {
            return Stage(i);
        }
    }
    return Unknown;
}

QString LaunchProgress::idOf(Stage stage)
{
    return stage == Unknown ? QString() : QString::fromLatin1(ids[stage]);
}

void LaunchProgress::begin(qint64 now, Stage stage)
{
    m_begunAt = now;
    m_stageAt = now;
    m_clickAt = now;
    m_stage = stage;
}

void LaunchProgress::update(Stage stage, double elapsed, double remaining, const QHash<QString, double> &expected, qint64 now)
{
    if (!m_heard && elapsed >= 0) {
        // The click was before wildos-rdp heard of the launch; the agent's
        // clock says by how much.
        m_clickAt = std::min(m_begunAt, now - qint64(std::lround(elapsed * 1000)));
    }
    m_heard = true;
    for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
        if (it.value() > 0) {
            m_expected.insert(it.key(), it.value());
        }
    }
    if (remaining >= 0) {
        m_remaining = remaining;
        m_remainingAt = now;
        m_total = std::max(0.0, elapsed) + remaining;
    }
    advance(stage, now);
}

bool LaunchProgress::advance(Stage stage, qint64 now)
{
    if (stage == Unknown || stage <= m_stage) {
        return false;
    }
    m_stage = stage;
    m_stageAt = now;
    return true;
}

void LaunchProgress::reopen(qint64 now)
{
    if (m_stage > Opening) {
        m_stage = Opening;
        m_stageAt = now;
    }
}

void LaunchProgress::startAgain(qint64 now)
{
    m_stage = Opening;
    m_stageAt = now;
}

double LaunchProgress::expected(Stage stage) const
{
    return stage == Unknown ? -1 : m_expected.value(idOf(stage), -1);
}

double LaunchProgress::slowAfter(Stage stage) const
{
    const double usual = expected(stage);
    return usual > 0 ? usual * 1.5 + 3 : defaultSlow(stage);
}

int LaunchProgress::remaining(qint64 now) const
{
    if (m_remaining < 0) {
        return -1;
    }
    const double left = m_remaining - (now - m_remainingAt) / 1000.0;
    return left >= 1 ? int(std::ceil(left)) : -1;
}

int LaunchProgress::percent(qint64 now) const
{
    if (m_total <= 0) {
        return -1;
    }
    // Past the estimate it holds just short of the end rather than claim
    // the app is open.
    return std::clamp(int(sinceClick(now) / m_total * 100), 0, 95);
}

qint64 LaunchProgress::deadline() const
{
    const qint64 byStage = m_stageAt + qint64(defaultDeadline(m_stage) * 1000);
    if (m_total <= 0) {
        return byStage;
    }
    const qint64 byTotal = m_clickAt + qint64(std::max(m_total * 2, m_total + 30) * 1000);
    // A stage reached late (Windows took its time to start) still gets the
    // time that stage needs.
    const double usual = expected(m_stage);
    const qint64 stageFloor = usual > 0 ? m_stageAt + qint64(std::max(usual * 2, usual + 30) * 1000) : 0;
    return std::max(byTotal, stageFloor);
}
