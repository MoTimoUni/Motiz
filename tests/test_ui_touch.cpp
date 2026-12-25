// Alles ohne Maus und Tastatur: tippen, halten, wischen und ziehen mit Finger oder Stift.
#include "uihelpers.h"
#include "ui/Keyboard.h"

class TestUiTouch : public QObject {
    Q_OBJECT
    static QPoint in(Ui &u, QWidget *w, const QPointF &p) { return w->mapTo(u.w.get(), p.toPoint()); }
    static Menu *menu() { return qobject_cast<Menu *>(PopupPanel::current()); }
    static bool choose(Ui &u, const QString &text)
    {
        TouchButton *b = menu() ? menu()->row(text) : nullptr;
        if (!b)
            return false;
        u.touchTap(u.mid(b));
        QTest::qWait(10);
        return true;
    }
    static void type(Ui &u, const QString &text)
    {
        Keyboard *k = Keyboard::widget();
        for (QChar c : text) {
            if (c.isUpper()) {
                u.touchTap(in(u, k, k->keyCenter("shift")));
                u.touchTap(in(u, k, k->keyCenter(c)));
            } else {
                u.touchTap(in(u, k, k->keyCenter(c == ' ' ? QString("space") : QString(c))));
            }
        }
    }
    static void press(Ui &u, int id, QPointF p) { QTest::touchEvent(u.c(), u.finger()).press(id, p.toPoint(), u.c()); }
    static void move(Ui &u, int id, QPointF p) { QTest::touchEvent(u.c(), u.finger()).move(id, p.toPoint(), u.c()); }
    static void release(Ui &u, int id, QPointF p) { QTest::touchEvent(u.c(), u.finger()).release(id, p.toPoint(), u.c()); }
private slots:
    void newNoteFromStart()
    {
        Ui u;
        // Wischen über die Papiere legt nichts an, antippen schon
        QWidget *paper = u.find("paper-8"); // liegt auch nach dem Wischen noch im Bild
        QVERIFY(paper);
        u.w->resize(720, 900);
        QTest::qWait(30);
        const QPoint p = u.mid(paper);
        u.touchDrag(p, p + QPoint(-160, 0));
        QCOMPARE(u.w->documentCount(), 0);
        QTest::qWait(500);
        u.touchTap(u.mid(paper));
        QTRY_COMPARE(u.w->documentCount(), 1);
        QCOMPARE(int(u.d()->page(0).tpl.kind), int(Template::Cornell));
        // Finger rollt, ohne zu malen
        u.touchDrag(u.c()->mapTo(u.w.get(), QPoint(300, 500)), u.c()->mapTo(u.w.get(), QPoint(300, 300)));
        QCOMPARE(u.items(), 0);
    }
    void renameWithKeyboard()
    {
        Ui u;
        u.note();
        u.draw({{100, 100}, {200, 120}});
        waitPenIdle();
        // Tab antippen, Umbenennen, auf der Bildschirmtastatur tippen
        auto *tabs = u.w->findChild<TabStrip *>();
        u.touchTap(in(u, tabs, tabs->tabRect(0).center() - QPoint(20, 0)));
        QVERIFY(menu());
        QVERIFY(choose(u, "Umbenennen"));
        QVERIFY(Sheet::active());
        QTRY_VERIFY(Keyboard::height() > 0);
        // Karte bleibt über der Tastatur
        auto *edit = Sheet::active()->findChild<QLineEdit *>();
        QVERIFY(edit->mapTo(u.w->centralWidget(), QPoint(0, edit->height())).y() < u.w->centralWidget()->height() - Keyboard::height());
        type(u, "Bio 3");
        QCOMPARE(edit->text(), QString("Bio 3"));
        u.touchTap(in(u, Keyboard::widget(), Keyboard::widget()->keyCenter("back")));
        type(u, "4");
        u.shot("tippen");
        u.touchTap(u.mid(Sheet::active()->findChild<QWidget *>("sheet-ok")));
        QVERIFY(!Sheet::active());
        QCOMPARE(u.d()->title(), QString("Bio 4"));
        QTRY_COMPARE(Keyboard::height(), 0);
    }
    void textOnPaperWithKeyboard()
    {
        Ui u;
        u.note();
        u.t()->setTool(Tool::Text);
        // weit unten tippen: das Feld rutscht über die Tastatur
        u.c()->goToPage(0);
        const QPoint low(300, u.c()->height() - 130);
        u.touchTap(u.c()->mapTo(u.w.get(), low));
        QTRY_VERIFY(u.editor());
        QTRY_VERIFY(Keyboard::height() > 0);
        QTest::qWait(30);
        QVERIFY2(u.editor()->mapTo(u.w->centralWidget(), QPoint(0, 10)).y() < u.w->centralWidget()->height() - Keyboard::height(), "Textfeld verdeckt");
        type(u, "Hallo Uni");
        u.shot("text-tastatur");
        // Handschrift-Symbole: griechisch
        u.touchTap(in(u, Keyboard::widget(), Keyboard::widget()->keyCenter("math")));
        QVERIFY(Keyboard::widget()->keyCenter("π").x() > 0);
        u.touchTap(in(u, Keyboard::widget(), Keyboard::widget()->keyCenter("π")));
        u.touchTap(in(u, Keyboard::widget(), Keyboard::widget()->keyCenter("hide")));
        QCOMPARE(Keyboard::height(), 0);
        u.c()->finishEditing();
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.last()->text, QString("Hallo Uniπ"));
        // Auswahl antippen und nochmal antippen: wieder bearbeiten
        u.t()->setTool(Tool::Select);
        const QPointF mid = u.last()->bounds.center(); // auf die Buchstaben, nicht ins Leere daneben
        QTest::qWait(400); // sonst gilt es als Doppeltippen
        QCOMPARE(u.w->childAt(u.c()->mapTo(u.w.get(), u.at(mid).toPoint())), static_cast<QWidget *>(u.c()));
        u.touchTap(u.c()->mapTo(u.w.get(), u.at(mid).toPoint()));
        QTest::qWait(450);
        QVERIFY(u.c()->hasSelection());
        u.touchTap(u.c()->mapTo(u.w.get(), u.at(mid).toPoint()));
        QTRY_VERIFY(u.editor());
        u.c()->finishEditing();
        QCOMPARE(u.items(), 1);
    }
    void holdOpensMenus()
    {
        Ui u;
        u.note();
        u.draw({{100, 200}, {240, 200}});
        // Hand nach dem Schreiben abgelegt: kein Menü
        waitPenIdle();
        u.touchTap(u.c()->mapTo(u.w.get(), u.at({300, 330}).toPoint()), 650);
        QVERIFY(!menu());
        QTest::qWait(600);
        // Freie Stelle halten: Menü
        u.touchTap(u.c()->mapTo(u.w.get(), u.at({300, 330}).toPoint()), 650);
        QVERIFY(menu());
        QVERIFY(choose(u, "Seite danach"));
        QCOMPARE(u.d()->pageCount(), 2);
        u.c()->goToPage(0);
        QTest::qWait(450);
        // Strich halten: ausgewählt, samt Leiste
        u.touchTap(u.c()->mapTo(u.w.get(), u.at({170, 200}).toPoint()), 650);
        QVERIFY(u.c()->hasSelection());
        QWidget *del = u.find("sel-trash");
        QVERIFY(del->isVisible());
        u.touchTap(u.mid(del));
        QCOMPARE(u.items(), 0);
        // Knopf halten zeigt nur seinen Namen
        u.touchTap(u.mid(u.find("btn-undo")), 650);
        QCOMPARE(u.items(), 0);
        // Werkzeug halten öffnet seine Einstellungen
        u.touchTap(u.mid(u.find("btn-eraser")), 650);
        QVERIFY(qobject_cast<EraserPanel *>(PopupPanel::current()));
        QCOMPARE(u.t()->tool(), Tool::Eraser);
    }
    void dockMovesByGrip()
    {
        Ui u;
        u.note();
        auto *d = u.w->findChild<Dock *>();
        QWidget *grip = u.find("dock-grip");
        QWidget *stage = d->parentWidget();
        const QPoint targets[] = {{20, 400}, {stage->width() / 2, stage->height() - 20}, {stage->width() - 20, 400}, {stage->width() / 2, 15}};
        const Dock::Edge edges[] = {Dock::Left, Dock::Bottom, Dock::Right, Dock::Top};
        for (int i = 0; i < 4; ++i) {
            u.touchDrag(u.mid(grip), stage->mapTo(u.w.get(), targets[i]));
            QCOMPARE(d->edge(), edges[i]);
            QVERIFY(stage->rect().contains(d->geometry()));
            QWidget *pill = u.find("pill");
            QVERIFY2(!pill->geometry().intersects(d->geometry()), "Seitenfeld liegt unter der Leiste");
            const QRect wheel = u.w->findChild<QuickWheel *>()->geometry();
            QVERIFY2(!wheel.intersects(d->geometry()) && !wheel.intersects(pill->geometry()), "Schnellkreis verdeckt eine Leiste");
        }
        QCOMPARE(QSettings().value("dock/edge").toInt(), int(Dock::Top));
        // Stift halten und umsortieren
        PenTray *t = d->tray();
        const PenPreset first = u.t()->pens()[0];
        u.touchDrag(in(u, t, t->penRect(0).center()), in(u, t, t->penRect(3).center()), 520);
        QVERIFY(u.t()->pens()[3] == first);
        // Kurz antippen wählt, nochmal öffnet die Einstellungen
        u.touchTap(in(u, t, t->penRect(1).center()));
        QCOMPARE(u.t()->penIndex(), 1);
        u.touchTap(in(u, t, t->penRect(1).center()));
        QVERIFY(qobject_cast<PenPanel *>(PopupPanel::current()));
    }
    void pagesBySwipeAndDrag()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(12)));
        const QVector<PagePtr> p0 = u.d()->state().pages;
        PageGrid *g = u.w->findChild<Sidebar *>()->grid();
        // wischen blättert nur
        const QPoint c = u.mid(g);
        u.touchDrag(c, c - QPoint(0, 200));
        QTest::qWait(1700); // bis es ausgerollt ist, vorher hält Antippen nur an
        QCOMPARE(u.c()->currentPage(), 0);
        QVERIFY(g->pageRect(0).top() < 0);
        // antippen springt
        int i = 0;
        while (g->pageRect(i).top() < 0)
            ++i;
        u.touchTap(in(u, g, g->pageRect(i).center()));
        QCOMPARE(u.c()->currentPage(), i);
        // halten und ziehen sortiert um
        u.touchDrag(in(u, g, g->pageRect(i).center()), in(u, g, QPoint(g->width() / 2, g->pageRect(i + 1).bottom() - 4)), 480);
        QCOMPARE(u.d()->page(i + 1).id, p0[i]->id);
        // halten ohne ziehen wählt aus, löschen mit Rückgängig in der Meldung
        u.touchTap(in(u, g, g->pageRect(i).center()), 480);
        QCOMPARE(g->selected(), QVector<int>{i});
        u.touchTap(u.mid(u.find("side-trash")));
        QCOMPARE(u.d()->pageCount(), 11);
        QWidget *undo = u.find("toast-action");
        QVERIFY(undo->isVisible());
        u.shot("meldung");
        u.touchTap(u.mid(undo));
        QCOMPARE(u.d()->pageCount(), 12);
    }
    void doubleTapOnWheel()
    {
        Ui u;
        u.note();
        auto *q = u.w->findChild<QuickWheel *>();
        // Kreis in der Ecke: beim Aufklappen rückt er nach innen, der zweite Tipp darf nichts auslösen
        QSettings().setValue("wheel/pos", QPointF(0.97, 0.75));
        q->keepInside();
        const QPoint at = u.mid(q);
        QSignalSpy spy(q, &QuickWheel::triggered);
        const int pen = u.t()->penIndex();
        u.touchTap(at);
        QVERIFY(q->expanded());
        u.touchTap(at);
        QCOMPARE(spy.size(), 0);
        QCOMPARE(u.t()->penIndex(), pen);
        // Gleich danach ein anderes Feld: geht sofort
        u.touchTap(in(u, q, q->penPos(3).toPoint()));
        QCOMPARE(u.t()->penIndex(), 3);
    }
    void openFileWithPicker()
    {
        Ui u;
        QDir().mkpath(paths::library() + "/Bio");
        QFile f(paths::library() + "/Bio/Kapitel.pdf");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(foreignPdf(2));
        f.close();
        u.touchTap(u.mid(u.find("open-pdf")));
        auto *fp = qobject_cast<FilePicker *>(Sheet::active());
        QVERIFY(fp);
        fp->enter(paths::library());
        QTest::qWait(30);
        u.touchTap(in(u, fp->grid(), fp->grid()->cardRect(0).center()));
        QCOMPARE(fp->folder(), paths::library() + "/Bio");
        QTest::qWait(30);
        u.touchTap(in(u, fp->grid(), fp->grid()->cardRect(0).center()));
        QTRY_COMPARE(u.w->documentCount(), 1);
        QVERIFY(!Sheet::active());
        QCOMPARE(u.d()->pageCount(), 2);
        // Kopie speichern: Menü, Unterpunkt, Name, Knopf
        QTest::qWait(30);
        u.touchTap(u.mid(u.find("btn-menu")));
        QVERIFY(choose(u, "Teilen"));
        QVERIFY(choose(u, "Kopie speichern"));
        QVERIFY(Sheet::active());
        u.shot("speichern");
        u.touchTap(u.mid(Sheet::active()->findChild<QWidget *>("sheet-ok")));
        QTRY_VERIFY(QFileInfo::exists(paths::library() + "/Bio/Kapitel (Kopie).pdf"));
        // Karte auf der Startseite halten: Menü mit Umbenennen und Papierkorb
        u.touchTap(u.mid(u.find("btn-home")));
        auto *g = u.w->findChild<StartPage *>()->grid();
        QTRY_VERIFY(g->count() > 0);
        QTest::qWait(30);
        u.touchTap(in(u, g, g->cardRect(0).center()), 650);
        QVERIFY(menu() && menu()->row("Umbenennen") && menu()->row("In den Papierkorb"));
        QCOMPARE(u.w->documentCount(), 1);
        // außerhalb antippen schließt
        u.touchTap(QPoint(u.w->width() - 30, u.w->height() - 20));
        QVERIFY(!menu());
        // ⋯ auf der Karte
        u.touchTap(in(u, g, g->menuRect(0).center()));
        QVERIFY(menu());
    }
    void focusModeAndBack()
    {
        Ui u;
        u.note();
        u.touchTap(u.mid(u.find("btn-fullscreen")));
        QTest::qWait(60);
        // Mehr Platz, aber die Werkzeuge bleiben
        auto *dock = u.w->findChild<Dock *>();
        QVERIFY(dock->isVisible());
        QVERIFY(!u.find("tabs")->isVisible());
        for (int e = 0; e < 4; ++e) {
            dock->setEdge(Dock::Edge(e));
            QVERIFY(!dock->geometry().intersects(u.find("btn-leave")->geometry()));
        }
        dock->setEdge(Dock::Top);
        QVERIFY(!u.find("pill")->isVisible());
        u.draw({{100, 200}, {240, 200}});
        QCOMPARE(u.items(), 1);
        waitPenIdle();
        u.touchTap(u.mid(u.find("btn-leave")));
        QTest::qWait(60);
        QVERIFY(dock->isVisible());
        QVERIFY(u.find("tabs")->isVisible());
        QVERIFY(!u.w->isFullScreen());
    }
    // --- Finger, wie sie der Bildschirm wirklich meldet: mit Aussetzern, Geistern und Handballen
    void tornSwipeNeverZooms()
    {
        Ui u;
        u.note();
        u.w->trigger("addpage");
        u.c()->setZoomPercent(150);
        u.c()->goToPage(0);
        // Gemessen: ein Wischer zerfiel in sechs Kontakte mit 10 bis 60 ms Lücke, die Stücke nur 1 bis 2 mm lang
        const double z = u.c()->zoomPercent();
        double y = 600, before = u.c()->view().offset.y();
        for (const int gap : {10, 10, 20, 30, 60, 60}) {
            press(u, 1, {500, y});
            for (int i = 0; i < 4; ++i) {
                QTest::qWait(9);
                move(u, 1, {500, y -= 2.5});
            }
            release(u, 1, {500, y});
            QTest::qWait(gap);
            QCOMPARE(u.c()->zoomPercent(), z);
            QVERIFY(u.c()->view().offset.y() >= before - 0.01); // nie zurück
            before = u.c()->view().offset.y();
        }
        // Ruhender Finger mit Aussetzern: kein Doppeltipp
        QTest::qWait(500);
        for (const int gap : {20, 60, 30}) {
            press(u, 1, {500, 400});
            QTest::qWait(60);
            release(u, 1, {500, 400});
            QTest::qWait(gap);
        }
        QTest::qWait(300);
        QCOMPARE(u.c()->zoomPercent(), z);
    }
    void secondContactDoesNotJump()
    {
        Ui u;
        u.note();
        u.w->trigger("addpage");
        u.c()->setZoomPercent(150);
        u.c()->goToPage(0);
        const double z = u.c()->zoomPercent();
        double y = 700, off = u.c()->view().offset.y();
        press(u, 1, {500, y});
        for (int i = 0; i < 30; ++i) {
            y -= 8;
            // Mittendrin taucht kurz ein zweiter Kontakt auf, mal nah, mal fern
            const QPointF ghost = i < 15 ? QPointF(530, y + 25) : QPointF(900, 650);
            const bool on = (i >= 8 && i < 12) || (i >= 18 && i < 21), first = i == 8 || i == 18, last = i == 12 || i == 21;
            auto e = QTest::touchEvent(u.c(), u.finger());
            e.move(1, QPointF(500, y).toPoint(), u.c());
            if (first)
                e.press(2, ghost.toPoint(), u.c());
            else if (on)
                e.move(2, (ghost + QPointF(6 * (i % 3), 0)).toPoint(), u.c());
            else if (last)
                e.release(2, ghost.toPoint(), u.c());
            e.commit();
            const double now = u.c()->view().offset.y();
            QVERIFY2(now - off > -0.01 && now - off < 12, qPrintable(QStringLiteral("%1: %2").arg(i).arg(now - off)));
            off = now;
            QTest::qWait(4);
        }
        QCOMPARE(u.c()->zoomPercent(), z);
        release(u, 1, {500, y});
        QTest::qWait(400);
        QCOMPARE(u.c()->zoomPercent(), z);
        // Der Bildschirm verwechselt zwei Finger: ihre Nummern tauschen
        const auto v = u.c()->view();
        QTest::touchEvent(u.c(), u.finger()).press(1, QPoint(300, 300), u.c()).press(2, QPoint(800, 600), u.c());
        for (int i = 0; i < 6; ++i)
            QTest::touchEvent(u.c(), u.finger()).move(1, QPoint(i % 2 ? 800 : 300, i % 2 ? 600 : 300), u.c()).move(2, QPoint(i % 2 ? 300 : 800, i % 2 ? 300 : 600), u.c());
        QTest::touchEvent(u.c(), u.finger()).release(1, QPoint(800, 600), u.c()).release(2, QPoint(300, 300), u.c());
        QVERIFY(QLineF(u.c()->view().offset, v.offset).length() < 1);
        QCOMPARE(u.c()->zoomPercent(), z);
    }
    void flingStaysReasonable()
    {
        Ui u;
        u.note();
        for (int i = 0; i < 8; ++i)
            u.w->trigger("addpage");
        u.c()->setZoomPercent(150);
        u.c()->goToPage(0);
        // Nach einem Hänger kommen alle Meldungen im selben Augenblick an
        const double o = u.c()->view().offset.y();
        press(u, 1, {500, 700});
        QTest::qWait(30);
        for (int y = 690; y >= 500; y -= 10)
            move(u, 1, {500, double(y)});
        release(u, 1, {500, 500});
        QTest::qWait(1800);
        const double way = u.c()->view().offset.y() - o;
        QVERIFY2(way > 250 && way < 2400, qPrintable(QString::number(way)));
        // Antippen hält an und löst sonst nichts aus
        press(u, 1, {500, 700});
        for (int y = 680; y >= 400; y -= 20) {
            QTest::qWait(5);
            move(u, 1, {500, double(y)});
        }
        release(u, 1, {500, 400});
        QTest::qWait(60);
        press(u, 1, {500, 400});
        release(u, 1, {500, 400});
        const auto v = u.c()->view();
        QTest::qWait(150);
        QCOMPARE(u.c()->view().offset, v.offset);
        QCOMPARE(u.c()->view().scale, v.scale);
    }
    void betweenPages()
    {
        Ui u;
        QSettings().setValue("hint/finger", 2); // der Hinweis läge über „+ Seite“
        u.note();
        u.w->trigger("addpage");
        u.c()->goToPage(1);
        const QRectF r = u.d()->page(1).rect();
        const auto center = [&](double pt) { // Stelle der zweiten Seite in die Fenstermitte holen
            auto v = u.c()->view();
            v.offset.ry() += u.at({0, pt}, 1).y() - 430;
            u.c()->setView(v);
        };
        center(r.top());
        const double gap = u.at({0, r.top()}, 1).y() - 6; // Lücke zwischen Seite 1 und 2
        const auto v = u.c()->view();
        press(u, 1, {600, gap});
        for (int i = 1; i <= 10; ++i)
            move(u, 1, {600, gap + 12 * i});
        QVERIFY2(v.offset.y() - u.c()->view().offset.y() > 90, "Wischen beginnt in der Lücke");
        release(u, 1, {600, gap + 120});
        QTest::qWait(600);
        center(r.top());
        const double y = u.at({0, r.top()}, 1).y() - 6, z = u.c()->zoomPercent();
        QTest::touchEvent(u.c(), u.finger()).press(1, QPointF(550, y).toPoint(), u.c()).press(2, QPointF(700, y).toPoint(), u.c());
        for (int i = 1; i <= 10; ++i)
            QTest::touchEvent(u.c(), u.finger()).move(1, QPointF(550 - 10 * i, y).toPoint(), u.c()).move(2, QPointF(700 + 10 * i, y).toPoint(), u.c());
        QTest::touchEvent(u.c(), u.finger()).release(1, QPointF(450, y).toPoint(), u.c()).release(2, QPointF(800, y).toPoint(), u.c());
        QVERIFY2(u.c()->zoomPercent() / z > 1.8, qPrintable(QString::number(u.c()->zoomPercent() / z)));
        QVERIFY(u.w->findChild<Dock *>()->isVisible()); // Werkzeuge bleiben beim Zoomen
        // Über „+ Seite“ wischen legt keine an, antippen schon
        u.c()->fitWidth();
        QTest::qWait(400);
        u.c()->goToPage(1, r.bottom());
        QTest::qWait(400);
        const int n = u.d()->pageCount();
        const QPointF plus = u.at({r.center().x() - 60, r.bottom() + 40}, 1);
        QVERIFY(plus.y() < u.c()->height() - 70);
        press(u, 1, plus);
        for (int i = 1; i <= 8; ++i)
            move(u, 1, plus + QPointF(0, 14 * i));
        QTest::qWait(80);
        release(u, 1, plus + QPointF(0, 112));
        QCOMPARE(u.d()->pageCount(), n);
        QTest::qWait(600);
        u.c()->goToPage(1, r.bottom());
        const QPointF again = u.at({r.center().x() - 60, r.bottom() + 40}, 1);
        press(u, 1, again);
        release(u, 1, again);
        QCOMPARE(u.d()->pageCount(), n + 1);
    }
    void hintForFingerWriting()
    {
        // Mit dem Schreibstift gewischt, nie ein Stift da: das Angebot, mit dem Finger zu schreiben
        Ui u;
        u.note();
        press(u, 1, {600, 600});
        for (int i = 1; i <= 10; ++i)
            move(u, 1, {600, 600. - 12 * i});
        release(u, 1, {600, 480});
        auto *t = u.w->findChild<Toast *>();
        QVERIFY(t->isVisible() && t->button()->isVisible());
        u.shot("fingerhinweis");
        u.touchTap(u.mid(t->button()));
        QVERIFY(u.t()->fingerDraws);
        QTest::qWait(300);
        press(u, 1, {600, 400});
        for (int i = 1; i <= 10; ++i)
            move(u, 1, {600. + 12 * i, 400});
        release(u, 1, {720, 400});
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.last()->type, ItemType::Stroke);
    }
    void palmMovesNothing()
    {
        Ui u;
        u.note();
        u.c()->setZoomPercent(200);
        u.c()->goToPage(0, 200);
        const auto same = [&](const Canvas::View &v) { return QLineF(u.c()->view().offset, v.offset).length() < 1 && qFuzzyCompare(u.c()->view().scale, v.scale); };
        // Aufgelegt und etwas verrutscht
        const auto v = u.c()->view();
        press(u, 1, {700, 500});
        for (const int d : {2, 4, 6, 5, 3})
            move(u, 1, {700. + d, 500. + d / 2.});
        QVERIFY(same(v));
        release(u, 1, {703, 501});
        // Weiter verrutscht, dann kommt der Stift: das Papier springt zurück
        QTest::qWait(300);
        press(u, 1, {700, 500});
        for (int d = 0; d <= 60; d += 6)
            move(u, 1, {700, 500. + d});
        QVERIFY(!same(v));
        u.draw({{150, 260}, {200, 260}});
        QVERIFY(same(v));
        QCOMPARE(u.items(), 1);
        release(u, 1, {700, 560});
        // Gleich nach dem Schreiben: Hand mit zwei Auflagepunkten macht nichts rückgängig und verschiebt nichts
        waitPenIdle();
        QTest::touchEvent(u.c(), u.finger()).press(1, QPoint(600, 500), u.c()).press(2, QPoint(720, 560), u.c());
        QTest::touchEvent(u.c(), u.finger()).move(1, QPoint(606, 503), u.c()).move(2, QPoint(735, 562), u.c());
        QTest::touchEvent(u.c(), u.finger()).release(1, QPoint(606, 503), u.c()).release(2, QPoint(735, 562), u.c());
        QCOMPARE(u.items(), 1);
        press(u, 1, {700, 500});
        for (int d = 0; d <= 30; d += 6)
            move(u, 1, {700, 500. + d});
        release(u, 1, {700, 530});
        QVERIFY(same(v));
        // Deutliches Wischen geht trotzdem
        press(u, 1, {700, 600});
        for (int d = 0; d <= 200; d += 10)
            move(u, 1, {700, 600. - d});
        QTest::qWait(80);
        release(u, 1, {700, 400});
        QVERIFY(!same(v));
        // Einstellung „Zwei Fingern“: einer allein bewegt nie etwas
        u.t()->twoFingerPan = true;
        const auto w = u.c()->view();
        press(u, 1, {700, 600});
        for (int d = 0; d <= 200; d += 10)
            move(u, 1, {700, 600. - d});
        release(u, 1, {700, 400});
        QTest::qWait(60);
        QVERIFY(same(w));
        QTest::touchEvent(u.c(), u.finger()).press(1, QPoint(500, 600), u.c()).press(2, QPoint(650, 600), u.c());
        for (int d = 10; d <= 200; d += 10)
            QTest::touchEvent(u.c(), u.finger()).move(1, QPoint(500, 600 - d), u.c()).move(2, QPoint(650, 600 - d), u.c());
        QTest::qWait(80);
        QTest::touchEvent(u.c(), u.finger()).release(1, QPoint(500, 400), u.c()).release(2, QPoint(650, 400), u.c());
        QVERIFY(u.c()->view().offset.y() - w.offset.y() > 100);
        QVERIFY(qFuzzyCompare(u.c()->view().scale, w.scale));
    }
    // „Schieben“: Der Finger rollt, erst ein Tipp auf eine Form wählt sie aus. Dann geht verschieben und vergrößern.
    void handSelectsByTap()
    {
        Ui u;
        u.note(Template::Blank);
        QTest::qWait(1050);
        Item it;
        it.type = ItemType::Shape;
        it.shape = ShapeKind::Rect;
        it.rect = {150, 200, 160, 100};
        u.d()->addItems(0, {finalize(std::move(it))});
        u.t()->setTool(Tool::Hand);
        const auto at = [&](QPointF pt) { return in(u, u.c(), u.at(pt)); };
        const auto tap = [&](QPointF pt) { QTest::qWait(400); u.touchTap(at(pt)); };
        const auto drag = [&](QPointF a, QPointF b) { QTest::qWait(400); u.touchDrag(at(a), at(b)); QTest::qWait(50); };
        // Wischen über die Form schiebt nur das Papier
        const QPointF before = u.at({0, 0});
        drag({230, 250}, {230, 180});
        QTest::qWait(900); // ausrollen lassen
        QVERIFY(QLineF(before, u.at({0, 0})).length() > 20);
        QVERIFY(!u.c()->hasSelection());
        QCOMPARE(u.last()->rect, QRectF(150, 200, 160, 100));
        // Antippen wählt aus, auch die leere Mitte
        tap({230, 250});
        QVERIFY(u.c()->hasSelection());
        QCOMPARE(u.t()->tool(), Tool::Hand);
        QVERIFY(!u.editor());
        u.shot("schieben-ausgewaehlt");
        drag({230, 250}, {260, 270});
        QVERIFY(std::abs(u.last()->rect.x() - 180) < 3);
        QVERIFY(std::abs(u.last()->rect.width() - 160) < 0.01);
        // Ecke ziehen vergrößert
        const QRectF r = u.last()->rect;
        drag(r.bottomRight(), r.bottomRight() + QPointF(50, 40));
        QVERIFY(u.last()->rect.width() > r.width() + 20);
        QVERIFY(u.c()->hasSelection());
        // Zweiter Tipp schreibt hinein, daneben tippen hebt die Auswahl auf
        tap(u.last()->rect.center());
        QVERIFY(u.editor());
        u.c()->finishEditing();
        tap({60, 400});
        QVERIFY(!u.c()->hasSelection());
        QCOMPARE(u.items(), 1);
        // Neben der Auswahl schiebt der Finger das Papier, statt ein Lasso zu ziehen
        tap(u.last()->rect.center());
        QVERIFY(u.c()->hasSelection());
        const QRectF same = u.last()->rect;
        drag({60, 360}, {60, 420}); // nach unten, sonst rollt die Form unter die Leiste
        QTest::qWait(900);
        QCOMPARE(u.last()->rect, same);
        QVERIFY(u.c()->hasSelection());
        // Langes Drücken wählt ebenfalls aus und lässt das Werkzeug stehen
        tap({60, 400});
        u.touchTap(at(u.last()->rect.center()), 700);
        QVERIFY(u.c()->hasSelection());
        QCOMPARE(u.t()->tool(), Tool::Hand);
    }
    void writeIntoShapes()
    {
        Ui u;
        u.note(Template::Blank);
        QTest::qWait(1050);
        const auto shape = [&](ShapeKind k, const QRectF &r) {
            Item it;
            it.type = ItemType::Shape;
            it.shape = k;
            it.rect = r;
            u.d()->addItems(0, {finalize(std::move(it))});
        };
        const auto tap = [&](QPointF pt) {
            QTest::qWait(400);
            press(u, 1, u.at(pt));
            release(u, 1, u.at(pt));
        };
        shape(ShapeKind::Rect, {100, 100, 160, 60});
        // Textwerkzeug
        u.t()->setTool(Tool::Text);
        tap({180, 130});
        QVERIFY(u.editor());
        QTest::keyClicks(u.editor(), "Niere");
        u.shot("text-in-rechteck");
        u.c()->finishEditing();
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.last()->type, ItemType::Shape);
        QCOMPARE(u.last()->text, QString("Niere"));
        QCOMPARE(u.last()->rect, QRectF(100, 100, 160, 60));
        // Auswahl: antippen, nochmal antippen. Zu viel Text wird kleiner, die Form bleibt
        u.t()->setTool(Tool::Select);
        u.c()->clearSelection();
        tap({180, 130});
        QVERIFY(u.c()->hasSelection() && !u.editor());
        QVERIFY(u.find("sel-edit")->isVisible());
        tap({180, 130});
        QVERIFY(u.editor());
        QTest::keyClicks(u.editor(), " filtert das Blut und bildet den Harn, etwa 180 Liter Primaerharn am Tag, davon bleiben eineinhalb");
        u.c()->finishEditing();
        QCOMPARE(u.last()->rect, QRectF(100, 100, 160, 60));
        QVERIFY(shapeFontSize(*u.last()) < u.last()->fontSize - 1);
        QVERIFY(u.last()->rect.adjusted(-2, -2, 2, 2).contains(u.last()->bounds));
        // Formwerkzeug: antippen wählt aus, nochmal antippen beschriftet, ziehen zeichnet (ohne Stift auch mit dem Finger)
        for (const ShapeKind k : {ShapeKind::Ellipse, ShapeKind::Diamond, ShapeKind::Triangle}) {
            const QRectF r(100 + 150 * int(k == ShapeKind::Diamond) + 300 * int(k == ShapeKind::Triangle), 300, 130, 100);
            shape(k, r);
            u.t()->setTool(Tool::Shape);
            tap(r.center() + QPointF(0, 12));
            QVERIFY(u.c()->hasSelection() && !u.editor());
            tap(r.center() + QPointF(0, 12));
            QVERIFY(u.editor());
            QTest::keyClicks(u.editor(), "Zelle");
            u.c()->finishEditing();
            QCOMPARE(u.last()->text, QString("Zelle"));
        }
        // Verschieben nimmt den Text mit, leeren entfernt nur ihn; beides übersteht das Speichern
        const ItemPtr moved = transformed(*u.last(), QTransform::fromTranslate(10, 5));
        QCOMPARE(moved->text, QString("Zelle"));
        Item back;
        QVERIFY(Item::fromCbor(u.last()->toCbor(), back));
        QCOMPARE(back.text, QString("Zelle"));
        QCOMPARE(back.fontSize, u.last()->fontSize);
        u.shot("text-in-formen");
        u.t()->setTool(Tool::Text);
        tap(u.last()->rect.center() + QPointF(0, 20));
        QVERIFY(u.editor());
        u.editor()->clear();
        u.c()->finishEditing();
        QCOMPARE(u.last()->type, ItemType::Shape);
        QVERIFY(u.last()->text.isEmpty());
        // Ein Rahmen um die Seite ist kein Kasten: darin entsteht ein freies Textfeld
        const int n = u.items();
        shape(ShapeKind::Rect, u.d()->page(0).rect().adjusted(20, 20, -20, -20));
        tap({300, 460});
        QVERIFY(u.editor());
        QTest::keyClicks(u.editor(), "frei");
        u.c()->finishEditing();
        QCOMPARE(u.items(), n + 2);
        QCOMPARE(u.last()->type, ItemType::Text);
    }
    void windowButtons()
    {
        Ui u;
        u.note();
        QVERIFY(u.w->windowFlags() & Qt::FramelessWindowHint);
        QWidget *max = u.find("btn-winmax"), *close = u.find("btn-winclose");
        QVERIFY(max->isVisible() && max->width() >= 50 && close->width() >= 50);
        QVERIFY(u.w->rect().right() - u.mid(close).x() < 40); // ganz außen, blind zu treffen
        u.touchTap(u.mid(max));
        QTRY_VERIFY(u.w->isMaximized());
        u.shot("fenster-voll");
        for (QWidget *e : u.w->findChildren<QWidget *>("frame-edge"))
            QVERIFY(!e->isVisible());
        QTest::qWait(30);
        u.touchTap(u.mid(max));
        QTRY_VERIFY(!u.w->isMaximized());
        for (QWidget *e : u.w->findChildren<QWidget *>("frame-edge"))
            QVERIFY(e->isVisible());
        // Zurück zum Rahmen des Systems
        frame::setOwn(false);
        QVERIFY(QMetaObject::invokeMethod(u.w.get(), [&] { u.w->applyFrame(); }));
        QVERIFY(u.w->isVisible() && !(u.w->windowFlags() & Qt::FramelessWindowHint));
        QVERIFY(!max->isVisible() && !close->isVisible());
    }
    void fingerDragsWindow()
    {
        // Der Testbildschirm verschiebt Fenster so wenig wie Windows beim Finger: Dann macht es die App
        Ui u({1000, 700});
        u.note();
        const QPoint grip = u.headerGrip();
        QVERIFY(!grip.isNull());
        u.w->move(200, 200);
        QWindow *win = u.w->windowHandle();
        // Die Punkte zählen im Fenster, das mitwandert: daher jedes Mal vom Bildschirm aus umrechnen
        const auto drag = [&](QPoint at, QPoint by) {
            const QPoint from = u.w->mapToGlobal(at);
            QTest::touchEvent(win, Ui::finger()).press(1, at);
            for (int i = 1; i <= 10; ++i) {
                QTest::touchEvent(win, Ui::finger()).move(1, u.w->mapFromGlobal(from + by * i / 10));
                QTest::qWait(5);
            }
            QTest::touchEvent(win, Ui::finger()).release(1, u.w->mapFromGlobal(from + by));
            QTest::qWait(10);
        };
        drag(grip, {120, 80});
        QCOMPARE(u.w->pos(), QPoint(320, 280));
        drag(grip, {0, -900}); // nicht über den oberen Rand hinaus
        QCOMPARE(u.w->pos().y(), u.w->screen()->availableGeometry().top());
        // An der Ecke größer ziehen, und nicht kleiner, als der Inhalt erlaubt
        drag({u.w->width() - 12, u.w->height() - 12}, {100, 60});
        QCOMPARE(u.w->size(), QSize(1100, 760));
        drag({u.w->width() - 12, u.w->height() - 12}, {-1080, -740});
        QVERIFY(u.w->width() >= u.w->minimumSizeHint().width() && u.w->height() >= u.w->minimumSizeHint().height());
        // Aus der vollen Fläche herausziehen
        u.w->resize(1000, 700);
        u.w->showMaximized();
        QTest::qWait(30);
        drag(grip, {0, 200});
        QVERIFY(!u.w->isMaximized());
        QCOMPARE(u.w->size(), QSize(1000, 700));
    }
    void everythingIsBigEnough()
    {
        // Jeder sichtbare Knopf hat mindestens 44 Punkte in beiden Richtungen, das sind rund 8 mm
        Ui u({1440, 960});
        QVERIFY(u.open(foreignPdf(3)));
        const auto check = [&](const QString &where) {
            for (QAbstractButton *b : u.w->findChildren<QAbstractButton *>())
                if (b->isVisible() && (b->width() < 44 || b->height() < 44))
                    QFAIL(qPrintable(QStringLiteral("%1: %2 „%3“ ist nur %4 x %5").arg(where, b->objectName(), b->text()).arg(b->width()).arg(b->height())));
        };
        check("Dokument");
        for (PopupPanel *p : u.w->findChildren<PopupPanel *>()) {
            p->popup(u.find("btn-shapes"));
            QTest::qWait(10);
            check(p->metaObject()->className());
        }
        PopupPanel::closeCurrent();
        u.w->showStart();
        check("Start");
        auto *s = new Settings(u.t(), u.w->findChild<SyncService *>(), u.w->updater(), u.w.get());
        s->open();
        for (int i = 0; i < 4; ++i) {
            s->showPage(Settings::Page(i));
            QTest::qWait(10);
            check("Einstellungen");
        }
        s->done();
    }
};
UI_TEST_MAIN(TestUiTouch)
#include "test_ui_touch.moc"
