/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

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
    {Kind::Emerge, "Emerge"},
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
        return QCoreApplication::translate("Tiling", "Arrange by hand");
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
    case Kind::Emerge:
        return QCoreApplication::translate("Tiling", "Scrolling strip");
    }
    return {};
}

QList<Kind> layoutKinds()
{
    return {Kind::MasterStack, Kind::Columns, Kind::CenterTile, Kind::Stacked, Kind::Monocle, Kind::AutoGrid, Kind::Emerge};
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
    case Kind::Emerge:
        // Placed by arrangeStrip, which needs the strip's own state.
        return {};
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

namespace WildOS::Arrange
{

QList<double> stripPresets()
{
    return {1.0 / 3, 0.5, 2.0 / 3, 1.0};
}

double stripStart(const Strip &strip, int column)
{
    double x = 0;
    for (int c = 0; c < column && c < strip.widths.size(); ++c) {
        x += strip.widths[c];
    }
    return x;
}

double stripShow(const Strip &strip, int column)
{
    if (column < 0 || column >= strip.widths.size()) {
        return strip.offset;
    }
    const double left = stripStart(strip, column);
    const double right = left + strip.widths[column];
    double offset = strip.offset;
    if (right - left >= 1 || left < offset) {
        offset = left;
    } else if (right > offset + 1) {
        offset = right - 1;
    }
    return std::max(0.0, offset);
}

double stripCentre(const Strip &strip, int column)
{
    if (column < 0 || column >= strip.widths.size()) {
        return strip.offset;
    }
    return std::max(0.0, stripStart(strip, column) + strip.widths[column] / 2 - 0.5);
}

QList<QRectF> arrangeStrip(const QRectF &area, const Strip &strip, double outerGap, double innerGap)
{
    const int count = strip.columns.size();
    if (count == 0 || area.isEmpty()) {
        return {};
    }
    // A vertical strip is a sideways one with the axes swapped.
    if (strip.vertical) {
        Strip sideways = strip;
        sideways.vertical = false;
        const auto swap = [](const QRectF &r) {
            return QRectF(r.y(), r.x(), r.height(), r.width());
        };
        QList<QRectF> rects = arrangeStrip(swap(area), sideways, outerGap, innerGap);
        for (QRectF &r : rects) {
            r = swap(r);
        }
        return rects;
    }
    // Every column keeps half the inner gap on both sides, so the view's
    // edges get the outer gap whichever column is at them.
    const double half = innerGap / 2;
    const double side = std::max(0.0, outerGap - half);
    const QRectF room = area.adjusted(side, outerGap, -side, -outerGap);
    const int columnCount = strip.widths.size();
    QList<int> inColumn(columnCount, 0);
    for (int c : strip.columns) {
        if (c >= 0 && c < columnCount) {
            ++inColumn[c];
        }
    }
    QList<int> seen(columnCount, 0);
    QList<QRectF> out;
    out.reserve(count);
    for (int c : strip.columns) {
        if (c < 0 || c >= columnCount) {
            out.append(QRectF());
            continue;
        }
        const double x = room.left() + (stripStart(strip, c) - strip.offset) * room.width();
        const double w = strip.widths[c] * room.width();
        const double h = room.height() / inColumn[c];
        double left = x + half;
        double right = x + w - half;
        double top = room.top() + seen[c] * h + (seen[c] > 0 ? half : 0);
        double bottom = room.top() + (seen[c] + 1) * h - (seen[c] < inColumn[c] - 1 ? half : 0);
        ++seen[c];
        left = std::round(left);
        right = std::round(right);
        top = std::round(top);
        bottom = std::round(bottom);
        out.append(QRectF(left, top, std::max(1.0, right - left), std::max(1.0, bottom - top)));
    }
    return out;
}

Strip stripAddColumn(const Strip &strip, int index, int column, double width)
{
    Strip out = strip;
    column = std::clamp(column, 0, int(out.widths.size()));
    for (int &c : out.columns) {
        if (c >= column) {
            ++c;
        }
    }
    out.widths.insert(column, width);
    out.columns.insert(std::clamp(index, 0, int(out.columns.size())), column);
    return out;
}

Strip stripAddToColumn(const Strip &strip, int index, int column)
{
    if (column < 0 || column >= strip.widths.size()) {
        return stripAddColumn(strip, index, strip.widths.size(), stripDefaultWidth);
    }
    Strip out = strip;
    out.columns.insert(std::clamp(index, 0, int(out.columns.size())), column);
    return out;
}

Strip stripRemove(const Strip &strip, int index)
{
    if (index < 0 || index >= strip.columns.size()) {
        return strip;
    }
    Strip out = strip;
    const int column = out.columns.takeAt(index);
    if (!out.columns.contains(column) && column >= 0 && column < out.widths.size()) {
        out.widths.removeAt(column);
        for (int &c : out.columns) {
            if (c > column) {
                --c;
            }
        }
        // The view stays where it was, short of showing empty strip.
        double total = 0;
        for (double w : out.widths) {
            total += w;
        }
        out.offset = std::clamp(out.offset, 0.0, std::max(0.0, total - 1));
    }
    return out;
}

Strip stripSwapColumns(const Strip &strip, int a, int b)
{
    if (a < 0 || b < 0 || a >= strip.widths.size() || b >= strip.widths.size() || a == b) {
        return strip;
    }
    Strip out = strip;
    for (int &c : out.columns) {
        if (c == a) {
            c = b;
        } else if (c == b) {
            c = a;
        }
    }
    out.widths.swapItemsAt(a, b);
    return out;
}

double stripNextWidth(double width, int step)
{
    const QList<double> presets = stripPresets();
    if (step > 0) {
        for (double p : presets) {
            if (p > width + 0.01) {
                return p;
            }
        }
        return presets.first();
    }
    for (int i = presets.size() - 1; i >= 0; --i) {
        if (presets[i] < width - 0.01) {
            return presets[i];
        }
    }
    return presets.last();
}

}
