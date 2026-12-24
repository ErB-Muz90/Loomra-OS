/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QObject>
#include <QStringList>

namespace WildOS
{

class Tiling;

// org.kde.KWin /Tiling, the interface KineticWE has, so the taskbar, quick
// settings and Settings use it, and so do tools made for KineticWE. The
// calls without "For" work on the desktop in use on the active screen.
class TilingBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.KWin.Tiling")

public:
    explicit TilingBus(Tiling *tiling);
    ~TilingBus() override;

public Q_SLOTS:
    Q_SCRIPTABLE QString currentLayout() const;
    Q_SCRIPTABLE QString currentLayoutDisplay() const;
    Q_SCRIPTABLE QStringList enabledLayouts() const;
    Q_SCRIPTABLE void setLayout(const QString &kind);
    Q_SCRIPTABLE void cycleLayout();
    Q_SCRIPTABLE QString layoutFor(const QString &desktopId, const QString &outputName) const;
    Q_SCRIPTABLE void setLayoutFor(const QString &desktopId, const QString &outputName, const QString &kind);
    Q_SCRIPTABLE void toggleFloat();
    // Windows by KWin's internal id (Window::internalId).
    Q_SCRIPTABLE void floatWindow(const QString &windowId);
    // kind may also be "Resume" in setLayout(For) and here: the layout the
    // desktop had last.
    Q_SCRIPTABLE void arrangeWith(const QString &windowId, const QString &kind);

Q_SIGNALS:
    Q_SCRIPTABLE void layoutChanged(const QString &kind);
    Q_SCRIPTABLE void enabledLayoutsChanged(const QStringList &kinds);
    Q_SCRIPTABLE void layoutsChanged();

private:
    Tiling *m_tiling;
};

}
