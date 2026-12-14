/*
    SPDX-FileCopyrightText: 2026 Wild OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "arrange.h"

#include <QCoreApplication>
#include <QMap>

#include <algorithm>
#include <cmath>

namespace WildOS::Arrange
{

namespace
{

struct Names {
    Kind kind;
    const char *name;
};

constexpr Names names[] = {
    {Kind::Off, "Off"},
    {Kind::MasterStack, "MasterStack"},
    {Kind::Columns, "Columns"},
    {Kind::CenterTile, "CenterTile"},
    {Kind::Stacked, "Stacked"},
    {Kind::Monocle, "Monocle"},
    {Kind::AutoGrid, "AutoGrid"},
};

// Cells are worked out as fractions of the room, then gaps go in: the outer
// gap around the room, half the inner gap on each side of an edge two
// windows share. Edges are rounded to whole pixels so neighbours meet
// exactly at any scale.
QList<QRectF> place(const QList<QRectF> &cells, const QRectF &area, const Params &params)
{
    const QRectF room = area.adjusted(params.outerGap, params.outerGap, -params.outerGap, -params.outerGap);
    const double half = params.innerGap / 2;
    constexpr double edge = 1e-6;
    QList<QRectF> out;
    out.reserve(cells.size());
    for (const QRectF &cell : cells) {
        double left = room.left() + cell.left() * room.width();
        double top = room.top() + cell.top() * room.height();
        double right = room.left() + cell.right() * room.width();
        double bottom = room.top() + cell.bottom() * room.height();
        if (cell.left() > edge) {
            left += half;
        }
        if (cell.top() > edge) {
            top += half;
        }
        if (cell.right() < 1 - edge) {
            right -= half;
        }
        if (cell.bottom() < 1 - edge) {
            bottom -= half;
        }
        left = std::round(left);
        top = std::round(top);
        right = std::round(right);
        bottom = std::round(bottom);
        out.append(QRectF(left, top, std::max(1.0, right - left), std::max(1.0, bottom - top)));
    }
    return out;
}

// count cells stacked top to bottom in the column x..x+width.
void column(QList<QRectF> &cells, double x, double width, int count)
{
    for (int i = 0; i < count; ++i) {
        cells.append(QRectF(x, double(i) / count, width, 1.0 / count));
    }
}

QList<QRectF> masterStack(int count, const Params &params)
{
    QList<QRectF> cells;
    const int mains = std::clamp(params.mainCount, 1, count);
    if (mains == count) {
        column(cells, 0, 1, count);
        return cells;
    }
    const double ratio = std::clamp(params.mainRatio, minRatio, maxRatio);
    column(cells, 0, ratio, mains);
    column(cells, ratio, 1 - ratio, count - mains);
    return cells;
}

// The main windows in a centre column with the rest shared between a stack
// on each side, first to the right. With one window beyond the main ones it
// is a main column on the left and that window on the right.
QList<QRectF> centerTile(int count, const Params &params)
{
    QList<QRectF> cells;
    const int mains = std::clamp(params.mainCount, 1, count);
    const double ratio = std::clamp(params.centreRatio, minRatio, maxRatio);
    if (count == mains) {
        column(cells, 0, 1, count);
        return cells;
    }
    if (count == mains + 1) {
        column(cells, 0, ratio, mains);
        column(cells, ratio, 1 - ratio, 1);
        return cells;
    }
    const int extra = count - mains;
    const int right = (extra + 1) / 2;
    const int left = extra - right;
    const double side = (1 - ratio) / 2;
    column(cells, side, ratio, mains);
    // Window order after the main ones alternates right, left, right, ...
    QList<QRectF> rightCells;
    QList<QRectF> leftCells;
    column(rightCells, side + ratio, side, right);
    column(leftCells, 0, side, left);
    for (int i = 0; i < extra; ++i) {
        cells.append(i % 2 == 0 ? rightCells[i / 2] : leftCells[i / 2]);
    }
    return cells;
}

QList<QRectF> stacked(int count)
{
    QList<QRectF> cells;
    column(cells, 0, 1, count);
    return cells;
}

QList<QRectF> monocle(int count)
{
    return QList<QRectF>(count, QRectF(0, 0, 1, 1));
}

// The smallest near-square grid that holds every window. Cells the windows
// do not fill go to the first window, which runs down the left column.
// Four windows go round clockwise.
QList<QRectF> autoGrid(int count)
{
    if (count == 1) {
        return monocle(1);
    }
    if (count == 2) {
        return {QRectF(0, 0, 0.5, 1), QRectF(0.5, 0, 0.5, 1)};
    }
    if (count == 4) {
        return {QRectF(0, 0, 0.5, 0.5), QRectF(0.5, 0, 0.5, 0.5), QRectF(0.5, 0.5, 0.5, 0.5), QRectF(0, 0.5, 0.5, 0.5)};
    }
    const int cols = int(std::ceil(std::sqrt(double(count))));
    const int rows = (count + cols - 1) / cols;
    const int span = std::min(rows, 1 + cols * rows - count);
    const double w = 1.0 / cols;
    const double h = 1.0 / rows;
    QList<QRectF> cells;
    cells.append(QRectF(0, 0, w, span * h));
    for (int r = 0; r < rows && cells.size() < count; ++r) {
        for (int c = 0; c < cols && cells.size() < count; ++c) {
            if (c == 0 && r < span) {
                continue;
            }
            cells.append(QRectF(c * w, r * h, w, h));
        }
    }
    return cells;
}

QList<QRectF> columns(int count, const Params &params)
{
    QList<int> cols = params.columns.mid(0, count);
    while (cols.size() < count) {
        cols.append(columnForNew(cols, -1));
    }
    cols = compactColumns(cols);
    const int n = *std::max_element(cols.begin(), cols.end()) + 1;
    QList<int> inColumn(n, 0);
    for (int c : cols) {
        ++inColumn[c];
    }
    QList<int> seen(n, 0);
    QList<QRectF> cells;
    for (int c : cols) {
        const double h = 1.0 / inColumn[c];
        cells.append(QRectF(double(c) / n, seen[c] * h, 1.0 / n, h));
        ++seen[c];
    }
    return cells;
}

}

QString kindName(Kind kind)
{
    for (const Names &n : names) {
        if (n.kind == kind) {
            return QString::fromLatin1(n.name);
        }
    }
    return QStringLiteral("Off");
}

Kind kindFromName(const QString &name, bool *ok)
{
    for (const Names &n : names) {
        if (name.compare(QLatin1String(n.name), Qt::CaseInsensitive) == 0) {
            if (ok) {
                *ok = true;
            }
            return n.kind;
        }
    }
    if (ok) {
        *ok = false;
    }
    return Kind::Off;
}

QString kindTitle(Kind kind)
{
    switch (kind) {
    case Kind::Off:
        return QCoreApplication::translate("Tiling", "Windows arranged by hand");
    case Kind::MasterStack:
        return QCoreApplication::translate("Tiling", "Main and side");
    case Kind::Columns:
        return QCoreApplication::translate("Tiling", "Columns");
    case Kind::CenterTile:
        return QCoreApplication::translate("Tiling", "Centre focus");
    case Kind::Stacked:
        return QCoreApplication::translate("Tiling", "Stacked");
    case Kind::Monocle:
        return QCoreApplication::translate("Tiling", "One at a time");
    case Kind::AutoGrid:
        return QCoreApplication::translate("Tiling", "Grid");
    }
    return {};
}

QList<Kind> layoutKinds()
{
    return {Kind::MasterStack, Kind::Columns, Kind::CenterTile, Kind::Stacked, Kind::Monocle, Kind::AutoGrid};
}

QList<QRectF> arrange(Kind kind, const QRectF &area, int count, const Params &params)
{
    if (count <= 0 || kind == Kind::Off || area.isEmpty()) {
        return {};
    }
    QList<QRectF> cells;
    switch (kind) {
    case Kind::Off:
        return {};
    case Kind::MasterStack:
        cells = masterStack(count, params);
        break;
    case Kind::Columns:
        cells = columns(count, params);
        break;
    case Kind::CenterTile:
        cells = centerTile(count, params);
        break;
    case Kind::Stacked:
        cells = stacked(count);
        break;
    case Kind::Monocle:
        cells = monocle(count);
        break;
    case Kind::AutoGrid:
        cells = autoGrid(count);
        break;
    }
    return place(cells, area, params);
}

int columnForNew(const QList<int> &columns, int focus)
{
    const QList<int> cols = compactColumns(columns);
    const int n = cols.isEmpty() ? 0 : *std::max_element(cols.begin(), cols.end()) + 1;
    if (n < maxColumns) {
        return n;
    }
    if (focus >= 0 && focus < cols.size()) {
        return cols[focus];
    }
    QMap<int, int> sizes;
    for (int c : cols) {
        ++sizes[c];
    }
    int best = cols.first();
    for (auto it = sizes.cbegin(); it != sizes.cend(); ++it) {
        if (it.value() < sizes.value(best)) {
            best = it.key();
        }
    }
    return best;
}

QList<int> compactColumns(const QList<int> &columns)
{
    QList<int> used = columns;
    std::sort(used.begin(), used.end());
    used.erase(std::unique(used.begin(), used.end()), used.end());
    QList<int> out;
    out.reserve(columns.size());
    for (int c : columns) {
        out.append(int(std::lower_bound(used.begin(), used.end(), c) - used.begin()));
    }
    return out;
}

}
