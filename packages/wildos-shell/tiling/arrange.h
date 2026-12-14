/*
    SPDX-FileCopyrightText: 2026 Wild OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QList>
#include <QRectF>
#include <QString>
#include <QStringList>

// The arrangements behind Settings > Multitasking > Arrange windows
// automatically, kept apart from KWin so they can be tested on their own.
// The layouts follow KineticWE's (https://github.com/theblack-don/KineticWE),
// and the names stored in kwinrc and sent over D-Bus are KineticWE's too, so
// tools written for it read Wild OS the same way.
namespace WildOS::Arrange
{

enum class Kind {
    Off,
    MasterStack,
    Columns,
    CenterTile,
    Stacked,
    Monocle,
    AutoGrid,
};

QString kindName(Kind kind);
Kind kindFromName(const QString &name, bool *ok = nullptr);
// What Settings and the on-screen message call it.
QString kindTitle(Kind kind);
// Every layout that arranges, in the order the next-layout key steps through.
QList<Kind> layoutKinds();

struct Params {
    double outerGap = 8;
    double innerGap = 8;
    // Main and side: the main column's share of the width.
    double mainRatio = 0.5;
    // Centre focus: the centre column's share.
    double centreRatio = 0.6;
    int mainCount = 1;
    // Columns: each window's column, in window order. Kept by the caller
    // across changes so adding a window never shuffles the others.
    QList<int> columns;
};

constexpr double minRatio = 0.15;
constexpr double maxRatio = 0.85;
constexpr int maxColumns = 3;

// The place of each of count windows, in order, inside area.
QList<QRectF> arrange(Kind kind, const QRectF &area, int count, const Params &params);

// Columns: the column for a window joining the end of the order. A new
// column while there are fewer than maxColumns, then the column of the
// window in use (focus, -1 for none), or the one with the fewest windows.
int columnForNew(const QList<int> &columns, int focus);
// Columns: renumbers columns 0..n-1 in the order they appear, after a
// window has left one empty.
QList<int> compactColumns(const QList<int> &columns);

}
