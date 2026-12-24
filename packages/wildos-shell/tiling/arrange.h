/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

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
// tools written for it read Loomra OS the same way.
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
    // The scrolling strip (KineticWE's Emerge, after niri): every window a
    // column on a strip that runs past the screen's edges, the screen a
    // view that slides along it. Opening or closing a window never resizes
    // another; only the view moves.
    Emerge,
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

// The scrolling strip's state, kept by the caller.
struct Strip {
    // Each window's column, in window order, 0 the leftmost. Windows that
    // share a column stack top to bottom in window order.
    QList<int> columns;
    // Each column's width as a share of the room's width.
    QList<double> widths;
    // How far the view has slid along the strip, in room widths (room
    // heights on a vertical strip).
    double offset = 0;
    // Runs top to bottom: columns become rows as wide as the room, and the
    // windows sharing one sit side by side.
    bool vertical = false;
};

// A new column's width, and the widths the width keys step through.
constexpr double stripDefaultWidth = 0.5;
QList<double> stripPresets();

// The place of each window on the strip, on screen: places off the room's
// left or right are outside it, and the caller decides what to do with them.
QList<QRectF> arrangeStrip(const QRectF &area, const Strip &strip, double outerGap, double innerGap);
// Where a column starts along the strip, in room widths.
double stripStart(const Strip &strip, int column);
// The view's offset after the least movement that shows all of a column.
double stripShow(const Strip &strip, int column);
// The view's offset that puts a column in the middle.
double stripCentre(const Strip &strip, int column);
// A window joining at index as a column of its own at position column
// (the columns from there on move one right).
Strip stripAddColumn(const Strip &strip, int index, int column, double width);
// A window joining at index into an existing column.
Strip stripAddToColumn(const Strip &strip, int index, int column);
// The window at index leaving; a column it leaves empty goes.
Strip stripRemove(const Strip &strip, int index);
// Two columns changing places, with their windows and widths.
Strip stripSwapColumns(const Strip &strip, int a, int b);
// The next or previous preset width after width (step +1 or -1).
double stripNextWidth(double width, int step);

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
