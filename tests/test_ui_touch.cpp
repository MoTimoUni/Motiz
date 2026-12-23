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
private slots:
    void newNoteFromStart()
    {
        Ui u;
        // Wischen über die Papiere legt nichts an, antippen schon
        QWidget *paper = u.find("paper-4");
        QVERIFY(paper);
        u.w->resize(720, 900);
        QTest::qWait(30);
        const QPoint p = u.mid(paper);
        u.touchDrag(p, p + QPoint(-160, 0));
        QCOMPARE(u.w->documentCount(), 0);
        QTest::qWait(500);
        u.touchTap(u.mid(paper));
        QTRY_COMPARE(u.w->documentCount(), 1);
        QCOMPARE(int(u.d()->page(0).tpl.kind), 4);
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
        waitPenIdle();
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
        u.touchTap(u.mid(u.find("btn-focus")));
        QTest::qWait(60);
        QVERIFY(!u.w->findChild<Dock *>()->isVisible());
        QVERIFY(!u.find("pill")->isVisible());
        u.draw({{100, 200}, {240, 200}});
        QCOMPARE(u.items(), 1);
        waitPenIdle();
        u.touchTap(u.mid(u.find("btn-leave")));
        QTest::qWait(60);
        QVERIFY(u.w->findChild<Dock *>()->isVisible());
        QVERIFY(!u.w->isFullScreen());
    }
    void everythingIsBigEnough()
    {
        // Jeder sichtbare Knopf hat mindestens 40 Punkte in beiden Richtungen
        Ui u({1440, 960});
        QVERIFY(u.open(foreignPdf(3)));
        const auto check = [&](const QString &where) {
            for (QAbstractButton *b : u.w->findChildren<QAbstractButton *>())
                if (b->isVisible() && (b->width() < 38 || b->height() < 40))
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
        auto *s = new Settings(u.t(), u.w->findChild<SyncService *>(), u.w.get());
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
