// Touchpad scrolling on a Settings-like page: a long column of rows in a
// Flickable, with a full-window item drawn over it as Settings' navigation
// and the window's resize grips are. Wheel events are posted the way
// Wayland delivers them, several to a batch when the app was busy, and
// contentY is read every frame. A page scrolled down must never move up.

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QWheelEvent>

namespace
{

const char *page = R"(
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.UI as UI

Window {
    width: 900
    height: 600
    visible: true

    Flickable {
        id: flick
        objectName: "page"
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight + 32
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UI.ScrollBar {}

        ColumnLayout {
            id: column
            x: 24
            y: 4
            width: flick.width - 48
            spacing: 22

            Repeater {
                model: 12
                UI.Card {
                    Layout.fillWidth: true
                    ColumnLayout {
                        width: parent.width
                        spacing: 0
                        Repeater {
                            model: 5
                            UI.SettingRow {
                                Layout.fillWidth: true
                                title: "Setting " + index
                                description: "What it does, in a line"
                            }
                        }
                    }
                }
            }
        }
    }

    // Settings' navigation pane: fills the window over the page.
    Item {
        objectName: "cover"
        anchors.fill: parent
        z: 2
    }
}
)";

class Recorder : public QObject
{
public:
    QPointer<QQuickItem> flick;
    QList<qreal> frames;
    void attach(QQuickWindow *window)
    {
        connect(window, &QQuickWindow::afterAnimating, this, [this] {
            frames.append(flick->property("contentY").toReal());
        });
    }
    // Steps up the page while it was being scrolled down.
    int backSteps(qreal *worst) const
    {
        int count = 0;
        *worst = 0;
        for (qsizetype i = 1; i < frames.size(); ++i) {
            const qreal step = frames.at(i) - frames.at(i - 1);
            if (step < -0.5) {
                ++count;
                *worst = std::min(*worst, step);
            }
        }
        return count;
    }
};

}

class SmoothWheelTest : public QObject
{
    Q_OBJECT

    QQmlApplicationEngine *engine = nullptr;
    QQuickWindow *window = nullptr;
    QQuickItem *flick = nullptr;
    QElapsedTimer clock;
    QPointF where{450, 300};

    void post(Qt::ScrollPhase phase, int dy)
    {
        // Wayland: Begin and End carry no deltas and are not synthesized;
        // the updates come from the touchpad's fingers.
        const bool update = phase == Qt::ScrollUpdate;
        auto *event = new QWheelEvent(where, window->mapToGlobal(where), QPoint(0, dy), QPoint(0, dy * 4), Qt::NoButton,
                                      Qt::NoModifier, phase, false,
                                      update ? Qt::MouseEventSynthesizedBySystem : Qt::MouseEventNotSynthesized);
        event->setTimestamp(1000 + clock.elapsed());
        QCoreApplication::postEvent(window, event);
    }

    void frames(int ms)
    {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            QTest::qWait(1);
        }
    }

private Q_SLOTS:
    void initTestCase()
    {
        clock.start();
        engine = new QQmlApplicationEngine(this);
        engine->addImportPath(QStringLiteral(WILDOS_UI_QML_DIR));
        engine->loadData(page);
        QVERIFY(!engine->rootObjects().isEmpty());
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        flick = window->findChild<QQuickItem *>(QStringLiteral("page"));
        QVERIFY(flick);
        QVERIFY(flick->property("contentHeight").toReal() > 3 * flick->height());
    }

    void init()
    {
        flick->setProperty("contentY", 0.0);
        frames(200);
    }

    void flicksInARow_data()
    {
        QTest::addColumn<bool>("covered");
        QTest::addColumn<int>("busy");
        QTest::newRow("page alone, busy") << false << 0;
        QTest::newRow("page alone, glide under way") << false << 40;
        QTest::newRow("covered like Settings, busy") << true << 0;
        QTest::newRow("covered like Settings, glide under way") << true << 40;
    }

    // A flick, the fingers lift, and they flick again. With `busy` 0 the
    // app was still drawing, so the end of one gesture and the start of
    // the next arrive together, as on a slow PC the first time a page is
    // scrolled; otherwise the next gesture comes once the glide is moving.
    void flicksInARow()
    {
        QFETCH(bool, covered);
        QFETCH(int, busy);
        window->findChild<QQuickItem *>(QStringLiteral("cover"))->setVisible(covered);
        Recorder recorder;
        recorder.flick = flick;
        recorder.attach(window);
        for (int flickCount = 0; flickCount < 4; ++flickCount) {
            if (flickCount == 0) {
                post(Qt::ScrollBegin, 0);
            }
            for (int i = 0; i < 8; ++i) {
                post(Qt::ScrollUpdate, -14);
                QTest::qWait(8);
                QCoreApplication::processEvents();
            }
            post(Qt::ScrollEnd, 0);
            if (busy > 0) {
                frames(busy);
            }
            post(Qt::ScrollBegin, 0);
            post(Qt::ScrollUpdate, -14);
            frames(60);
        }
        post(Qt::ScrollEnd, 0);
        frames(1500);
        qreal worst = 0;
        const int back = recorder.backSteps(&worst);
        qInfo().noquote() << "frames" << recorder.frames.size() << "end" << flick->property("contentY").toReal()
                          << "steps back" << back << "worst" << worst;
        QCOMPARE(back, 0);
    }

    // A quick flick goes on after the fingers lift, whatever is drawn over
    // the page (Settings' navigation, a window's resize grips).
    void glidesOn_data()
    {
        QTest::addColumn<bool>("covered");
        QTest::newRow("page alone") << false;
        QTest::newRow("covered like Settings") << true;
    }

    void glidesOn()
    {
        QFETCH(bool, covered);
        window->findChild<QQuickItem *>(QStringLiteral("cover"))->setVisible(covered);
        post(Qt::ScrollBegin, 0);
        for (int i = 0; i < 8; ++i) {
            post(Qt::ScrollUpdate, -14);
            QTest::qWait(8);
            QCoreApplication::processEvents();
        }
        QTest::qWait(4);
        QCoreApplication::processEvents();
        const qreal lifted = flick->property("contentY").toReal();
        post(Qt::ScrollEnd, 0);
        frames(1500);
        const qreal rest = flick->property("contentY").toReal();
        qInfo().noquote() << "fingers lifted at" << lifted << "came to rest at" << rest;
        QVERIFY(rest > lifted + 100);
    }
};

QTEST_MAIN(SmoothWheelTest)
#include "smoothwheel_test.moc"
