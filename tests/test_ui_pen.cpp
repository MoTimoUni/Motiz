// Stift und Finger so, wie sie vom System kommen: über das Fenster, nicht direkt an die Zeichenfläche.
#include "uihelpers.h"
#include "ui/Stretcher.h"

#include <qpa/qwindowsysteminterface.h>
#include <qpa/qwindowsysteminterface_p.h>

class TestUiPen : public QObject {
    Q_OBJECT
    ulong m_time = 5000;
    void sys(Ui &u, QPointF inWindow, Qt::MouseButtons b, double pressure, bool eraser = false)
    {
        QWindow *w = u.w->windowHandle();
        const double k = w->devicePixelRatio(); // das System rechnet in echten Pixeln
        QWindowSystemInterface::handleTabletEvent(
            w, m_time += 8, Ui::pen(eraser), inWindow * k, w->mapToGlobal(inWindow) * k, b, pressure, 0, 0, 0, 0, 0, Qt::NoModifier);
        QWindowSystemInterface::sendWindowSystemEvents(QEventLoop::AllEvents);
    }
    void prox(Ui &u, bool in)
    {
        QWindowSystemInterface::handleTabletEnterLeaveProximityEvent(u.w->windowHandle(), m_time += 8, Ui::pen(), in);
        QWindowSystemInterface::sendWindowSystemEvents(QEventLoop::AllEvents);
    }
    void tap(Ui &u, QWidget *w, QPointF local = {-1, -1})
    {
        if (local.x() < 0)
            local = QRectF(w->rect()).center();
        const QPointF p = w->mapTo(u.w.get(), local);
        sys(u, p, Qt::NoButton, 0);
        sys(u, p, Qt::LeftButton, 0.4);
        sys(u, p + QPointF(0.6, 0.4), Qt::LeftButton, 0.5);
        sys(u, p + QPointF(0.6, 0.4), Qt::NoButton, 0);
        QCoreApplication::processEvents();
    }
    void line(Ui &u, QPointF a, QPointF b, Qt::MouseButtons btn = Qt::LeftButton, bool eraser = false)
    {
        const auto map = [&](QPointF p) { return u.c()->mapTo(u.w.get(), u.at(p)); };
        sys(u, map(a), btn & ~Qt::LeftButton, 0, eraser);
        for (int i = 0; i <= 30; ++i)
            sys(u, map(a + (b - a) * i / 30), btn, 0.5, eraser);
        sys(u, map(b), btn & ~Qt::LeftButton, 0, eraser);
        QCoreApplication::processEvents();
    }
    static QWidget *btn(Ui &u, const char *name) { return u.w->findChild<QWidget *>(name); }
private slots:
    void initTestCase()
    {
        // wie die echten Plattformen (Wayland, X11): unbehandelte Stiftereignisse werden zu Mausklicks
        QWindowSystemInterfacePrivate::TabletEvent::setPlatformSynthesizesMouse(false);
    }
    void penOnPaperAndButtons()
    {
        Ui u;
        u.note();
        prox(u, true);
        line(u, {100, 100}, {250, 140});
        QCOMPARE(u.items(), 1);
        QVERIFY(QLineF(u.last()->pts.last().pos(), {250, 140}).length() < 1);
        // Schweben allein schreibt nicht
        for (int i = 0; i < 20; ++i)
            sys(u, u.c()->mapTo(u.w.get(), u.at({100.0 + i, 300})), Qt::NoButton, 0);
        QCOMPARE(u.items(), 1);
        // Stifttaste beim Schweben: ebenfalls nichts, mit Aufsetzen radiert sie
        sys(u, u.c()->mapTo(u.w.get(), u.at({150, 113})), Qt::MiddleButton, 0);
        sys(u, u.c()->mapTo(u.w.get(), u.at({160, 116})), Qt::MiddleButton, 0);
        sys(u, u.c()->mapTo(u.w.get(), u.at({160, 116})), Qt::NoButton, 0);
        QCOMPARE(u.items(), 1);
        line(u, {175, 80}, {175, 160}, Qt::LeftButton | Qt::MiddleButton);
        QCOMPARE(u.items(), 2);
        // Radiererende
        line(u, {130, 80}, {130, 160}, Qt::LeftButton, true);
        QCOMPARE(u.items(), 3);
        // Knöpfe mit dem Stift bedienen
        tap(u, btn(u, "btn-undo"));
        QCOMPARE(u.items(), 2);
        tap(u, btn(u, "btn-redo"));
        QCOMPARE(u.items(), 3);
        tap(u, btn(u, "btn-select"));
        QCOMPARE(u.t()->tool(), Tool::Select);
        prox(u, false);
    }
    // Windows und Browser melden bei gedrückter Taste nur sie, nicht auch die Spitze. Dass der Stift aufsitzt, sagt der Druck.
    void buttonInsteadOfTip_data()
    {
        QTest::addColumn<int>("button");
        QTest::newRow("Stifttaste") << int(Qt::RightButton);
        QTest::newRow("Radiererende im Browser") << int(Qt::TaskButton);
    }
    void buttonInsteadOfTip()
    {
        QFETCH(int, button);
        const Qt::MouseButtons b = Qt::MouseButton(button);
        Ui u;
        u.note();
        prox(u, true);
        const auto at = [&](QPointF p) { return u.c()->mapTo(u.w.get(), u.at(p)); };
        line(u, {100, 100}, {300, 100});
        QCOMPARE(u.items(), 1);
        // In der Luft: nichts
        for (int y = 80; y <= 120; y += 4)
            sys(u, at({140, double(y)}), b, 0);
        QVERIFY(!u.c()->isDrawing());
        sys(u, at({140, 120}), Qt::NoButton, 0);
        QCOMPARE(u.items(), 1);
        // Aufgesetzt radiert sie, auch wenn der erste Punkt noch keinen Druck hat
        for (const double x : {170.0, 230.0}) {
            sys(u, at({x, 80}), Qt::NoButton, 0);
            if (x > 200)
                sys(u, at({x, 80}), b, 0);
            for (int y = 80; y <= 120; y += 2)
                sys(u, at({x, double(y)}), b, 0.4);
            QVERIFY(u.c()->isDrawing());
            // Windows meldet die Taste beim Abheben manchmal noch einen Moment
            sys(u, at({x, 120}), b, 0);
            QVERIFY(!u.c()->isDrawing());
            sys(u, at({x, 120}), Qt::NoButton, 0);
            QCOMPARE(u.items(), x > 200 ? 3 : 2);
        }
        // Danach schreibt die Spitze wieder. Kommt die Taste mitten im Strich dazu, bleibt es ein Strich
        sys(u, at({100, 200}), Qt::NoButton, 0);
        for (int x = 100; x <= 200; x += 4)
            sys(u, at({double(x), 200}), x < 140 || x > 170 ? Qt::MouseButtons(Qt::LeftButton) : b, 0.5);
        sys(u, at({200, 200}), Qt::NoButton, 0);
        QCOMPARE(u.items(), 4);
        QVERIFY(QLineF(u.last()->pts.first().pos(), {100, 200}).length() < 1 && QLineF(u.last()->pts.last().pos(), {200, 200}).length() < 1);
        QCOMPARE(u.t()->tool(), Tool::Pen);
        // Andere Belegung der Taste
        if (button == Qt::RightButton) {
            u.t()->barrelTool = Tool::Select;
            const QVector<QPointF> box{{90, 190}, {210, 190}, {210, 210}, {90, 210}, {90, 190}};
            for (int i = 0; i + 1 < box.size(); ++i)
                for (int k = 0; k <= 10; ++k)
                    sys(u, at(box[i] + (box[i + 1] - box[i]) * k / 10), b, 0.4);
            sys(u, at({90, 190}), Qt::NoButton, 0);
            QVERIFY(u.c()->hasSelection());
            QCOMPARE(u.items(), 4);
        }
        prox(u, false);
    }
    void penOnWheel()
    {
        Ui u;
        u.note();
        QuickWheel *q = u.w->wheel();
        tap(u, q, q->centerPos());
        QVERIFY(q->expanded());
        tap(u, q, q->penPos(3));
        QCOMPARE(u.t()->penIndex(), 3);
        QCOMPARE(u.items(), 0);
        // Verschieben mit dem Stift hinterlässt keinen Strich auf dem Papier
        const QPointF c = q->mapTo(u.w.get(), q->centerPos());
        const QPoint before = q->pos();
        sys(u, c, Qt::NoButton, 0);
        for (int i = 0; i <= 20; ++i)
            sys(u, c + QPointF(-10 * i, -6 * i), Qt::LeftButton, 0.5);
        sys(u, c + QPointF(-200, -120), Qt::NoButton, 0);
        QVERIFY2((q->pos() - before - QPoint(-200, -120)).manhattanLength() < 14, qPrintable(QStringLiteral("%1 %2").arg(q->x() - before.x()).arg(q->y() - before.y())));
        QCOMPARE(u.items(), 0);
        QVERIFY(q->expanded());
    }
    void strokeMayLeaveThePaper()
    {
        // Strich läuft bis über die Werkzeugleiste: kein Knopf darf auslösen, Strich bleibt ein Strich
        Ui u;
        u.note();
        const QPointF a = u.c()->mapTo(u.w.get(), u.at({100, 100}));
        const QPointF b = btn(u, "btn-select")->mapTo(u.w.get(), QPointF(20, 20));
        sys(u, a, Qt::NoButton, 0);
        for (int i = 0; i <= 40; ++i)
            sys(u, a + (b - a) * i / 40, Qt::LeftButton, 0.5);
        sys(u, b, Qt::NoButton, 0);
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.t()->tool(), Tool::Pen);
    }
    void palmOnButtonsIsIgnored()
    {
        Ui u;
        u.note();
        line(u, {100, 100}, {200, 100});
        const QPoint undo = btn(u, "btn-undo")->mapTo(u.w.get(), QPoint(20, 20));
        const auto touchTap = [&] {
            QTest::touchEvent(u.w->windowHandle(), Ui::finger()).press(1, undo);
            QTest::touchEvent(u.w->windowHandle(), Ui::finger()).release(1, undo);
            QCoreApplication::processEvents();
        };
        touchTap(); // direkt nach dem Schreiben: Handballen
        QCOMPARE(u.items(), 1);
        waitPenIdle();
        touchTap(); // Finger darf
        QCOMPARE(u.items(), 0);
    }
    void panelClosesWhenWriting()
    {
        Ui u;
        u.note();
        QWidget *shapes = btn(u, "btn-shapes");
        tap(u, shapes);
        QCOMPARE(u.t()->tool(), Tool::Shape);
        tap(u, shapes);
        auto *p = u.w->findChild<ShapePanel *>();
        QVERIFY(p->isVisible());
        const int before = u.items();
        line(u, {60, 300}, {160, 360}); // daneben: Feld zu
        QVERIFY(!p->isVisible());
        line(u, {60, 300}, {160, 360});
        QVERIFY(u.items() > before);
        QCOMPARE(u.last()->type, ItemType::Shape);
    }
    void penPullsSpaceAndTypes()
    {
        Ui u;
        u.note();
        auto *s = u.w->findChild<Stretcher *>();
        emit u.w->findChild<ExtendPanel *>()->stretch(0, Template{Template::Dots}, ExtendPanel::ThisPage);
        QVERIFY(s->active());
        QTest::qWait(320);
        const QPointF a = s->mapTo(u.w.get(), s->grip()), b = a + QPointF(110, 0);
        sys(u, a, Qt::NoButton, 0);
        for (int i = 0; i <= 20; ++i)
            sys(u, a + (b - a) * i / 20, Qt::LeftButton, 0.5);
        const double pulled = s->fraction();
        sys(u, b, Qt::NoButton, 0);
        QVERIFY(pulled > 0.05);
        QVERIFY(u.d()->page(0).ext.r > 20);
        QCOMPARE(u.items(), 0); // nichts gemalt
        tap(u, btn(u, "stretch-done"));
        QVERIFY(!s->active());
        // Zahl mit dem Stift antippen
        auto *panel = u.w->findChild<PenPanel *>();
        panel->edit(0);
        panel->popup(btn(u, "btn-undo"));
        QTest::qWait(250);
        auto *w = panel->findChild<ValueSlider *>("pen-width");
        tap(u, w, w->valueRect().center());
        QTRY_VERIFY(btn(u, "number"));
        QTest::keyClicks(btn(u, "number"), "7");
        QTest::keyClick(btn(u, "number"), Qt::Key_Return);
        QCOMPARE(w->value(), 7.0);
    }
    void penScrollsLists()
    {
        // Seitenliste lässt sich mit dem Stift bedienen
        Ui u;
        QVERIFY(u.open(foreignPdf(6)));
        PageGrid *g = u.w->findChild<Sidebar *>()->grid();
        tap(u, g, g->pageRect(1).center());
        QCOMPARE(u.c()->currentPage(), 1);
    }
};
UI_TEST_MAIN(TestUiPen)
#include "test_ui_pen.moc"
