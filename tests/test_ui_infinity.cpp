// Infinity: die endlose Fläche mit Stift, Finger und Maus bedienen.
#include "uihelpers.h"

#include "pdf/PdfWriter.h"

class TestUiInfinity : public QObject {
    Q_OBJECT
    // Alles in Widget-Koordinaten: Die Seite dahinter wechselt beim Zoomen
    static void ink(Ui &u, const QVector<QPointF> &path, bool eraser = false)
    {
        u.penEvent(QEvent::TabletPress, path[0], 0.5, eraser);
        for (int i = 0; i + 1 < path.size(); ++i) {
            const int n = std::max(1, int(QLineF(path[i], path[i + 1]).length() / 5));
            for (int k = 1; k <= n; ++k)
                u.penEvent(QEvent::TabletMove, path[i] + (path[i + 1] - path[i]) * k / n, 0.5, eraser);
        }
        u.penEvent(QEvent::TabletRelease, path.last(), 0, eraser);
    }
    static void wheel(Ui &u, QPointF at, int notches)
    {
        static quint64 time = 5000000;
        for (int i = 0; i < std::abs(notches); ++i) {
            QWheelEvent e(at, u.c()->mapToGlobal(at), {}, {0, notches > 0 ? 120 : -120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            e.setTimestamp(time += 1000);
            QApplication::sendEvent(u.c(), &e);
        }
    }
    static void rest(Ui &u) // bis die Ansicht zur Ruhe gekommen ist
    {
        QTRY_VERIFY(std::abs(u.c()->view().scale - 2) < 1e-9);
        QTest::qWait(60);
    }
    static QPointF mid(Ui &u) { return QRectF(u.c()->rect().marginsRemoved(u.c()->insets())).center(); }
    static bool wantEndless(Ui &u)
    {
        const int n = u.w->documentCount();
        u.w->newEndless();
        QTest::qWait(30);
        return u.w->documentCount() == n + 1 && u.d()->endless();
    }
    static qsizetype count(Ui &u) { return u.d()->world().count(); }
    // Wie dick ein waagerechter Strich an dieser Stelle auf dem Bildschirm ist
    static int thickness(Ui &u, QPointF at)
    {
        QTest::qWait(250);
        const QImage img = u.c()->grab().toImage();
        const double k = img.width() / double(u.c()->width());
        int n = 0;
        for (int y = int((at.y() - 25) * k); y < int((at.y() + 25) * k); ++y)
            n += qGray(img.pixel(int(at.x() * k), y)) < 110;
        return qRound(n / k);
    }
    static Menu *menu() { return qobject_cast<Menu *>(PopupPanel::current()); }
private slots:
    void fromTheStartPage()
    {
        Ui u;
        u.shot("start");
        QWidget *tile = u.find("paper-infinity");
        QVERIFY(tile && tile->isVisible());
        QTest::mouseClick(tile, Qt::LeftButton);
        QTRY_COMPARE(u.w->documentCount(), 1);
        QVERIFY(u.d()->endless());
        QVERIFY2(u.d()->title().startsWith("Infinity "), qPrintable(u.d()->title()));
        QCOMPARE(int(u.d()->world().paper.kind), int(Template::Dots));
        QCOMPARE(u.t()->tool(), Tool::Pen);
        // Nichts, was Seiten braucht
        QVERIFY(!u.w->findChild<Sidebar *>()->isVisible());
        QVERIFY(u.find("pill-all")->isVisible());
        QCOMPARE(u.c()->zoomText(), QString("100 %"));
        u.shot("leer");
        // Eine gewöhnliche Notiz sieht aus wie immer
        u.note();
        QVERIFY(!u.d()->endless());
        QVERIFY(u.w->findChild<Sidebar *>()->isVisible());
        QVERIFY(!u.find("pill-all")->isVisible());
        QCOMPARE(u.d()->pageCount(), 1);
    }
    void detailsInDetails()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        const QPointF m = mid(u);
        const auto house = [&] {
            ink(u, {m + QPointF(-150, 60), m + QPointF(-150, -60), m + QPointF(0, -160), m + QPointF(150, -60), m + QPointF(150, 60), m + QPointF(-150, 60)});
            ink(u, {m + QPointF(-20, -20), m + QPointF(20, -20), m + QPointF(20, 20), m + QPointF(-20, 20), m + QPointF(-20, -20)});
        };
        house();
        QCOMPARE(count(u), 2);
        const int before = thickness(u, m + QPointF(0, 60));
        QVERIFY2(before >= 2 && before <= 8, qPrintable(QString::number(before)));
        u.shot("haus-1");
        // In das Fenster hinein, wieder ein Haus, und noch vier Mal
        for (int i = 0; i < 5; ++i) {
            wheel(u, m, 10);
            rest(u);
            house();
            QCOMPARE(count(u), 4 + 2 * i);
            // Der Stift ist auf dem Bildschirm immer gleich dick
            QVERIFY(std::abs(thickness(u, m + QPointF(60, 60)) - before) <= 1);
        }
        u.shot("haus-6");
        QVERIFY2(u.c()->zoomText().startsWith(u"×10"), qPrintable(u.c()->zoomText()));
        QVERIFY(u.c()->depth() > 15);
        // Alles zeigen und wieder zurück
        const inf::Frame deep = u.c()->viewFrame();
        u.c()->showAll();
        QTRY_VERIFY(u.c()->showsAll());
        rest(u);
        QVERIFY(std::abs(u.c()->depth()) < 2);
        u.shot("haus-alles");
        u.c()->showAll();
        QTRY_VERIFY(std::abs(inf::sight(deep, u.c()->viewFrame()).k - 1) < 1e-6);
        rest(u);
        QVERIFY(QLineF({}, inf::sight(deep, u.c()->viewFrame()).at).length() < 1);
        u.shot("haus-zurueck");
        // Rückgängig nimmt nur das Letzte weg, die Ansicht bleibt
        u.d()->undo();
        QCOMPARE(count(u), 11);
        QVERIFY(std::abs(inf::sight(deep, u.c()->viewFrame()).k - 1) < 1e-6);
        u.d()->redo();
        QCOMPARE(count(u), 12);
    }
    void farOutAndDeepDown()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        const QPointF m = mid(u);
        ink(u, {m + QPointF(-40, 0), m + QPointF(40, 0)});
        // 800 Rasten hinein, das sind mehr als 300 Verdopplungen: Da hört eine Kommazahl schon fast auf
        QElapsedTimer t;
        t.start();
        wheel(u, m + QPointF(3, 2), 800);
        QTest::qWait(30);
        qInfo("800 Rasten in %lld ms", t.elapsed());
        rest(u);
        QVERIFY(u.c()->depth() > 280);
        ink(u, {m + QPointF(-40, 30), m + QPointF(40, 30)});
        QCOMPARE(count(u), 2);
        QVERIFY(thickness(u, m + QPointF(0, 30)) >= 2);
        u.shot("tief");
        wheel(u, m, -1600);
        rest(u);
        QVERIFY(u.c()->depth() < -280);
        ink(u, {m + QPointF(-40, 30), m + QPointF(40, 30)});
        QCOMPARE(count(u), 3);
        QVERIFY(thickness(u, m + QPointF(0, 30)) >= 2);
        u.shot("weit");
        // Alles steht nach dem Speichern noch da, und die Ansicht auch
        QVERIFY(u.d()->saveNow());
        const QString path = u.d()->path();
        QVERIFY(QFileInfo(path).size() < 40000);
        const inf::Frame at = u.c()->viewFrame();
        // Weiter unterwegs, aber nichts mehr geändert: Aufgehen soll die Datei an der letzten Zeichnung
        wheel(u, m, 5);
        rest(u);
        u.d()->saveSoon();
        QVERIFY(u.d()->saveNow());
        Ui v;
        v.w->openPath(path);
        QTRY_COMPARE(v.w->documentCount(), 1);
        QTest::qWait(30);
        QVERIFY(v.d()->endless());
        QCOMPARE(count(v), 3);
        QVERIFY(std::abs(inf::sight(at, v.c()->viewFrame()).k - 1) < 1e-3);
    }
    void toolsWorkWhereverYouAre()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        const QPointF m = mid(u);
        ink(u, {m + QPointF(-200, -100), m + QPointF(200, -100)});
        wheel(u, m, 25);
        rest(u);
        ink(u, {m + QPointF(-60, 0), m + QPointF(60, 0)});
        ink(u, {m + QPointF(-60, 40), m + QPointF(60, 40)});
        QCOMPARE(count(u), 3);
        // Lasso um beide, verschieben
        u.t()->setTool(Tool::Select);
        ink(u, {m + QPointF(-90, -40), m + QPointF(90, -40), m + QPointF(90, 70), m + QPointF(-90, 70), m + QPointF(-90, -40)});
        QCOMPARE(int(u.c()->selection().size()), 2);
        u.shot("auswahl");
        ink(u, {m + QPointF(0, 20), m + QPointF(100, 120)});
        const QRectF moved = u.c()->selectionRect();
        QVERIFY2(QLineF(moved.center(), m + QPointF(100, 120)).length() < 12, "nicht mitgekommen");
        // Kopieren, einfügen, löschen
        u.c()->copySelection();
        u.c()->paste();
        QCOMPARE(count(u), 5);
        QCOMPARE(int(u.c()->selection().size()), 2);
        u.c()->deleteSelection();
        QCOMPARE(count(u), 3);
        // Farbe ändern
        u.c()->selectAll();
        rest(u);
        QTRY_COMPARE(int(u.c()->selection().size()), 3);
        u.c()->modifySelection([](Item &i) { i.color = Qt::red; });
        for (const inf::ChunkPtr &c : u.d()->world().chunks)
            for (const inf::Thing &t : c->things)
                QCOMPARE(t.item->color, QColor(Qt::red));
        u.c()->clearSelection();
        while (u.d()->canUndo())
            u.d()->undo();
        QCOMPARE(count(u), 0);
    }
    void eraseInTheDeep()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        const QPointF m = mid(u);
        wheel(u, m, 60);
        rest(u);
        ink(u, {m + QPointF(-100, 0), m + QPointF(100, 0)});
        ink(u, {m + QPointF(0, -40), m + QPointF(0, 40)}, true);
        QCOMPARE(count(u), 2);
        u.d()->undo();
        QCOMPARE(count(u), 1);
    }
    void pinchWithFingers()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        QTest::qWait(1100); // sonst zählt die Hand vom Test davor als Handballen
        const QPointF m = mid(u);
        QWindow *win = u.w->windowHandle();
        const auto at = [&](QPointF p) { return u.c()->mapTo(u.w.get(), p.toPoint()); };
        double was = u.c()->depth();
        for (int round = 0; round < 4; ++round) {
            QTest::touchEvent(win, u.finger()).press(1, at(m + QPointF(-50, 0))).press(2, at(m + QPointF(50, 0)));
            QTest::qWait(60);
            for (int i = 1; i <= 25; ++i) {
                QTest::touchEvent(win, u.finger()).move(1, at(m + QPointF(-50 - 10 * i, 0))).move(2, at(m + QPointF(50 + 10 * i, 0)));
                QTest::qWait(4);
            }
            QTest::touchEvent(win, u.finger()).release(1, at(m + QPointF(-300, 0))).release(2, at(m + QPointF(300, 0)));
            QVERIFY2(u.c()->depth() > was + 1.5, qPrintable(QString("Runde %1: %2 -> %3").arg(round).arg(was).arg(u.c()->depth())));
            was = u.c()->depth();
        }
        rest(u);
        QVERIFY(std::abs(u.c()->depth() - was) < 0.01);
        QCOMPARE(count(u), 0);
    }
    void textAndPictures()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        const QPointF m = mid(u);
        wheel(u, m, 30);
        rest(u);
        u.t()->setTool(Tool::Text);
        QTest::mouseClick(u.c(), Qt::LeftButton, {}, (m + QPointF(-100, -100)).toPoint());
        QTRY_VERIFY(u.editor());
        QTest::keyClicks(u.editor(), "Ganz klein hier drin");
        u.c()->finishEditing();
        QCOMPARE(count(u), 1);
        QImage img(300, 200, QImage::Format_RGB32);
        img.fill(QColor(80, 140, 220));
        QByteArray png;
        QBuffer b(&png);
        b.open(QIODevice::WriteOnly);
        img.save(&b, "PNG");
        QVERIFY(u.c()->insertImages({png}, m + QPointF(150, 150)));
        QCOMPARE(count(u), 2);
        u.shot("bild");
        // Suche findet den Text und fliegt hin
        u.c()->clearSelection();
        u.c()->showAll(false);
        wheel(u, m, -60);
        rest(u);
        const double far = u.c()->depth();
        u.w->trigger("search");
        auto *side = u.w->findChild<Sidebar *>();
        QVERIFY(side->isVisible());
        side->findChild<QLineEdit *>()->setText("klein hier");
        QTRY_COMPARE(side->findChild<QListWidget *>()->count(), 1);
        QTRY_VERIFY(u.c()->depth() > far + 5);
        rest(u);
        u.shot("suche");
        // Der zweite Reiter ist eine gewöhnliche Notiz, die Suche dort bleibt zu
        u.note();
        QVERIFY(!u.d()->endless());
    }
    void placesAndPaper()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        const QPointF m = mid(u);
        wheel(u, m + QPointF(80, 10), 20);
        rest(u);
        const inf::Frame at = u.c()->viewFrame();
        u.d()->setPlaces({{"Hier", at}});
        u.c()->flyTo(inf::Frame());
        QTRY_VERIFY(std::abs(u.c()->depth()) < 1e-6);
        rest(u);
        auto *zoom = u.w->findChild<QWidget *>("pill-zoom");
        QVERIFY(zoom);
        QTest::mouseClick(zoom, Qt::LeftButton);
        QVERIFY(menu());
        u.shot("stellen");
        QTest::mouseClick(menu()->row("Hier"), Qt::LeftButton);
        QTRY_VERIFY(std::abs(inf::sight(at, u.c()->viewFrame()).k - 1) < 1e-6);
        rest(u);
        Template t = u.d()->world().paper;
        for (const auto k : {Template::Grid, Template::Lined, Template::Blank}) {
            t.kind = k;
            u.d()->setPaper(t);
            u.shot(QString("papier-%1").arg(int(k)));
            QCOMPARE(int(u.d()->page(0).tpl.kind) >= 0, true);
        }
        QCOMPARE(int(u.d()->world().paper.kind), int(Template::Blank));
        QCOMPARE(u.d()->world().places.size(), 1);
    }
    void outAndIntoOtherFiles()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        const QPointF m = mid(u);
        ink(u, {m + QPointF(-200, -100), m + QPointF(200, -100), m + QPointF(200, 100)});
        wheel(u, m, 30);
        rest(u);
        waitPenIdle(); // die Maus gleich nach dem Stift ist meist nur sein Echo
        u.t()->setTool(Tool::Text);
        QTest::mouseClick(u.c(), Qt::LeftButton, {}, (m + QPointF(-100, -100)).toPoint());
        QTRY_VERIFY(u.editor());
        QTest::keyClicks(u.editor(), "Nadel im Heuhaufen");
        u.c()->finishEditing();
        QVERIFY(u.d()->saveNow());
        const QString path = u.d()->path();
        // Der Überblick ist eine gewöhnliche PDF
        WriteOptions flat;
        flat.flattenAll = true;
        const auto over = PdfSource::open(writePdf(u.d()->state(), flat));
        QVERIFY(over && over->pageCount() == 1 && !PdfSource::stateFor(over).world);
        const QImage img = TileRenderer::renderPage(*inf::overviewPage(u.d()->world()), 2);
        int dark = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x)
                dark += qGray(img.pixel(x, y)) < 100;
        QVERIFY2(dark > 500, qPrintable(QString::number(dark)));
        img.save(qEnvironmentVariable("NB_KEEP", u.dir.path()) + "/ui-ueberblick.png");
        // In einer gewöhnlichen Notiz ist sie eine gewöhnliche Seite, auch allein und nach dem Speichern
        u.note();
        u.d()->insertPages(1, PdfSource::stateFor(PdfSource::open(fileBytes(path))).pages);
        QCOMPARE(u.d()->pageCount(), 2);
        u.d()->removePages({0});
        QVERIFY(u.d()->saveNow());
        QVERIFY(!u.d()->endless());
        const auto again = PdfSource::open(fileBytes(u.d()->path()));
        QVERIFY(again && !PdfSource::stateFor(again).world);
        QCOMPARE(again->pageCount(), 1);
        const QString plain = u.d()->path();
        // Umgekehrt kommt eine PDF als Bild auf die endlose Fläche
        emit u.w->findChild<TabStrip *>()->activated(0);
        QTest::qWait(30);
        const qsizetype before = count(u);
        u.c()->insertPdfObjects(PdfSource::open(fileBytes(plain)), {0});
        QCOMPARE(count(u), before + 1);
        QCOMPARE(int(u.c()->selection().first()->type), int(ItemType::Image));
        u.shot("pdf-als-bild");
        // Von der Startseite aus findet die Suche auch, was im Überblick viel zu klein ist
        emit u.w->findChild<StartPage *>()->openHit(path, 0, 0, "heuhaufen");
        QTRY_COMPARE(u.w->findChild<Sidebar *>()->findChild<QListWidget *>()->count(), 1);
    }
    void changedOutside()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        const QPointF m = mid(u);
        ink(u, {m, m + QPointF(80, 0)});
        QVERIFY(u.d()->saveNow());
        const QByteArray one = fileBytes(u.d()->path());
        ink(u, {m + QPointF(0, 40), m + QPointF(80, 40)});
        QVERIFY(u.d()->saveNow());
        wheel(u, m, 15);
        rest(u);
        const inf::Frame at = u.c()->viewFrame();
        // Auf einem anderen Gerät geändert: neuer Inhalt, gleiche Ansicht
        QTest::qWait(1100);
        QFile f(u.d()->path());
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(one) == one.size());
        f.close();
        u.d()->checkExternalChange();
        QCOMPARE(count(u), 1);
        QVERIFY(std::abs(inf::sight(at, u.c()->viewFrame()).k - 1) < 1e-6);
    }
    void switchingTabs()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        const QPointF m = mid(u);
        ink(u, {m, m + QPointF(60, 0)});
        wheel(u, m, 40);
        rest(u);
        const inf::Frame at = u.c()->viewFrame();
        u.note();
        u.draw({{100, 100}, {200, 120}});
        QCOMPARE(u.items(), 1);
        auto *tabs = u.w->findChild<TabStrip *>();
        emit tabs->activated(0);
        QTest::qWait(30);
        QVERIFY(u.d()->endless());
        const inf::Sight s = inf::sight(at, u.c()->viewFrame());
        QVERIFY2(std::abs(s.k - 1) < 1e-3 && QLineF({}, s.at).length() < 1, qPrintable(QString("%1 %2 %3").arg(s.k).arg(s.at.x()).arg(s.at.y())));
        emit tabs->activated(1);
        QTest::qWait(30);
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.d()->pageCount(), 1);
    }
    void pageThingsStayAway()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        const QPointF m = mid(u);
        ink(u, {m, m + QPointF(60, 0)});
        for (const char *a : {"overview", "addpage", "extend", "snip", "mark", "fit", "search", "search", "undo", "redo"}) {
            u.w->trigger(a);
            QTest::qWait(20);
            QVERIFY2(u.d()->endless() && u.d()->pageCount() == 1, a);
        }
        QVERIFY(u.t()->tool() != Tool::Snip && u.t()->tool() != Tool::TextMark);
        for (const char *k : {"Ctrl+Home", "Ctrl+0", "PgDown", "PgUp", "Home", "End", "M", "Ctrl+G"}) {
            QTest::keySequence(u.w.get(), QKeySequence(k));
            QTest::qWait(20);
            if (PopupPanel::current())
                PopupPanel::current()->hide();
        }
        QCOMPARE(count(u), 1);
        QCOMPARE(u.d()->pageCount(), 1);
    }
    void bigPicturesStayFast()
    {
        Ui u;
        QVERIFY(wantEndless(u));
        // 100 000 Striche über viele Größenordnungen, wie eine Zeichnung, an der man wochenlang sitzt
        QVector<inf::Thing> l;
        l.reserve(100000);
        quint32 r = 7;
        const auto next = [&] { return (r = r * 1664525 + 1013904223) / 4294967296.0; };
        for (int i = 0; i < 100000; ++i) {
            const auto f = std::make_shared<const inf::Frame>(inf::Frame().at({(next() - 0.5) * 9000, (next() - 0.5) * 6000}).scaled(std::exp2(-14 * next() * next())));
            Item it;
            it.type = ItemType::Stroke;
            it.color = QColor::fromHsv(int(next() * 359), 200, 190);
            it.width = 1.4;
            const double a = next() * 6.3;
            for (int k = 0; k < 24; ++k)
                it.pts << StrokePoint{float(std::cos(a) * k * 5 + 8 * std::sin(k * 0.9)), float(std::sin(a) * k * 5 + 8 * std::cos(k * 0.7)), 0.5f};
            l << inf::thing(finalize(std::move(it)), f);
        }
        auto w = std::make_shared<inf::World>(u.d()->world().appended(l));
        DocState st = u.d()->state();
        st.world = w;
        QTemporaryDir dir;
        const QString path = dir.path() + "/gross.pdf";
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QString err;
            f.write(writePdf(st, {}, &err));
            QVERIFY2(err.isEmpty(), qPrintable(err));
        }
        qInfo("%lld KB", QFileInfo(path).size() / 1024);
        QElapsedTimer t;
        t.start();
        u.w->openPath(path);
        QTRY_COMPARE(u.w->documentCount(), 2);
        qInfo("offen nach %lld ms", t.elapsed());
        QCOMPARE(count(u), 100000);
        u.c()->showAll(false);
        QTest::qWait(1500);
        u.shot("gross-alles");
        const QPointF m = mid(u);
        const auto smooth = [&](const char *what, int steps, const std::function<void(int)> &f) {
            QVector<double> l;
            for (int i = 0; i < steps; ++i) {
                QElapsedTimer one;
                one.start();
                f(i);
                QCoreApplication::processEvents();
                l << one.nsecsElapsed() / 1e6;
            }
            std::sort(l.begin(), l.end());
            qInfo("%s: Mitte %.1f ms, 95 %% unter %.1f ms, höchstens %.1f ms", what, l[l.size() / 2], l[l.size() * 95 / 100], l.last());
            return l[l.size() * 95 / 100];
        };
        QVERIFY(smooth("hinein", 120, [&](int) { wheel(u, m + QPointF(60, 40), 1); u.c()->repaint(); }) < 120);
        QVERIFY(smooth("hinaus", 120, [&](int) { wheel(u, m, -1); u.c()->repaint(); }) < 120);
        rest(u);
        u.c()->showAll(false);
        QTest::qWait(600);
        QVERIFY(smooth("schreiben", 20, [&](int i) { ink(u, {m + QPointF(-100, i * 6), m + QPointF(100, i * 6)}); }) < 250);
        QCOMPARE(count(u), 100020);
        QVERIFY(smooth("zurück", 20, [&](int) { u.d()->undo(); u.c()->repaint(); }) < 120);
        t.restart();
        ink(u, {m, m + QPointF(30, 30)});
        u.d()->saveSoon();
        const qint64 blocked = t.elapsed();
        QTRY_VERIFY_WITH_TIMEOUT(!u.d()->hasUnsavedChanges(), 20000);
        qInfo("Speichern: Oberfläche %lld ms, fertig nach %lld ms", blocked, t.elapsed());
    }
};

UI_TEST_MAIN(TestUiInfinity)
#include "test_ui_infinity.moc"
