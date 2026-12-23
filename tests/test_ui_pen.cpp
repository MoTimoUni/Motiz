// Stift und Finger so, wie sie vom System kommen: über das Fenster, nicht direkt an die Zeichenfläche.
#include "uihelpers.h"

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
    static QWidget *btn(Ui &u, const char *name) { return u.w->findChild<QToolButton *>(name); }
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
    void penScrollsLists()
    {
        // Seitenliste lässt sich mit dem Stift bedienen
        Ui u;
        QVERIFY(u.open(foreignPdf(6)));
        QListView *list = nullptr;
        for (QListView *l : u.w->findChild<Sidebar *>()->findChildren<QListView *>())
            if (qobject_cast<PageModel *>(l->model()))
                list = l;
        QVERIFY(list);
        const QRect r = list->visualRect(list->model()->index(1, 0));
        tap(u, list->viewport(), r.center());
        QCOMPARE(u.c()->currentPage(), 1);
    }
};
UI_TEST_MAIN(TestUiPen)
#include "test_ui_pen.moc"
