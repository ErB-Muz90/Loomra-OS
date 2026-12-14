/*
    SPDX-FileCopyrightText: 2026 Wild OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "arrange.h"

#include <QTest>

using namespace WildOS::Arrange;

class TilingArrangeTest : public QObject
{
    Q_OBJECT

private:
    static Params noGaps()
    {
        Params p;
        p.outerGap = 0;
        p.innerGap = 0;
        return p;
    }

    // No two places overlap and together they fill the room exactly.
    static void checkFills(const QList<QRectF> &rects, const QRectF &room)
    {
        double total = 0;
        for (int i = 0; i < rects.size(); ++i) {
            QVERIFY(room.contains(rects[i]));
            total += rects[i].width() * rects[i].height();
            for (int j = i + 1; j < rects.size(); ++j) {
                QVERIFY2(!rects[i].intersects(rects[j]), qPrintable(QStringLiteral("%1 and %2 overlap").arg(i).arg(j)));
            }
        }
        QCOMPARE(total, room.width() * room.height());
    }

private Q_SLOTS:
    void names()
    {
        for (Kind kind : layoutKinds()) {
            bool ok = false;
            QCOMPARE(kindFromName(kindName(kind), &ok), kind);
            QVERIFY(ok);
        }
        bool ok = true;
        QCOMPARE(kindFromName(QStringLiteral("Emerge"), &ok), Kind::Off);
        QVERIFY(!ok);
        QCOMPARE(kindFromName(QStringLiteral("masterstack")), Kind::MasterStack);
    }

    void fillsTheRoom_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("count");
        for (Kind kind : layoutKinds()) {
            if (kind == Kind::Monocle) {
                continue;
            }
            for (int n = 1; n <= 10; ++n) {
                QTest::addRow("%s %d", qPrintable(kindName(kind)), n) << int(kind) << n;
            }
        }
    }

    void fillsTheRoom()
    {
        QFETCH(int, kind);
        QFETCH(int, count);
        const QRectF room(0, 0, 1200, 900);
        const QList<QRectF> rects = arrange(Kind(kind), room, count, noGaps());
        QCOMPARE(rects.size(), count);
        checkFills(rects, room);
    }

    void masterStack()
    {
        const QRectF room(100, 50, 1000, 800);
        Params p = noGaps();
        p.mainRatio = 0.6;
        const QList<QRectF> r = arrange(Kind::MasterStack, room, 3, p);
        QCOMPARE(r[0], QRectF(100, 50, 600, 800));
        QCOMPARE(r[1], QRectF(700, 50, 400, 400));
        QCOMPARE(r[2], QRectF(700, 450, 400, 400));
        // The ratio is kept within bounds.
        p.mainRatio = 2;
        QCOMPARE(arrange(Kind::MasterStack, room, 2, p)[0].width(), 850.0);
    }

    void gaps()
    {
        Params p;
        p.outerGap = 10;
        p.innerGap = 8;
        const QList<QRectF> r = arrange(Kind::MasterStack, QRectF(0, 0, 1000, 500), 2, p);
        QCOMPARE(r[0], QRectF(10, 10, 486, 480));
        QCOMPARE(r[1], QRectF(504, 10, 486, 480));
        QCOMPARE(r[1].left() - r[0].right(), 8.0);
    }

    void centerTile()
    {
        const QRectF room(0, 0, 1000, 600);
        Params p = noGaps();
        p.centreRatio = 0.6;
        // One beyond the main window: main on the left, the other on the right.
        QList<QRectF> r = arrange(Kind::CenterTile, room, 2, p);
        QCOMPARE(r[0], QRectF(0, 0, 600, 600));
        QCOMPARE(r[1], QRectF(600, 0, 400, 600));
        // More: main in the centre, the rest right, left, right.
        r = arrange(Kind::CenterTile, room, 4, p);
        QCOMPARE(r[0], QRectF(200, 0, 600, 600));
        QCOMPARE(r[1], QRectF(800, 0, 200, 300));
        QCOMPARE(r[2], QRectF(0, 0, 200, 600));
        QCOMPARE(r[3], QRectF(800, 300, 200, 300));
    }

    void autoGrid()
    {
        const QRectF room(0, 0, 1200, 600);
        QList<QRectF> r = arrange(Kind::AutoGrid, room, 3, noGaps());
        QCOMPARE(r[0], QRectF(0, 0, 600, 600));
        QCOMPARE(r[1], QRectF(600, 0, 600, 300));
        QCOMPARE(r[2], QRectF(600, 300, 600, 300));
        // Four go round clockwise.
        r = arrange(Kind::AutoGrid, room, 4, noGaps());
        QCOMPARE(r[2], QRectF(600, 300, 600, 300));
        QCOMPARE(r[3], QRectF(0, 300, 600, 300));
        // Eight: a 3 by 3 grid with the first window two rows tall.
        r = arrange(Kind::AutoGrid, room, 8, noGaps());
        QCOMPARE(r[0], QRectF(0, 0, 400, 400));
    }

    void monocle()
    {
        const QRectF room(0, 0, 800, 600);
        for (const QRectF &r : arrange(Kind::Monocle, room, 4, noGaps())) {
            QCOMPARE(r, room);
        }
    }

    void columns()
    {
        QList<int> cols;
        for (int i = 0; i < 3; ++i) {
            cols.append(columnForNew(cols, -1));
        }
        QCOMPARE(cols, (QList<int>{0, 1, 2}));
        // Full: the window in use decides, else the column with fewest.
        QCOMPARE(columnForNew(cols, 1), 1);
        cols.append(0);
        QCOMPARE(columnForNew(cols, -1), 1);
        QCOMPARE(compactColumns({0, 2, 2, 5}), (QList<int>{0, 1, 1, 2}));

        Params p = noGaps();
        p.columns = {0, 1, 2, 1};
        const QList<QRectF> r = arrange(Kind::Columns, QRectF(0, 0, 900, 600), 4, p);
        QCOMPARE(r[0], QRectF(0, 0, 300, 600));
        QCOMPARE(r[1], QRectF(300, 0, 300, 300));
        QCOMPARE(r[3], QRectF(300, 300, 300, 300));
        QCOMPARE(r[2], QRectF(600, 0, 300, 600));
    }

    void nothingToArrange()
    {
        QVERIFY(arrange(Kind::Off, QRectF(0, 0, 100, 100), 3, Params()).isEmpty());
        QVERIFY(arrange(Kind::Columns, QRectF(0, 0, 100, 100), 0, Params()).isEmpty());
        QVERIFY(arrange(Kind::Columns, QRectF(), 2, Params()).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TilingArrangeTest)
#include "tilingarrangetest.moc"
