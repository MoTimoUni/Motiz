// Bilder aller Fenster und Einstellfelder (hell, dunkel, Hochformat, hohe Auflösung)
// und Messungen: Verzögerung beim Schreiben, Blättern in großen Dateien.
#include "uihelpers.h"

#include "ui/SettingsDialog.h"

#include <QElapsedTimer>

class TestUiLook : public QObject {
    Q_OBJECT
    static ItemList richItems()
    {
        ItemList l;
        const PenKind kinds[] = {PenKind::Ballpoint, PenKind::Fountain, PenKind::Calligraphy, PenKind::Brush, PenKind::Pencil};
        const QColor cols[] = {Qt::black, QColor("#123C9C"), QColor("#5B2A86"), QColor("#C1272D"), QColor("#444444")};
        for (int i = 0; i < 5; ++i)
            l << makeStroke(kinds[i], {60, 110.0 + 45 * i}, cols[i], i == 3 ? 7 : i == 2 ? 6 : i == 1 ? 2.4 : 1.6);
        l << makeStroke(PenKind::Highlighter, {60, 330}, QColor(255, 224, 59), 14, 0.5);
        l << makeShape(ShapeKind::Ellipse, {320, 100, 120, 70}, QColor("#1F3A5F"), QColor(80, 160, 255, 60));
        l << makeShape(ShapeKind::Arrow, {320, 200, 130, 40}, QColor("#C1272D"));
        l << makeShape(ShapeKind::Star, {470, 100, 80, 80}, QColor("#D08700"), QColor(255, 210, 80, 120));
        l << makeText("Zellbiologie, Vorlesung 3\nDie Mitochondrien stellen ATP her.", {320, 270, 230, 60}, 14);
        l << makeTable({60, 400, 480, 120}, 4, 3);
        return l;
    }
private slots:
    void windows()
    {
        for (int dark = 0; dark < 2; ++dark) {
            theme::setDark(dark);
            const QString s = dark ? "-dunkel" : "";
            Ui u;
            u.c()->setDark(dark);
            u.note(Template::Grid);
            u.d()->addItems(0, richItems());
            u.shot("note" + s);
            u.t()->setTool(Tool::Select);
            u.c()->select(0, {u.d()->page(0).items[6]});
            u.shot("auswahlleiste" + s);
        }
        theme::setDark(false);
    }
    void panels()
    {
        for (int dark = 0; dark < 2; ++dark) {
            theme::setDark(dark);
            Ui u({1280, 860}, false);
            u.c()->setDark(dark);
            u.note(Template::Blank);
            int i = 0;
            for (PopupPanel *p : u.w->findChildren<PopupPanel *>()) {
                QWidget *anchor = u.w->findChild<QToolButton *>("btn-shapes");
                p->popup(anchor);
                QTest::qWait(30);
                QVERIFY(p->isVisible());
                QVERIFY2(p->parentWidget()->rect().contains(p->geometry()), p->metaObject()->className());
                u.shot(QStringLiteral("feld-%1-%2%3").arg(i++).arg(p->metaObject()->className(), dark ? "-dunkel" : ""), p);
            }
            SettingsDialog s(u.t(), u.w->findChild<SyncService *>(), u.w.get());
            s.show();
            u.shot(dark ? "einstellungen-dunkel" : "einstellungen", &s);
            s.findChild<QTabWidget *>()->setCurrentIndex(1);
            u.shot(dark ? "einstellungen2-dunkel" : "einstellungen2", &s);
        }
        theme::setDark(false);
    }
    void portrait()
    {
        // Surface hochkant: 2880x1920 bei 200 % -> 960 breit
        Ui u({960, 1400});
        QVERIFY(u.open(foreignPdf(3)));
        u.shot("hochkant");
        u.w->resize(720, 900);
        u.shot("schmal");
        // Leisten dürfen nicht breiter werden als das Fenster
        QCOMPARE(u.w->width(), 720);
    }
    void writingLatency()
    {
        // Seite mit sehr viel Handschrift: Kosten je Stiftereignis samt Neuzeichnen
        Ui u({1440, 960});
        u.note(Template::Lined);
        ItemList l;
        for (int i = 0; i < 1500; ++i) {
            ItemPtr s = makeStroke(i % 3 ? PenKind::Ballpoint : PenKind::Fountain, {0, 0}, Qt::black, 1.4);
            l << transformed(*s, QTransform::fromScale(0.16, 0.3) * QTransform::fromTranslate(30 + (i % 15) * 36, 60 + (i / 15) * 7.4));
        }
        u.d()->setAutosave(false);
        u.d()->addItems(0, l);
        QTest::qWait(600);
        // Neuzeichnen sofort auslösen, sonst fehlt es in der Messung
        const auto paint = [&] {
            QEvent e(QEvent::UpdateRequest);
            QApplication::sendEvent(u.w->windowHandle(), &e); // samt Ausgabe ans Fenster
        };
        QVector<double> ev, up;
        QElapsedTimer t;
        for (int s = 0; s < 12; ++s) {
            const QPointF a = u.at({80, 100.0 + 30 * s});
            u.penEvent(QEvent::TabletPress, a, 0.5);
            for (int i = 1; i < 90; ++i) {
                t.start();
                u.penEvent(QEvent::TabletMove, a + QPointF(5 * i, 9 * std::sin(i * 0.4)), 0.5);
                paint();
                ev << t.nsecsElapsed() / 1e6;
            }
            t.start();
            u.penEvent(QEvent::TabletRelease, a + QPointF(445, 0), 0);
            paint();
            up << t.nsecsElapsed() / 1e6;
        }
        std::sort(ev.begin(), ev.end());
        std::sort(up.begin(), up.end());
        qInfo("Stiftereignis+Zeichnen: Median %.2f ms, 99%% %.2f ms, max %.2f ms; Absetzen: Median %.1f ms, max %.1f ms",
              ev[ev.size() / 2], ev[int(ev.size() * 0.99)], ev.last(), up[up.size() / 2], up.last());
        QVERIFY(ev[int(ev.size() * 0.99)] < 16);
        QVERIFY(up.last() < 60);
        // Radieren auf derselben vollen Seite
        ev.clear();
        u.t()->setTool(Tool::Eraser);
        const QPointF a = u.at({60, 300});
        u.penEvent(QEvent::TabletPress, a, 0.5);
        for (int i = 1; i < 120; ++i) {
            t.start();
            u.penEvent(QEvent::TabletMove, a + QPointF(5 * i, 0), 0.5);
            paint();
            ev << t.nsecsElapsed() / 1e6;
        }
        u.penEvent(QEvent::TabletRelease, a + QPointF(600, 0), 0);
        std::sort(ev.begin(), ev.end());
        qInfo("Radieren: Median %.2f ms, 99%% %.2f ms, max %.2f ms", ev[ev.size() / 2], ev[int(ev.size() * 0.99)], ev.last());
        QVERIFY(ev[ev.size() / 2] < 16);
    }
    void bigFile()
    {
        Ui u({1440, 960});
        QElapsedTimer t;
        t.start();
        QVERIFY(u.open(foreignPdf(400)));
        const double open = t.nsecsElapsed() / 1e6;
        QVector<double> f;
        for (int i = 0; i < 300; ++i) {
            const QPointF p = u.c()->rect().center();
            QWheelEvent e(p, u.c()->mapToGlobal(p), QPoint(0, -160), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            t.start();
            QApplication::sendEvent(u.c(), &e);
            QEvent up(QEvent::UpdateRequest);
            QApplication::sendEvent(u.w->windowHandle(), &up);
            f << t.nsecsElapsed() / 1e6;
            QTest::qWait(3); // Kacheln kommen im Hintergrund nach
        }
        QVERIFY(u.c()->currentPage() > 5);
        t.start();
        u.c()->goToPage(390);
        QCoreApplication::processEvents();
        const double jump = t.nsecsElapsed() / 1e6;
        std::sort(f.begin(), f.end());
        qInfo("400 Seiten: öffnen %.0f ms (inkl. 30 ms Warten), Scrollbild Median %.2f ms, 99%% %.2f ms, max %.1f ms, Sprung %.1f ms", open,
              f[f.size() / 2], f[int(f.size() * 0.99)], f.last(), jump);
        QVERIFY(f[int(f.size() * 0.99)] < 30);
    }
};
UI_TEST_MAIN(TestUiLook)
#include "test_ui_look.moc"
