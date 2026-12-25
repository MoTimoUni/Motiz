// Größen von Hand: Notizplatz aufziehen, Zahlen eintippen. Dazu Seite löschen, die Frage nach dem Notizordner
// und Dateien als Liste.
#include "uihelpers.h"
#include "ui/Keyboard.h"
#include "ui/Stretcher.h"

class TestUiSize : public QObject {
    Q_OBJECT
    static Menu *menu() { return qobject_cast<Menu *>(PopupPanel::current()); }
    static Stretcher *st(Ui &u) { return u.w->findChild<Stretcher *>(); }
    static QPoint grip(Ui &u) { return st(u)->mapTo(u.w.get(), st(u)->grip().toPoint()); }
    static double space(Ui &u, int side, int page = 0)
    {
        const Extension &e = u.d()->page(page).ext;
        return side == 0 ? e.r : side == 1 ? e.l : side == 2 ? e.b : e.t;
    }
    static QPoint along(int side, int px) { return side == 0 ? QPoint(px, 0) : side == 1 ? QPoint(-px, 0) : side == 2 ? QPoint(0, px) : QPoint(0, -px); }
    static void begin(Ui &u, int side, int scope = ExtendPanel::ThisPage)
    {
        u.w->startStretch(side, Template{Template::Grid}, scope);
        QTest::qWait(320); // bis die Seite steht
    }
    static void mouseDrag(Ui &u, QPoint a, QPoint b)
    {
        QWidget *s = st(u);
        a = s->mapFrom(u.w.get(), a), b = s->mapFrom(u.w.get(), b);
        QTest::mousePress(s, Qt::LeftButton, {}, a);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(s, a + (b - a) * i / 10);
        QTest::mouseRelease(s, Qt::LeftButton, {}, b);
    }
    static QLineEdit *field(Ui &u) { return u.find<QLineEdit>("number"); }
    template <class T> static QPoint number(Ui &u, T *w) { return w->mapTo(u.w.get(), w->valueRect().center()); }
    static void key(Ui &u, const QString &k)
    {
        Keyboard *b = Keyboard::widget();
        u.touchTap(b->mapTo(u.w.get(), b->keyCenter(k).toPoint()));
    }
    // „Neue Seite“ mit eigener Größe
    static PagePanel *ownSize(Ui &u)
    {
        PagePanel *p = u.w->m_pagePanel;
        u.w->showPagePanel(u.find("btn-undo"));
        QTest::qWait(250);
        for (auto *b : p->findChildren<TextButton *>())
            if (b->isVisible() && b->text() == "A4")
                u.touchTap(u.mid(b));
        QTest::qWait(250);
        if (menu() && menu()->row("Eigene Größe"))
            u.touchTap(u.mid(menu()->row("Eigene Größe")));
        QTest::qWait(250);
        return p;
    }
private slots:
    void pullEverySide_data()
    {
        QTest::addColumn<int>("side");
        QTest::addColumn<bool>("finger");
        for (int s = 0; s < 4; ++s)
            for (bool f : {false, true})
                QTest::addRow("%s %s", (const char *[]){"rechts", "links", "unten", "oben"}[s], f ? "Finger" : "Maus") << s << f;
    }
    void pullEverySide()
    {
        QFETCH(int, side);
        QFETCH(bool, finger);
        Ui u;
        u.note();
        u.draw({{100, 100}, {200, 120}});
        waitPenIdle();
        begin(u, side);
        QVERIFY(st(u)->active());
        QVERIFY(u.w->rect().contains(grip(u)));
        const QPoint a = grip(u), b = a + along(side, 90);
        const double pt = 90 / u.c()->view().scale;
        if (finger)
            u.touchDrag(a, b);
        else
            mouseDrag(u, a, b);
        QVERIFY2(std::abs(space(u, side) - pt) < 3, qPrintable(QStringLiteral("%1 statt %2").arg(space(u, side)).arg(pt)));
        for (int o = 0; o < 4; ++o)
            QVERIFY(o == side || space(u, o) == 0);
        QCOMPARE(int(u.d()->page(0).ext.tpl.kind), int(Template::Grid));
        QCOMPARE(u.items(), 1); // nichts gemalt
        QVERIFY(st(u)->active()); // man kann gleich noch einmal ziehen
        QTest::qWait(320);
        const double had = space(u, side);
        mouseDrag(u, grip(u), grip(u) - along(side, 40));
        QVERIFY(space(u, side) < had - 5);
        u.w->trigger("undo");
        QCOMPARE(space(u, side), had);
        QCOMPARE(st(u)->fraction() * (side < 2 ? u.d()->page(0).size.width() : u.d()->page(0).size.height()), had); // der Griff geht mit
        u.w->trigger("undo");
        QCOMPARE(space(u, side), 0.0);
        u.w->trigger("redo");
        // Fertig
        u.touchTap(u.mid(u.find("stretch-done")));
        QVERIFY(!st(u)->active());
        QTest::qWait(320);
        // Der Platz ist zu sehen und beschreibbar
        const QRectF r = u.d()->page(0).rect();
        const QPointF in = side == 0 ? QPointF(r.right() - 15, 200) : side == 1 ? QPointF(r.left() + 15, 200) : side == 2 ? QPointF(200, r.bottom() - 15) : QPointF(200, r.top() + 15);
        if (side >= 2)
            u.c()->showAt(0, in, QPointF(u.c()->width() / 2.0, u.c()->height() / 2.0), u.c()->view().scale, false);
        QVERIFY(u.c()->rect().contains(u.at(in).toPoint()));
        u.draw({in, in + (side < 2 ? QPointF(0, 40) : QPointF(40, 0))});
        QCOMPARE(u.items(), 2);
    }
    void pullPastTheWindow()
    {
        // Am Fensterrand halten: das Papier wird kleiner und wächst weiter, bis zum Vierfachen
        Ui u({1000, 700});
        u.note();
        for (int side = 0; side < 4; ++side) {
            begin(u, side);
            Stretcher *s = st(u);
            const QPoint a = s->grip().toPoint();
            const QPoint edge = side == 0 ? QPoint(s->width() - int(u.c()->insets().right()) - 8, a.y()) : side == 1 ? QPoint(6, a.y()) : side == 2 ? QPoint(a.x(), s->height() - 6) : QPoint(a.x(), 6);
            QTest::mousePress(s, Qt::LeftButton, {}, a);
            for (int i = 1; i <= 10; ++i)
                QTest::mouseMove(s, a + (edge - a) * i / 10);
            const double first = s->fraction();
            QTest::qWait(400);
            QVERIFY2(s->fraction() > first * 1.15, qPrintable(QStringLiteral("Seite %1: %2 -> %3").arg(side).arg(first).arg(s->fraction())));
            QTRY_COMPARE_WITH_TIMEOUT(s->fraction(), Stretcher::kMost, 6000);
            QTest::mouseRelease(s, Qt::LeftButton, {}, edge);
            QTest::qWait(320);
            const QSizeF z = u.d()->page(0).size;
            QCOMPARE(space(u, side), 4 * (side < 2 ? z.width() : z.height()));
            QVERIFY(s->rect().contains(s->grip().toPoint()));
            // Zurückschieben bis ganz weg geht auch von dort
            for (int n = 0; n < 12 && space(u, side) > 0; ++n) {
                const QPoint g = grip(u);
                mouseDrag(u, g, g - along(side, 1400));
                QTest::qWait(320);
            }
            QCOMPARE(space(u, side), 0.0);
            s->finish();
        }
        QVERIFY(!u.d()->page(0).ext.any());
    }
    void snapAndCovered()
    {
        Ui u;
        u.note();
        begin(u, 0);
        const double w = u.d()->page(0).size.width();
        const int full = qRound(w * u.c()->view().scale);
        QPoint a = grip(u);
        mouseDrag(u, a, a + QPoint(full + 3, 0)); // rastet bei genau einer Seite ein
        QCOMPARE(space(u, 0), w);
        st(u)->finish();
        QTest::qWait(320);
        u.draw({{w + 300, 200}, {w + 400, 220}});
        QCOMPARE(u.items(), 1);
        waitPenIdle();
        begin(u, 0);
        a = grip(u);
        mouseDrag(u, a, a - QPoint(qRound(w * 0.7 * u.c()->view().scale), 0));
        QVERIFY(std::abs(space(u, 0) - w * 0.3) < 4);
        QCOMPARE(u.items(), 1); // die Notiz ist nur verdeckt
        auto *toast = u.w->findChild<Toast *>();
        QTRY_VERIFY(toast->isVisible() && toast->button()->isVisible());
        u.touchTap(u.mid(toast->button()));
        QCOMPARE(space(u, 0), w);
    }
    void severalPages()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(4)));
        u.c()->goToPage(1);
        QTest::qWait(30);
        begin(u, 0, ExtendPanel::FromHere);
        QPoint a = grip(u);
        mouseDrag(u, a, a + QPoint(100, 0));
        const double got = space(u, 0, 1);
        QVERIFY(got > 20);
        QCOMPARE(space(u, 0, 0), 0.0);
        QCOMPARE(space(u, 0, 2), got);
        QCOMPARE(space(u, 0, 3), got);
        QCOMPARE(u.c()->currentPage(), 1);
        // Zweites Ziehen trifft dieselben Seiten
        QTest::qWait(320);
        a = grip(u);
        mouseDrag(u, a, a + QPoint(50, 0));
        QCOMPARE(space(u, 0, 0), 0.0);
        QVERIFY(space(u, 0, 3) > got + 5);
        st(u)->finish();
        QCOMPARE(u.c()->currentPage(), 1);
        begin(u, 1, ExtendPanel::AllPages);
        a = grip(u);
        mouseDrag(u, a, a - QPoint(80, 0));
        for (int i = 0; i < 4; ++i)
            QVERIFY(space(u, 1, i) > 10);
        QVERIFY(u.d()->saveNow());
    }
    void leaving()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(3)));
        Stretcher *s = st(u);
        begin(u, 0);
        QTest::keyClick(s, Qt::Key_Escape);
        QVERIFY(!s->active());
        begin(u, 0);
        QTest::keyClick(s, Qt::Key_Return);
        QVERIFY(!s->active());
        // Auf die Seite tippen, ohne etwas zu verändern
        begin(u, 0);
        u.touchTap(u.c()->mapTo(u.w.get(), u.at({100, 100}).toPoint()));
        QVERIFY(!s->active());
        QCOMPARE(u.items(), 0);
        begin(u, 0);
        u.t()->setTool(Tool::Eraser);
        QVERIFY(!s->active());
        begin(u, 0);
        u.w->showStart();
        QVERIFY(!s->active());
        u.w->newNote();
        QTest::qWait(30);
        begin(u, 0);
        QVERIFY(s->active());
        QTest::keyClick(u.w.get(), Qt::Key_Tab, Qt::ControlModifier);
        if (u.w->documentCount() > 1 && s->active())
            u.w->switchTo(0);
        QVERIFY(!s->active());
        QVERIFY(!u.d()->page(0).ext.any());
        // Seite weg, während der Griff da ist
        u.c()->goToPage(2);
        begin(u, 0);
        u.w->removePages({2});
        QVERIFY(!s->active());
        // Fenster ändert die Größe
        begin(u, 0);
        u.w->resize(620, 800);
        QTest::qWait(60);
        QVERIFY(s->active());
        QVERIFY(u.w->rect().contains(grip(u)));
        const QWidget *done = u.find("stretch-done");
        QVERIFY(u.w->rect().contains(QRect(done->mapTo(u.w.get(), QPoint()), done->size())));
    }
    void fromPanel()
    {
        Ui u;
        u.note();
        u.w->m_extendPanel->popup(u.find("btn-undo"));
        QTest::qWait(250);
        u.shot("notizplatz-feld");
        u.touchTap(u.mid(u.find("extend-pull")));
        QTRY_VERIFY(st(u)->active());
        QVERIFY(!u.w->m_extendPanel->isVisible());
        QTest::qWait(320);
        u.touchDrag(grip(u), grip(u) + QPoint(120, 0));
        const double pc = st(u)->fraction() * 100;
        QVERIFY(pc > 10);
        // Das Feld kennt danach die gezogene Größe
        QVERIFY(std::abs(u.w->m_extendPanel->findChild<ValueSlider *>("extend-size")->value() - pc) < 1);
    }
    void typeNumbers()
    {
        Ui u;
        u.note();
        Keyboard::setEnabled(false);
        PagePanel *p = ownSize(u);
        QVERIFY(p->isVisible());
        Stepper *w = u.find<Stepper>("page-width"), *h = u.find<Stepper>("page-height");
        QVERIFY(w && h && w->isVisible() && h->isVisible());
        QTest::mouseClick(w, Qt::LeftButton, {}, w->valueRect().center());
        QVERIFY(field(u));
        QCOMPARE(field(u)->text(), QString::number(w->value()));
        QTest::keyClicks(field(u), "123");
        u.shot("zahl-tippen");
        QTest::keyClick(field(u), Qt::Key_Return);
        QCOMPARE(w->value(), 123);
        QTRY_VERIFY(!field(u));
        QVERIFY(p->isVisible());
        // Esc lässt die alte Zahl stehen und das Feld offen
        QTest::mouseClick(w, Qt::LeftButton, {}, w->valueRect().center());
        QTest::keyClicks(field(u), "77");
        QTest::keyClick(field(u), Qt::Key_Escape);
        QCOMPARE(w->value(), 123);
        QTRY_VERIFY(!field(u));
        QVERIFY(p->isVisible());
        // Zu groß, zu klein, leer
        const auto put = [&](const QString &t) {
            QTest::mouseClick(w, Qt::LeftButton, {}, w->valueRect().center());
            QTest::keyClicks(field(u), t);
            if (t.isEmpty())
                field(u)->clear();
            QTest::keyClick(field(u), Qt::Key_Return);
            QTRY_VERIFY(!field(u));
        };
        put("99999");
        const int most = w->value();
        QVERIFY(most > 500 && most < 99999);
        put("1");
        QVERIFY(w->value() >= 1);
        const int least = w->value();
        put("");
        QCOMPARE(w->value(), least);
        put("210,6");
        QCOMPARE(w->value(), 211);
        // Direkt von einem Feld ins nächste
        QTest::mouseClick(w, Qt::LeftButton, {}, w->valueRect().center());
        QTest::keyClicks(field(u), "150");
        u.touchTap(number(u, h));
        QCOMPARE(w->value(), 150);
        QTRY_VERIFY(field(u) && field(u)->text() == QString::number(h->value()));
        QTest::keyClicks(field(u), "90");
        QCOMPARE(field(u)->text(), QString("90"));
        QTest::qWait(100);
        QVERIFY(field(u) && field(u)->hasFocus());
        // „Danach“ übernimmt die offene Zahl zuerst
        QPointer<QWidget> after = u.find("page-create");
        if (!after || !after->isVisible())
            for (auto *b : p->findChildren<TextButton *>())
                if (b->isVisible() && b->text() == "Danach")
                    after = b;
        QVERIFY(after);
        const int n = u.d()->pageCount();
        u.touchTap(u.mid(after));
        QCOMPARE(h->value(), 90);
        QTRY_COMPARE(u.d()->pageCount(), n + 1);
        const QSizeF s = u.d()->page(u.c()->currentPage()).size / kMm;
        QVERIFY2(std::abs(s.width() - 150) < 0.1 && std::abs(s.height() - 90) < 0.1, qPrintable(QStringLiteral("%1 x %2").arg(s.width()).arg(s.height())));
        Keyboard::setEnabled(true);
    }
    void typeWithFinger()
    {
        // Nur mit dem Finger: Zahl antippen, Bildschirmtastatur, Eingabe
        for (const QSize size : {QSize(1280, 860), QSize(1000, 640), QSize(700, 900)}) {
            Ui u(size);
            u.note();
            Keyboard::setEnabled(true);
            PagePanel *p = ownSize(u);
            Stepper *h = u.find<Stepper>("page-height");
            QVERIFY(h && h->isVisible());
            if (auto *area = p->findChild<QScrollArea *>())
                area->ensureWidgetVisible(h);
            QTest::qWait(50);
            u.touchTap(number(u, h));
            if (!QTest::qWaitFor([&] { return field(u); }, 1000)) {
                u.shot("zahl-fehlt");
                QFAIL("Kein Zahlenfeld");
            }
            QTRY_VERIFY(Keyboard::height() > 0);
            QTest::qWait(300);
            // Das Feld bleibt über der Tastatur
            const QRect f(field(u)->mapTo(u.w->centralWidget(), QPoint()), field(u)->size());
            QVERIFY2(f.bottom() <= u.w->centralWidget()->height() - Keyboard::height() && f.top() >= 0,
                     qPrintable(QStringLiteral("%1x%2: %3 bis %4, Tastatur %5").arg(size.width()).arg(size.height()).arg(f.top()).arg(f.bottom()).arg(Keyboard::height())));
            u.shot(QStringLiteral("zahl-finger-%1").arg(size.width()));
            for (const char *k : {"1", "4", "8"})
                key(u, k);
            QCOMPARE(field(u)->text(), QString("148"));
            key(u, "enter");
            QCOMPARE(h->value(), 148);
            QTRY_VERIFY(!field(u));
            QTRY_COMPARE(Keyboard::height(), 0);
            QVERIFY(p->isVisible());
        }
    }
    void typeInSlider()
    {
        Ui u;
        u.note();
        Keyboard::setEnabled(false);
        // Mehr als der Regler zeigt
        ExtendPanel *e = u.w->m_extendPanel;
        e->popup(u.find("btn-undo"));
        QTest::qWait(250);
        auto *s = e->findChild<ValueSlider *>("extend-size");
        QVERIFY(s);
        QTest::mouseClick(s, Qt::LeftButton, {}, s->valueRect().center());
        QVERIFY(field(u));
        QTest::keyClicks(field(u), "300");
        for (auto *b : e->findChildren<TextButton *>())
            if (b->text() == "Platz schaffen")
                u.touchTap(u.mid(b));
        QTRY_VERIFY(u.d()->page(0).ext.any());
        const Extension &x = u.d()->page(0).ext;
        QVERIFY(std::abs(std::max({x.r, x.l}) - 3 * u.d()->page(0).size.width()) < 1);
        QTRY_VERIFY(!field(u));
        // Stiftbreite mit Komma; der Regler selbst geht wie vorher
        u.w->m_penPanel->edit(0);
        u.w->m_penPanel->popup(u.find("btn-undo"));
        QTest::qWait(250);
        auto *w = u.w->m_penPanel->findChild<ValueSlider *>("pen-width");
        QVERIFY(w);
        QTest::mouseClick(w, Qt::LeftButton, {}, w->valueRect().center());
        QVERIFY(field(u));
        QTest::keyClicks(field(u), "2,5");
        QTest::keyClick(field(u), Qt::Key_Return);
        QCOMPARE(w->value(), 2.5);
        QCOMPARE(u.t()->pens()[0].width, 2.5);
        QTRY_VERIFY(!field(u));
        const QPoint k = w->knob().toPoint();
        QTest::mousePress(w, Qt::LeftButton, {}, k);
        QTest::mouseMove(w, k + QPoint(40, 0));
        QTest::mouseRelease(w, Qt::LeftButton, {}, k + QPoint(40, 0));
        QVERIFY(w->value() > 2.5);
        QVERIFY(!field(u));
        Keyboard::setEnabled(true);
    }
    void deletePageFromMenu()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(3)));
        const quint64 first = u.d()->page(0).id, second = u.d()->page(1).id;
        // Lange drücken auf der ersten Seite
        u.touchTap(u.c()->mapTo(u.w.get(), u.at({300, 100}).toPoint()), 700);
        QTRY_VERIFY(menu());
        QTest::qWait(200);
        u.shot("seitenmenue");
        QVERIFY(menu()->row("Seite löschen"));
        for (TouchButton *b : menu()->findChildren<TouchButton *>())
            QVERIFY(u.w->rect().contains(QRect(b->mapTo(u.w.get(), QPoint()), b->size())));
        u.touchTap(u.mid(menu()->row("Seite löschen")));
        QTRY_COMPARE(u.d()->pageCount(), 2);
        QCOMPARE(u.d()->page(0).id, second);
        u.w->trigger("undo");
        QCOMPARE(u.d()->pageCount(), 3);
        QCOMPARE(u.d()->page(0).id, first);
        // Rechtsklick trifft die Seite unter dem Zeiger, nicht die „aktuelle“
        u.c()->setZoomPercent(30);
        u.c()->goToPage(0);
        QTest::qWait(50);
        const QPoint on = u.at({300, 200}, 1).toPoint();
        QVERIFY(u.c()->rect().contains(on));
        emit u.c()->contextMenuRequested(on);
        QTRY_VERIFY(menu());
        u.touchTap(u.mid(menu()->row("Seite löschen")));
        QTRY_COMPARE(u.d()->pageCount(), 2);
        QCOMPARE(u.d()->page(0).id, first);
        QCOMPARE(u.d()->indexOf(second), -1);
    }
    void askWhereNotesGo()
    {
        Ui u;
        QSettings().remove("libraryChosen");
        const QString lib = paths::library();
        // Papier antippen: erst die Frage, noch keine Notiz
        u.touchTap(u.mid(u.find("paper-1")));
        QTRY_VERIFY(u.find("ask-library"));
        QTest::qWait(250);
        u.shot("wohin");
        QCOMPARE(u.w->documentCount(), 0);
        QVERIFY(!u.find("menu-cloud")); // ohne pCloud keine Auswahl dafür
        // Abbrechen: keine Notiz, beim nächsten Mal wieder die Frage
        QTest::keyClick(Sheet::active(), Qt::Key_Escape);
        QTRY_VERIFY(!u.find("ask-library"));
        QCOMPARE(u.w->documentCount(), 0);
        QVERIFY(!paths::libraryChosen());
        PageState page = *blankPage(Template::Dots);
        u.w->newNote(&page, 3);
        QTRY_VERIFY(u.find("ask-library"));
        QTest::qWait(250);
        u.touchTap(u.mid(u.find("menu-device")));
        QTRY_COMPARE(u.w->documentCount(), 1);
        QCOMPARE(u.d()->pageCount(), 3); // Papier und Anzahl sind nicht verloren
        QCOMPARE(int(u.d()->page(0).tpl.kind), int(Template::Dots));
        QCOMPARE(QFileInfo(u.d()->path()).path(), lib);
        QCOMPARE(paths::library(), lib);
        // Danach nie wieder
        u.w->newNote();
        QCOMPARE(u.w->documentCount(), 2);
        QVERIFY(!u.find("ask-library"));
    }
    void askOtherFolder()
    {
        Ui u;
        u.w->m_start->setTab(1); // „Meine Notizen“ zeigt noch den alten Ordner
        QSettings().remove("libraryChosen");
        const QString other = u.dir.path() + "/Uni";
        QDir().mkpath(other);
        u.w->newNote();
        QTRY_VERIFY(u.find("ask-library"));
        QTest::qWait(250);
        u.touchTap(u.mid(u.find("menu-folder")));
        QTRY_VERIFY(u.w->findChild<FilePicker *>());
        auto *f = u.w->findChild<FilePicker *>();
        f->enter(other);
        QTest::qWait(250);
        u.touchTap(u.mid(f->findChild<QWidget *>("sheet-ok")));
        QTRY_COMPARE(u.w->documentCount(), 1);
        QCOMPARE(paths::library(), other);
        QCOMPARE(QFileInfo(u.d()->path()).path(), other);
        u.draw({{100, 100}, {200, 120}});
        QVERIFY(u.d()->saveNow());
        QCOMPARE(QDir(other).entryList({"*.pdf"}).size(), 1);
        u.w->showStart();
        QCOMPARE(u.w->m_start->targetFolder(), other);
        QTRY_COMPARE(u.w->m_start->grid()->count(), 1);
        // Der voreingestellte Ordner bleibt nicht leer zurück; steht etwas darin, schon
        const QString usual = sys::home() + "/Motiz";
        for (const bool full : {false, true}) {
            QSettings().remove("library");
            QSettings().remove("libraryChosen");
            QCOMPARE(paths::library(), usual);
            QVERIFY(QFileInfo(usual).isDir());
            if (full)
                QVERIFY(QFile(usual + "/Alt.pdf").open(QIODevice::WriteOnly));
            u.w->askLibrary([] {});
            QTest::qWait(500); // bis die Karte steht
            u.touchTap(u.mid(u.find("menu-folder")));
            QTRY_VERIFY(u.w->findChild<FilePicker *>());
            u.w->findChild<FilePicker *>()->enter(other);
            QTest::qWait(250);
            u.touchTap(u.mid(u.w->findChild<FilePicker *>()->findChild<QWidget *>("sheet-ok")));
            QTRY_COMPARE(paths::library(), other);
            QCOMPARE(QFileInfo(usual).isDir(), full);
            QTest::qWait(250);
        }
    }
    void askWithCloud()
    {
        const QString drive = sys::home() + "/pCloudDrive";
        QVERIFY(QDir().mkpath(drive + "/Uni") && QDir().mkpath(drive + "/Applications"));
        {
            Ui u;
            QSettings().remove("libraryChosen");
            const QString lib = paths::library();
            StartPage *s = u.w->m_start;
            s->setTab(2);
            s->reveal(drive + "/Uni/x.pdf");
            u.w->newNote();
            QTRY_VERIFY(u.find("ask-library"));
            QTest::qWait(250);
            u.shot("wohin-pcloud");
            // Wer „auf diesem Gerät“ sagt, bekommt die Notiz auch dort, nicht im offenen Ordner von pCloud
            u.touchTap(u.mid(u.find("menu-device")));
            QTRY_COMPARE(u.w->documentCount(), 1);
            QCOMPARE(QFileInfo(u.d()->path()).path(), lib);
            QCOMPARE(int(SyncConfig::load().mode), int(SyncConfig::Off));
            // Aus dem Dokument heraus: ebenso
            u.w->newNote();
            QCOMPARE(QFileInfo(u.d()->path()).path(), lib);
            // Unterordner in pCloud bewusst geöffnet: dorthin, mit Hinweis
            u.w->showStart();
            u.w->newNote();
            QCOMPARE(QFileInfo(u.d()->path()).path(), drive + "/Uni");
            // Ganz oben in pCloud: in den Notizordner
            u.w->showStart();
            s->setTab(0);
            s->setTab(2);
            s->setTab(2);
            u.w->newNote();
            QCOMPARE(QFileInfo(u.d()->path()).path(), lib);
        }
        {
            Ui u;
            QSettings().remove("libraryChosen");
            u.w->newNote();
            QTRY_VERIFY(u.find("menu-cloud"));
            QTest::qWait(250);
            u.touchTap(u.mid(u.find("menu-cloud")));
            QTRY_COMPARE(u.w->documentCount(), 1);
            QCOMPARE(int(SyncConfig::load().mode), int(SyncConfig::Folder));
            u.draw({{100, 100}, {200, 120}});
            QVERIFY(u.d()->saveNow());
            const QString there = SyncConfig::load().folder + "/" + QFileInfo(u.d()->path()).fileName();
            QVERIFY(there.startsWith(drive));
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(there), 15000);
        }
        QDir(drive).removeRecursively();
    }
    void filesAsList()
    {
        Ui u;
        const QString lib = paths::library();
        for (const char *d : {"Biologie", "Statistik"})
            QDir().mkpath(lib + "/" + d);
        for (int i = 0; i < 24; ++i) {
            QFile f(lib + QStringLiteral("/Vorlesung %1%2.pdf").arg(i, 2, 10, QChar('0')).arg(i == 5 ? " mit einem wirklich sehr langen Namen, der nirgends ganz hineinpasst, auch nicht in eine Zeile" : ""));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(foreignPdf(1));
        }
        StartPage *s = u.w->m_start;
        FileGrid *g = s->grid();
        s->setTab(1);
        QTest::qWait(300);
        QVERIFY(!g->isList());
        QCOMPARE(g->count(), 26);
        const auto rows = [&](FileGrid *x) { return x->cardRect(1).top() > x->cardRect(0).top(); }; // untereinander
        QVERIFY(!rows(g));
        QWidget *b = s->findChild<QWidget *>("files-view");
        u.touchTap(u.mid(b));
        QTest::qWait(300);
        QVERIFY(g->isList() && rows(g));
        QVERIFY(g->cardRect(0).width() > g->width() * 0.9);
        u.shot("liste");
        // Ordner öffnen, zurück, „⋯“ und langes Drücken
        const auto at = [&](int row) { return g->mapTo(u.w.get(), QPoint(120, g->cardRect(row).center().y())); };
        u.touchTap(at(0));
        QTRY_COMPARE(s->targetFolder(), lib + "/Biologie");
        s->setTab(1);
        QTest::qWait(300);
        QCOMPARE(g->count(), 26);
        QTest::qWait(250);
        u.touchTap(g->mapTo(u.w.get(), g->menuRect(2).center()));
        QTRY_VERIFY(menu() && menu()->row("Umbenennen"));
        PopupPanel::closeCurrent();
        QTest::qWait(250);
        u.touchTap(at(3), 700);
        QTRY_VERIFY(menu() && menu()->row("Umbenennen"));
        PopupPanel::closeCurrent();
        QTest::qWait(250);
        // Datei öffnen
        const QString first = g->path(2);
        u.touchTap(at(2));
        QTRY_COMPARE(u.w->documentCount(), 1);
        QCOMPARE(u.d()->path(), first);
        // Die Dateiauswahl zeigt es genauso; dort umgestellt gilt auch auf der Startseite
        u.w->showStart();
        QTest::qWait(250);
        QVERIFY(g->isList());
        auto *f = FilePicker::choose(u.w.get(), FilePicker::Pdf, "PDF öffnen", lib, [](const QString &) {});
        QTest::qWait(300);
        QVERIFY(f->grid()->isList() && rows(f->grid()));
        u.shot("liste-auswahl");
        u.touchTap(u.mid(f->findChild<QWidget *>("files-view")));
        QTest::qWait(100);
        QVERIFY(!f->grid()->isList() && !rows(f->grid()));
        QTest::keyClick(f, Qt::Key_Escape);
        s->setTab(1);
        QTest::qWait(100);
        QVERIFY(!g->isList());
        // Umschalten mitten in der Liste: Was oben stand, bleibt in Sicht
        u.touchTap(u.mid(b));
        QTest::qWait(100);
        g->verticalScrollBar()->setValue(10 * 64);
        const QModelIndex top = g->indexAt(QPoint(120, 40));
        QVERIFY(top.row() > 5);
        u.touchTap(u.mid(b));
        QTest::qWait(100);
        QVERIFY(g->rect().intersects(g->cardRect(top.row())));
        // Beim nächsten Start noch so
        u.touchTap(u.mid(b));
        QVERIFY(FileGrid(true).isList());
        // Suche: Die Treffer haben ihre eigene Ansicht
        s->searchField()->setText("Vorlesung");
        QVERIFY(!b->isVisible());
        s->searchField()->clear();
        QVERIFY(b->isVisible());
        // Schmal und dunkel
        u.w->resize(480, 860);
        theme::setDark(true);
        s->setTab(1);
        QTest::qWait(300);
        u.shot("liste-schmal");
        QVERIFY(u.w->rect().contains(QRect(b->mapTo(u.w.get(), QPoint()), b->size())));
        QVERIFY(rows(g));
        theme::setDark(false);
    }
    void labelsKeepTheirFont()
    {
        // KDE setzt eigene Schriften für einzelne Klassen; die Beschriftungen sollen trotzdem unsere behalten
        Ui u;
        const QFont before = QApplication::font("QLabel");
        QFont other("Courier New", 10);
        QApplication::setFont(other, "QLabel");
        QApplication::setFont(other, "QLineEdit");
        QTest::qWait(20);
        QLabel l("Text", u.w->centralWidget());
        l.show();
        QLineEdit e(u.w->centralWidget());
        e.show();
        l.ensurePolished();
        e.ensurePolished();
        QCOMPARE(l.font().families().value(0), QString("Inter"));
        QCOMPARE(e.font().families().value(0), QString("Inter"));
        QApplication::setFont(before, "QLabel");
        QApplication::setFont(before, "QLineEdit");
    }
    void pictures()
    {
        for (const bool dark : {false, true}) {
            Ui u(dark ? QSize(860, 1180) : QSize(1280, 860));
            theme::setDark(dark);
            QVERIFY(u.open(foreignPdf(2)));
            begin(u, dark ? 2 : 0);
            Stretcher *s = st(u);
            const QPoint a = s->grip().toPoint(), b = a + along(dark ? 2 : 0, 170);
            QTest::mousePress(s, Qt::LeftButton, {}, a);
            for (int i = 1; i <= 10; ++i)
                QTest::mouseMove(s, a + (b - a) * i / 10);
            u.shot(dark ? "ziehen-dunkel" : "ziehen-hell");
            QTest::mouseRelease(s, Qt::LeftButton, {}, b);
            u.shot(dark ? "gezogen-dunkel" : "gezogen-hell");
            s->finish();
            if (dark) {
                QSettings().remove("libraryChosen");
                u.w->newNote();
                QTest::qWait(250);
                u.shot("wohin-dunkel");
            }
            theme::setDark(false);
        }
    }
};
UI_TEST_MAIN(TestUiSize)
#include "test_ui_size.moc"
