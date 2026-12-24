// Nur unter Windows: Das System erzeugt Finger und Stift selbst. Die Eingaben laufen also durch Windows und Qt
// bis zur App, wie auf einem echten Tablet. Braucht einen Bildschirm: QT_QPA_PLATFORM=windows test_windows
#include "uihelpers.h"

#include <QLibrary>
#include <QThread>
#include <qt_windows.h>

namespace {
// Seit Windows 10 1809; zur Laufzeit gesucht, damit ältere Kopfdateien genügen
struct Injector {
    using Create = void *(WINAPI *)(DWORD, ULONG, int);
    using Inject = BOOL(WINAPI *)(void *, const POINTER_TYPE_INFO *, UINT32);
    Create create = Create(QLibrary::resolve("user32", "CreateSyntheticPointerDevice"));
    Inject inject = Inject(QLibrary::resolve("user32", "InjectSyntheticPointerInput"));
    // Vor dem Programmstart anlegen: Qt schaut beim Start nach, ob es einen Touchscreen gibt
    void *touch = create ? create(PT_TOUCH, 2, 1) : nullptr;
    void *pen = create ? create(PT_PEN, 1, 1) : nullptr;
} g_in;
} // namespace

class TestWindows : public QObject {
    Q_OBJECT
    static POINT native(Ui &u, QPointF inWindow)
    {
        QWindow *w = u.w->windowHandle();
        const QPointF p = w->mapToGlobal(inWindow) * w->devicePixelRatio();
        return {LONG(std::lround(p.x())), LONG(std::lround(p.y()))};
    }
    static QPointF onPaper(Ui &u, QPointF pt) { return u.c()->mapTo(u.w.get(), u.at(pt)); }
    static bool send(void *dev, POINTER_INPUT_TYPE type, POINT at, DWORD flags, double pressure = 0.5)
    {
        POINTER_TYPE_INFO i{};
        i.type = type;
        POINTER_INFO &p = type == PT_PEN ? i.penInfo.pointerInfo : i.touchInfo.pointerInfo;
        p.pointerType = type;
        p.pointerId = 1;
        p.ptPixelLocation = at;
        p.pointerFlags = flags;
        if (type == PT_PEN) {
            i.penInfo.penMask = PEN_MASK_PRESSURE;
            i.penInfo.pressure = UINT32(pressure * 1024);
        } else {
            i.touchInfo.touchMask = TOUCH_MASK_CONTACTAREA | TOUCH_MASK_PRESSURE;
            i.touchInfo.pressure = 512;
            i.touchInfo.rcContact = {at.x - 6, at.y - 6, at.x + 6, at.y + 6};
        }
        if (!g_in.inject(dev, &i, 1)) {
            qWarning("Eingabe abgelehnt, Fehler %lu", GetLastError());
            return false;
        }
        QThread::msleep(8);
        return true;
    }
    static bool stroke(Ui &u, void *dev, POINTER_INPUT_TYPE type, QPointF a, QPointF b, int steps = 24)
    {
        return stroke(dev, type, native(u, a), native(u, b), steps); // vorher umrechnen: Beim Fensterschieben wandert der Bezug mit
    }
    static bool stroke(void *dev, POINTER_INPUT_TYPE type, POINT from, POINT to, int steps = 24)
    {
        constexpr DWORD on = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
        // Eigener Faden: Solange Windows ein Fenster verschiebt, steht die App in dessen Schleife und könnte nicht loslassen
        bool ok = true;
        const std::unique_ptr<QThread> hand(QThread::create([&] {
            const auto at = [&](double t) { return POINT{LONG(from.x + (to.x - from.x) * t), LONG(from.y + (to.y - from.y) * t)}; };
            if (type == PT_PEN)
                ok = send(dev, type, from, POINTER_FLAG_INRANGE | POINTER_FLAG_UPDATE, 0);
            ok = ok && send(dev, type, from, on | POINTER_FLAG_DOWN, 0.2);
            for (int i = 1; i <= steps && ok; ++i)
                ok = send(dev, type, at(double(i) / steps), on | POINTER_FLAG_UPDATE, 0.2 + 0.7 * i / steps);
            ok = send(dev, type, to, POINTER_FLAG_UP | (type == PT_PEN ? POINTER_FLAG_INRANGE : 0), 0) && ok;
            if (type == PT_PEN) // wegnehmen
                send(dev, type, to, POINTER_FLAG_UPDATE, 0);
        }));
        hand->start();
        while (!hand->isFinished())
            QTest::qWait(5);
        QTest::qWait(60);
        return ok;
    }
    static bool tap(Ui &u, QPointF p) { return stroke(u, g_in.touch, PT_TOUCH, p, p, 2); }
    static bool ready(Ui &u)
    {
        SetCursorPos(0, 0);
        u.w->move(20, 20);
        u.w->raise();
        u.w->activateWindow();
        return QTest::qWaitForWindowActive(u.w.get());
    }

private slots:
    void initTestCase()
    {
        if (QGuiApplication::platformName() != "windows")
            QSKIP("Braucht einen echten Bildschirm");
        const QScreen *s = QGuiApplication::primaryScreen();
        qInfo("Bildschirm %d x %d, Faktor %.2f, Touch-Kennung 0x%x", s->size().width(), s->size().height(), s->devicePixelRatio(), GetSystemMetrics(SM_DIGITIZER));
        for (const QInputDevice *d : QInputDevice::devices())
            qInfo("Gerät: %s", qPrintable(d->name()));
        if (!g_in.touch || !g_in.pen)
            QSKIP("Dieses Windows kann keine Eingaben erzeugen");
    }
    void penWritesWithPressure()
    {
        Ui u({940, 640});
        u.note();
        QVERIFY(ready(u));
        QVERIFY(stroke(u, g_in.pen, PT_PEN, onPaper(u, {120, 120}), onPaper(u, {320, 180}), 40));
        QTRY_COMPARE(u.items(), 1);
        const auto &pts = u.last()->pts;
        QVERIFY(QLineF(pts.first().pos(), {120, 120}).length() < 2 && QLineF(pts.last().pos(), {320, 180}).length() < 2);
        // Beim Abheben läuft der Strich dünn aus, am stärksten ist er kurz davor
        const float most = std::max_element(pts.begin(), pts.end(), [](const auto &a, const auto &b) { return a.p < b.p; })->p;
        qInfo("Druck %.2f bis %.2f", pts.first().p, most);
        QVERIFY(std::abs(pts.first().p - 0.2) < 0.06 && most > 0.75);
        u.shot("win-stift");
    }
    void fingerMovesPaper()
    {
        Ui u({940, 640});
        u.note();
        QVERIFY(ready(u));
        u.c()->setZoomPercent(200);
        u.c()->goToPage(0, 200);
        QTest::qWait(100);
        const auto v = u.c()->view();
        const QPointF m = u.c()->mapTo(u.w.get(), QPointF(u.c()->rect().center()));
        QVERIFY(stroke(u, g_in.touch, PT_TOUCH, m + QPointF(0, 120), m - QPointF(0, 60)));
        QCOMPARE(u.items(), 0);
        QVERIFY(qFuzzyCompare(u.c()->view().scale, v.scale));
        qInfo("Papier um %.0f verschoben", u.c()->view().offset.y() - v.offset.y());
        QVERIFY(std::abs(u.c()->view().offset.y() - v.offset.y()) > 120);
    }
    void fingerHitsWindowButtons()
    {
        Ui u({940, 640});
        u.note();
        QVERIFY(ready(u));
        QWidget *max = u.find("btn-winmax");
        QVERIFY(tap(u, u.mid(max)));
        QTRY_VERIFY(u.w->isMaximized());
        QTest::qWait(300);
        // Die Taskleiste bleibt frei
        const QRect a = u.w->screen()->availableGeometry();
        qInfo() << "voll:" << u.w->frameGeometry() << "frei:" << a;
        QVERIFY(a.adjusted(-1, -1, 1, 1).contains(u.w->frameGeometry()));
        QVERIFY(tap(u, u.mid(max)));
        QTRY_VERIFY(!u.w->isMaximized());
    }
    void systemMoveIgnoresFinger()
    {
        // Darum verschiebt HeaderBar das Fenster beim Finger selbst. Kann Windows es eines Tages, fällt es hier auf.
        struct Bar : QWidget {
            void mousePressEvent(QMouseEvent *) override { started = windowHandle()->startSystemMove(); }
            bool started = false;
        } bar;
        bar.setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        bar.setGeometry(100, 100, 300, 200);
        bar.show();
        QVERIFY(QTest::qWaitForWindowActive(&bar));
        const QPoint was = bar.pos();
        const auto px = [&](QPoint p) { p = (QPointF(bar.mapToGlobal(p)) * bar.devicePixelRatioF()).toPoint(); return POINT{p.x(), p.y()}; };
        QVERIFY(stroke(g_in.touch, PT_TOUCH, px({150, 100}), px({230, 160})));
        QTest::qWait(300);
        qInfo() << "Windows selbst: begonnen" << bar.started << "von" << was << "nach" << bar.pos();
        QVERIFY(bar.started);
        QCOMPARE(bar.pos(), was);
    }
    void fingerMovesWindow()
    {
        Ui u({800, 560});
        u.note();
        QVERIFY(ready(u));
        const QPoint free = u.headerGrip();
        QVERIFY(!free.isNull());
        const QPoint was = u.w->pos();
        QVERIFY(stroke(u, g_in.touch, PT_TOUCH, free, QPointF(free) + QPointF(70, 50)));
        QTest::qWait(300);
        qInfo() << "Fenster von" << was << "nach" << u.w->pos();
        QVERIFY(QLineF(was + QPoint(70, 50), u.w->pos()).length() < 6);
        // Größer ziehen an der Ecke unten rechts
        const QSize size = u.w->size();
        const QPointF corner(size.width() - 14, size.height() - 14);
        QVERIFY(stroke(u, g_in.touch, PT_TOUCH, corner, corner + QPointF(60, 40)));
        qInfo() << "Größe von" << size << "nach" << u.w->size();
        QVERIFY(std::abs(u.w->width() - size.width() - 60) < 6 && std::abs(u.w->height() - size.height() - 40) < 6);
    }
};

UI_TEST_MAIN(TestWindows)
#include "test_windows.moc"
