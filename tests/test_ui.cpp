#include "uihelpers.h"

#include <QLineEdit>
#include <QListWidget>
#include <QTextEdit>

static QVector<QPointF> circle(QPointF m, double r, double from = 0, double to = 2 * M_PI)
{
    QVector<QPointF> p;
    for (int i = 0; i <= 60; ++i) {
        const double a = from + (to - from) * i / 60;
        p << m + QPointF(std::cos(a), std::sin(a)) * r;
    }
    return p;
}
static QVector<QPointF> box(QRectF r) { return {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft(), r.topLeft()}; }

class TestUi : public QObject {
    Q_OBJECT
    // Der erste Buchstabe öffnet das Textfeld, die nächsten gehen schon hinein
    static void typeOn(const QString &s)
    {
        for (QChar ch : s)
            QTest::keyClick(QApplication::focusWidget(), ch.toLatin1());
    }

private slots:
    void penWritesAndUndo()
    {
        Ui u;
        u.note();
        u.draw({{100, 100}, {250, 120}});
        QCOMPARE(u.items(), 1);
        const ItemPtr s = u.last();
        QCOMPARE(s->type, ItemType::Stroke);
        QVERIFY2(QLineF(s->pts.first().pos(), {100, 100}).length() < 1.5, qPrintable(QString::number(s->pts.first().x)));
        QVERIFY(QLineF(s->pts.last().pos(), {250, 120}).length() < 1.5);
        u.draw({{100, 200}, {250, 220}});
        QCOMPARE(u.items(), 2);
        u.w->trigger("undo");
        QCOMPARE(u.items(), 1);
        u.w->trigger("redo");
        QCOMPARE(u.items(), 2);
        // Tipp mit dem Stift ergibt einen Punkt (i-Punkt)
        u.draw({{300, 300}, {300, 300}});
        QCOMPARE(u.items(), 3);
        QVERIFY(u.last()->bounds.width() > 0.5);
    }
    void saveAndReopen()
    {
        Ui u;
        u.note(Template::Grid);
        u.draw({{100, 100}, {250, 120}});
        const QString p = u.d()->path();
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(p), 6000);
        QVERIFY(u.d()->saveNow());
        const auto src = PdfSource::open([&] { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }());
        QVERIFY(src);
        QCOMPARE(src->info(0).items.size(), 1);
        QVERIFY(u.w->closeAll());
        QCOMPARE(QSettings().value("session").toStringList(), QStringList{p});
    }
    void palmIsIgnored()
    {
        Ui u;
        u.note();
        u.c()->setZoomPercent(200);
        const auto v0 = u.c()->view();
        // Stift schreibt, dabei liegt der Handballen auf und rutscht
        u.draw({{100, 100}, {150, 100}}, 0, false, {}, false);
        QTest::touchEvent(u.c(), u.finger()).press(1, QPoint(600, 500), u.c());
        QTest::touchEvent(u.c(), u.finger()).move(1, QPoint(600, 300), u.c());
        u.penEvent(QEvent::TabletMove, u.at({200, 100}), 0.5);
        QTest::touchEvent(u.c(), u.finger()).move(1, QPoint(600, 200), u.c());
        QTest::touchEvent(u.c(), u.finger()).release(1, QPoint(600, 200), u.c());
        u.penEvent(QEvent::TabletRelease, u.at({200, 100}), 0);
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.c()->view().offset, v0.offset);
        QVERIFY(u.last()->bounds.width() > 95);
        // Hand lag schon vorher auf, dann erst der Stift: Ansicht darf danach nicht weiterwandern
        waitPenIdle();
        QTest::touchEvent(u.c(), u.finger()).press(1, QPoint(600, 500), u.c());
        QTest::touchEvent(u.c(), u.finger()).move(1, QPoint(600, 497), u.c());
        const auto v1 = u.c()->view();
        u.draw({{100, 150}, {200, 150}});
        QTest::touchEvent(u.c(), u.finger()).move(1, QPoint(600, 300), u.c());
        QTest::touchEvent(u.c(), u.finger()).release(1, QPoint(600, 300), u.c());
        QTest::qWait(60);
        QCOMPARE(u.c()->view().offset, v1.offset);
        QCOMPARE(u.items(), 2);
    }
    void fingersScrollAndZoom()
    {
        Ui u;
        u.note();
        u.w->trigger("addpage");
        u.c()->setZoomPercent(150);
        u.c()->goToPage(0);
        const auto v0 = u.c()->view();
        QTest::touchEvent(u.c(), u.finger()).press(1, QPoint(500, 600), u.c());
        for (int y = 590; y >= 400; y -= 10)
            QTest::touchEvent(u.c(), u.finger()).move(1, QPoint(500, y), u.c());
        QVERIFY2(std::abs(u.c()->view().offset.y() - v0.offset.y() - 200) < 25, qPrintable(QString::number(u.c()->view().offset.y() - v0.offset.y())));
        QTest::touchEvent(u.c(), u.finger()).release(1, QPoint(500, 400), u.c());
        QCOMPARE(u.items(), 0);
        QTest::qWait(700); // Ausrollen
        const double z = u.c()->zoomPercent();
        QTest::touchEvent(u.c(), u.finger()).press(1, QPoint(400, 400), u.c()).press(2, QPoint(600, 400), u.c());
        const QPointF mid = u.c()->mapFromPage(0, {0, 0});
        for (int k = 1; k <= 10; ++k)
            QTest::touchEvent(u.c(), u.finger()).move(1, QPoint(400 - 10 * k, 400), u.c()).move(2, QPoint(600 + 10 * k, 400), u.c());
        // Die ersten Punkte Weg zählen noch nicht als Zoomen
        const double f = u.c()->zoomPercent() / z;
        QVERIFY2(f > 1.75 && f < 2.01, qPrintable(QString::number(f)));
        // Punkt zwischen den Fingern bleibt stehen
        const QPointF expected = QPointF(500, 400) + (mid - QPointF(500, 400)) * f;
        QVERIFY(QLineF(u.c()->mapFromPage(0, {0, 0}), expected).length() < 8);
        QTest::touchEvent(u.c(), u.finger()).release(1, QPoint(300, 400), u.c()).release(2, QPoint(700, 400), u.c());
        QCOMPARE(u.items(), 0);
        // Zwei-Finger-Tipp macht rückgängig
        u.c()->fitWidth();
        u.draw({{100, 100}, {150, 100}});
        QCOMPARE(u.items(), 1);
        QTest::qWait(1050); // gleich nach dem Schreiben wäre es der Handballen
        QTest::touchEvent(u.c(), u.finger()).press(1, QPoint(400, 400), u.c()).press(2, QPoint(500, 400), u.c());
        QTest::touchEvent(u.c(), u.finger()).release(1, QPoint(400, 400), u.c()).release(2, QPoint(500, 400), u.c());
        QCOMPARE(u.items(), 0);
    }
    void eraser()
    {
        Ui u;
        u.note();
        u.draw({{100, 100}, {300, 100}});
        // Radiererende des Stifts, quer durch die Mitte
        u.draw({{200, 80}, {200, 120}}, 0, true);
        QCOMPARE(u.items(), 2);
        const auto a = u.d()->page(0).items[0], b = u.d()->page(0).items[1];
        QVERIFY(a->bounds.right() < 200 && b->bounds.left() > 200);
        // in einem Schritt rückgängig
        u.w->trigger("undo");
        QCOMPARE(u.items(), 1);
        // Stifttaste radiert ebenfalls
        u.draw({{200, 80}, {200, 120}}, 0, false, Qt::MiddleButton);
        QCOMPARE(u.items(), 2);
        // Stifttaste ohne Aufsetzen tut nichts
        const QPointF p = u.at({150, 100});
        QTabletEvent hover(QEvent::TabletPress, Ui::pen(), p, u.c()->mapToGlobal(p), 0, 0, 0, 0, 0, 0, {}, Qt::MiddleButton, Qt::MiddleButton);
        QApplication::sendEvent(u.c(), &hover);
        QCOMPARE(u.items(), 2);
        QVERIFY(!u.c()->isDrawing());
        // Ganze Striche
        u.t()->eraseWhole = true;
        u.t()->setTool(Tool::Eraser);
        u.draw({{120, 90}, {120, 110}});
        QCOMPARE(u.items(), 1);
    }
    void lassoMoveScaleRotate()
    {
        Ui u;
        u.note();
        u.draw({{100, 100}, {200, 100}});
        u.draw({{100, 130}, {200, 130}});
        u.draw({{100, 400}, {200, 400}});
        u.t()->setTool(Tool::Select);
        u.draw(box({80, 80, 140, 70}));
        QCOMPARE(u.c()->selection().size(), 2);
        u.shot("auswahl");
        // verschieben
        u.draw({{150, 115}, {250, 215}});
        QCOMPARE(u.items(), 3);
        QCOMPARE(u.c()->selection().size(), 2);
        QRectF b = u.c()->selection()[0]->bounds;
        QVERIFY2(QLineF(b.center(), {250, 200}).length() < 3, qPrintable(QStringLiteral("%1 %2").arg(b.center().x()).arg(b.center().y())));
        // an der Ecke größer ziehen
        const QRectF sel = QRectF(u.c()->selection()[0]->bounds).united(u.c()->selection()[1]->bounds);
        const double w0 = sel.width();
        u.draw({sel.bottomRight(), sel.bottomRight() + QPointF(sel.width(), sel.height())});
        const QRectF big = QRectF(u.c()->selection()[0]->bounds).united(u.c()->selection()[1]->bounds);
        QVERIFY2(big.width() > w0 * 1.6 && big.width() < w0 * 2.4, qPrintable(QString::number(big.width() / w0)));
        // kopieren, einfügen, löschen
        u.c()->copySelection();
        u.c()->paste();
        QCOMPARE(u.items(), 5);
        u.c()->deleteSelection();
        QCOMPARE(u.items(), 3);
        for (int i = 0; i < 3; ++i)
            u.w->trigger("undo"); // Löschen, Einfügen, Vergrößern
        QVERIFY(std::abs(QRectF(u.d()->page(0).items[1]->bounds).united(u.d()->page(0).items[2]->bounds).width()) < 400);
        QCOMPARE(u.items(), 3);
    }
    void moveToOtherPage()
    {
        Ui u;
        u.note();
        u.w->trigger("addpage");
        QCOMPARE(u.d()->pageCount(), 2);
        u.c()->fitPage();
        u.c()->setZoomPercent(45);
        u.c()->goToPage(0);
        u.draw({{100, 700}, {200, 700}});
        QCOMPARE(u.items(0), 1);
        u.t()->setTool(Tool::Select);
        u.draw(box({80, 680, 140, 40}));
        QCOMPARE(u.c()->selection().size(), 1);
        waitPenIdle(); // Maus wird direkt nach dem Stift ignoriert
        const QPoint a = u.at({150, 700}).toPoint(), b = u.at({150, 100}, 1).toPoint();
        QTest::mousePress(u.c(), Qt::LeftButton, {}, a);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(u.c(), a + (b - a) * i / 10);
        QTest::mouseRelease(u.c(), Qt::LeftButton, {}, b);
        QCOMPARE(u.items(0), 0);
        QCOMPARE(u.items(1), 1);
        QVERIFY(std::abs(u.last(1)->bounds.center().y() - 100) < 4);
        u.w->trigger("undo");
        QCOMPARE(u.items(0), 1);
        QCOMPARE(u.items(1), 0);
    }
    void shapesByDragAndHold()
    {
        Ui u;
        u.note(Template::Blank);
        u.t()->setTool(Tool::Shape);
        for (int k = 0; k < int(ShapeKind::Count); ++k) {
            u.t()->shape = ShapeKind(k);
            const QPointF p(40 + (k % 5) * 105, 60 + (k / 5) * 110);
            u.t()->shapeFill = k % 3 ? QColor(0, 0, 0, 0) : QColor(60, 140, 250, 60);
            u.draw({p, p + QPointF(80, 70)});
            QCOMPARE(u.items(), k + 1);
            QCOMPARE(u.last()->type, ItemType::Shape);
            u.c()->clearSelection();
            u.t()->setTool(Tool::Shape);
        }
        u.shot("formen");
        // Freihandkreis, kurz stillhalten -> saubere Ellipse
        u.t()->setTool(Tool::Pen);
        u.draw(circle({300, 700}, 50, 0.1, 6.35), 0, false, {}, false);
        QTest::qWait(900);
        u.penEvent(QEvent::TabletRelease, u.at({350, 703}), 0);
        QCOMPARE(u.last()->type, ItemType::Shape);
        QCOMPARE(u.last()->shape, ShapeKind::Ellipse);
    }
    // „Schieben“ mit Maus und Stift: Klick wählt aus, Ziehen rollt weiter
    void handSelectsByClick()
    {
        Ui u;
        u.note(Template::Blank);
        const auto shape = [&](ShapeKind k, const QRectF &r) {
            Item it;
            it.type = ItemType::Shape;
            it.shape = k;
            it.rect = r;
            u.d()->addItems(0, {finalize(std::move(it))});
        };
        shape(ShapeKind::Rect, {100, 100, 160, 100});
        u.t()->setTool(Tool::Hand);
        const QPointF before = u.at({0, 0});
        u.drag({180, 150}, {180, 120});
        QVERIFY(QLineF(before, u.at({0, 0})).length() > 10);
        QVERIFY(!u.c()->hasSelection());
        QCOMPARE(u.last()->rect, QRectF(100, 100, 160, 100));
        // Die mittlere Maustaste rollt nur
        QTest::mouseClick(u.c(), Qt::MiddleButton, {}, u.at({180, 150}).toPoint());
        QVERIFY(!u.c()->hasSelection());
        u.click({180, 150});
        QVERIFY(u.c()->hasSelection());
        QCOMPARE(u.t()->tool(), Tool::Hand);
        QTest::mouseClick(u.c(), Qt::MiddleButton, {}, u.at({450, 380}).toPoint());
        QVERIFY(u.c()->hasSelection());
        u.drag({180, 150}, {210, 180});
        QVERIFY(std::abs(u.last()->rect.x() - 130) < 2 && std::abs(u.last()->rect.y() - 130) < 2);
        const QRectF r = u.last()->rect;
        u.drag(r.bottomRight(), r.bottomRight() - QPointF(60, 40));
        QVERIFY(u.last()->rect.width() < r.width() - 20);
        u.click({450, 380});
        QVERIFY(!u.c()->hasSelection());
        // Stift: antippen, dann verschieben. Handschrift lässt sich so nicht aus Versehen greifen.
        const QRectF s = u.last()->rect;
        u.t()->setTool(Tool::Pen);
        u.draw({{300, 340}, {400, 340}});
        u.t()->setTool(Tool::Hand);
        u.draw({{350, 340}});
        QVERIFY(!u.c()->hasSelection());
        u.draw({s.center()});
        QVERIFY(u.c()->hasSelection());
        u.draw({s.center(), s.center() + QPointF(40, 0)});
        QVERIFY(std::abs(u.d()->page(0).items.first()->rect.x() - s.x() - 40) < 2);
        // Werkzeugwechsel hebt die Auswahl auf
        u.t()->setTool(Tool::Pen);
        QVERIFY(!u.c()->hasSelection());
        // Rahmen um die Seite: nur auf seiner Linie, innen rollt es weiter
        waitPenIdle();
        u.t()->setTool(Tool::Hand);
        const QRectF frame = u.d()->page(0).rect().adjusted(20, 20, -20, -20);
        shape(ShapeKind::Rect, frame);
        u.click({450, 380});
        QVERIFY(!u.c()->hasSelection());
        u.click({frame.left(), 380});
        QVERIFY(u.c()->hasSelection());
        u.drag({450, 380}, {450, 340});
        QCOMPARE(u.last()->rect, frame);
        // Doppelklick beschriftet, auch beim Schieben
        const QPointF in = u.d()->page(0).items.first()->rect.center();
        QTest::mouseDClick(u.c(), Qt::LeftButton, {}, u.at(in).toPoint());
        QVERIFY(u.editor());
    }
    // Mit der Maus ist der Zeiger bei Stift und Radierer zu sehen, der echte Stift braucht keinen
    void mousePointerIsVisible()
    {
        Ui u;
        u.note(Template::Blank);
        waitPenIdle();
        const auto over = [&](QPointF p) {
            const QPointF at = u.at(p);
            QMouseEvent e(QEvent::MouseMove, at, u.c()->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(u.c(), &e);
        };
        const auto shape = [&] { return u.c()->cursor().shape(); };
        const auto image = [&] { return u.c()->cursor().pixmap().toImage(); };
        // Groß genug, deckend, und die Spitze sitzt auf dem Treffpunkt
        const auto check = [&](const QColor &want) {
            const QImage i = image();
            const double k = i.devicePixelRatio();
            QCOMPARE(k, u.c()->devicePixelRatioF());
            int solid = 0, tinted = 0;
            for (int y = 0; y < i.height(); ++y)
                for (int x = 0; x < i.width(); ++x) {
                    solid += i.pixelColor(x, y).alpha() > 200;
                    tinted += i.pixelColor(x, y) == want;
                }
            QVERIFY2(solid > 250 * k * k, qPrintable(QString::number(solid)));
            QVERIFY2(tinted > 60 * k * k, qPrintable(QString::number(tinted)));
            const QPoint hot = (QPointF(u.c()->cursor().hotSpot()) * k).toPoint();
            QVERIFY(i.pixelColor(hot).alpha() > 200);
            // Links unter der Spitze ist nur noch der Rand
            const QPoint off = hot + QPoint(-qRound(4 * k), qRound(4 * k));
            QVERIFY(!i.rect().contains(off) || i.pixelColor(off).alpha() < 40);
        };
        u.t()->selectPen(0);
        PenPreset pen = u.t()->pen();
        pen.color = QColor(200, 30, 30);
        u.t()->updatePen(0, pen);
        over({200, 200});
        QCOMPARE(shape(), Qt::BitmapCursor);
        check(pen.color);
        const auto key = u.c()->cursor().pixmap().cacheKey();
        over({210, 205});
        QCOMPARE(u.c()->cursor().pixmap().cacheKey(), key); // nicht bei jeder Bewegung neu
        // Andere Farbe und Radierer gelten sofort, auch wenn die Maus still steht
        pen.color = QColor(20, 90, 200);
        u.t()->updatePen(0, pen);
        check(pen.color);
        const QImage pencil = image();
        u.t()->setTool(Tool::Eraser);
        QCOMPARE(shape(), Qt::BitmapCursor);
        QVERIFY(image() != pencil);
        check(QColor(0xF4, 0x8F, 0xB1));
        u.t()->setTool(Tool::Hand);
        QCOMPARE(shape(), Qt::OpenHandCursor);
        u.t()->setTool(Tool::Pen);
        // Beim Schreiben mit der Maus bleibt er
        u.drag({200, 200}, {300, 220});
        QCOMPARE(u.items(), 1);
        QCOMPARE(shape(), Qt::BitmapCursor);
        // Echter Stift: nur der Punkt auf dem Blatt, danach zeigt sich die Maus wieder
        u.penEvent(QEvent::TabletMove, u.at({250, 300}), 0);
        QCOMPARE(shape(), Qt::BlankCursor);
        QTest::qWait(1300);
        over({260, 300});
        QCOMPARE(shape(), Qt::BitmapCursor);
        // Bild zum Ansehen: Zeiger auf hellem und dunklem Grund
        if (const QString dir = qEnvironmentVariable("NB_KEEP"); !dir.isEmpty()) {
            const double k = u.c()->devicePixelRatioF();
            QPixmap sheet(QSize(300, 120) * k);
            sheet.setDevicePixelRatio(k);
            sheet.fill(Qt::white);
            QPainter p(&sheet);
            p.fillRect(QRect(0, 60, 300, 60), QColor(40, 42, 48));
            int x = 10;
            for (const QColor &c : {QColor(Qt::black), QColor(200, 30, 30), QColor(20, 90, 200), QColor(255, 224, 59), QColor(Qt::white), QColor()}) {
                if (c.isValid()) {
                    pen.color = c;
                    u.t()->updatePen(0, pen);
                } else {
                    u.t()->setTool(Tool::Eraser);
                }
                p.drawPixmap(x, 14, u.c()->cursor().pixmap());
                p.drawPixmap(x, 74, u.c()->cursor().pixmap());
                x += 48;
            }
            p.end();
            sheet.save(dir + "/ui-zeiger.png");
        }
    }
    // Formwerkzeug: Griffe ändern die Größe, daneben und in einer frischen Form entsteht eine neue
    void shapeToolResizesOrDraws()
    {
        Ui u;
        u.note(Template::Blank);
        u.w->activateWindow();
        const auto item = [&](int i) { return u.d()->page(0).items.at(i); };
        const auto moved = [](const QRectF &a, const QRectF &b) { return std::max(QLineF(a.topLeft(), b.topLeft()).length(), QLineF(a.bottomRight(), b.bottomRight()).length()); };
        u.t()->setTool(Tool::Shape);
        u.t()->shape = ShapeKind::Rect;
        emit u.t()->stateChanged();
        u.drag({100, 100}, {260, 200});
        QCOMPARE(u.items(), 1);
        QVERIFY(u.c()->isFresh() && u.find("sel-edit") && !u.find("sel-edit")->isVisible());
        u.shot("form-frisch");
        // frisch gezeichnet: Ecke ziehen
        u.drag({260, 200}, {300, 240});
        QCOMPARE(u.items(), 1);
        QVERIFY(moved(item(0)->rect, {100, 100, 200, 140}) < 3);
        QVERIFY(u.c()->hasSelection() && !u.c()->isFresh() && u.find("sel-edit")->isVisible());
        // Seite ziehen, dann in der Mitte anfassen und verschieben
        u.drag({300, 170}, {280, 170});
        QVERIFY(moved(item(0)->rect, {100, 100, 180, 140}) < 3);
        u.drag({190, 170}, {200, 190});
        QCOMPARE(u.items(), 1);
        QVERIFY(moved(item(0)->rect, {110, 120, 180, 140}) < 3);
        // daneben: neue Form. In ihr gleich noch eine, denn angetippt wurde sie nicht.
        u.drag({100, 320}, {300, 520});
        QCOMPARE(u.items(), 2);
        u.drag({150, 370}, {250, 420});
        QCOMPARE(u.items(), 3);
        QVERIFY(moved(item(1)->rect, {100, 320, 200, 200}) < 3);
        // einmal antippen, dann vergrößern: keine neue Form
        const QRectF first = item(0)->rect;
        u.click(first.center());
        QVERIFY(u.c()->hasSelection() && !u.editor() && u.c()->selection().first() == item(0));
        u.shot("form-angetippt");
        u.drag(first.bottomRight(), first.bottomRight() + QPointF(50, 20));
        QCOMPARE(u.items(), 3);
        QVERIFY(moved(item(0)->rect, first.adjusted(0, 0, 50, 20)) < 3);
        // Text hineintippen, daneben klicken beendet nur. Danach sind die Griffe wieder Griffe.
        typeOn("Niere");
        QVERIFY(u.editor());
        u.c()->finishEditing();
        QCOMPARE(item(0)->text, QString("Niere"));
        const QRectF full = item(0)->rect;
        u.drag(full.topLeft(), full.topLeft() - QPointF(30, 20));
        QCOMPARE(u.items(), 3);
        QVERIFY(moved(item(0)->rect, full.adjusted(-30, -20, 0, 0)) < 3);
        // Doppelklick auf den Text ändert ihn, ein einfacher Klick nicht
        const QPointF mid = item(0)->rect.center();
        u.click({450, 700});
        QVERIFY(!u.c()->hasSelection());
        QCOMPARE(u.items(), 3);
        u.click(mid);
        QVERIFY(!u.editor());
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        QTest::mouseDClick(u.c(), Qt::LeftButton, {}, u.at(mid).toPoint());
        QVERIFY(u.editor());
        QCOMPARE(u.editor()->toPlainText(), QString("Niere"));
        QTest::keyClicks(u.editor(), "n");
        u.c()->finishEditing();
        QCOMPARE(item(0)->text, QString("Nieren"));
        QCOMPARE(u.items(), 3);
        // andere Form gewählt: Ein Pfeil darf genau an einem Griff beginnen
        QVERIFY(u.c()->hasSelection());
        u.t()->shape = ShapeKind::Arrow;
        emit u.t()->stateChanged();
        QVERIFY(!u.c()->hasSelection());
        const QRectF r = item(0)->rect;
        u.drag({r.right(), r.center().y()}, {r.right() + 90, r.center().y()});
        QCOMPARE(u.items(), 4);
        QCOMPARE(item(0)->rect, r);
        QCOMPARE(u.last()->shape, ShapeKind::Arrow);
        // Entf löscht die frische Form
        u.t()->shape = ShapeKind::Ellipse;
        emit u.t()->stateChanged();
        u.drag({350, 560}, {450, 620});
        QCOMPARE(u.items(), 5);
        QTest::keyClick(u.c(), Qt::Key_Delete);
        QCOMPARE(u.items(), 4);
    }
    // Stift: zweimal auf den Text tippen, auch leicht zittrig und in einem flachen Kasten
    void penTapsTwiceToWrite()
    {
        for (const Tool t : {Tool::Shape, Tool::Hand, Tool::Select}) {
            Ui u;
            u.note(Template::Blank);
            Item it;
            it.type = ItemType::Shape;
            it.shape = ShapeKind::Rect;
            it.rect = {100, 100, 130, 26};
            u.d()->addItems(0, {withShapeText(std::move(it), "Niere")});
            const QRectF r = u.last()->rect;
            u.t()->setTool(t);
            const QPointF on = r.center() + QPointF(0, 4), px(2 / u.c()->view().scale, 1 / u.c()->view().scale);
            u.draw({on, on + px});
            QVERIFY(u.c()->hasSelection() && !u.editor());
            u.draw({on, on + px});
            QVERIFY2(u.editor(), qPrintable(QString::number(int(t))));
            QCOMPARE(u.last()->rect, r);
            QCOMPARE(u.items(), 1);
            // Tippen im Kasten neben dem Feld beendet die Eingabe und öffnet sie nicht gleich wieder
            u.draw({{r.left() + 2, r.top() + 2}});
            QVERIFY(!u.editor());
            QCOMPARE(u.last()->rect, r);
        }
    }
    // Tabelle mit dem Stift: Ein Tipp führt von der offenen Zelle in die nächste
    void penTapsThroughCells()
    {
        Ui u;
        u.note(Template::Blank);
        QVERIFY(QMetaObject::invokeMethod(u.w->findChild<TablePanel *>(), "chosen", Q_ARG(int, 3), Q_ARG(int, 3)));
        u.t()->setTool(Tool::Hand);
        const auto cell = [&](int i) { return tableCellRect(*u.last(), i).center(); };
        u.draw({cell(4)});
        QVERIFY(u.c()->hasSelection());
        if (!u.editor()) // eingefügt ist die Tabelle meist schon ausgewählt
            u.draw({cell(4)});
        QVERIFY(u.editor());
        QTest::keyClicks(u.editor(), "Mitte");
        u.draw({cell(5)});
        QVERIFY(u.editor());
        QVERIFY(u.editor()->toPlainText().isEmpty());
        QTest::keyClicks(u.editor(), "rechts");
        u.c()->finishEditing();
        QCOMPARE(u.last()->cells.value(4), QString("Mitte"));
        QCOMPARE(u.last()->cells.value(5), QString("rechts"));
    }
    // Fensterwechsel: Getipptes steht sofort in der Datei, das Textfeld bleibt offen
    void leavingTheAppSaves()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(1)));
        const QString p = u.d()->path();
        const auto stored = [&] {
            QFile f(p);
            const auto s = f.open(QIODevice::ReadOnly) ? PdfSource::open(f.readAll()) : nullptr;
            return s && !s->info(0).items.isEmpty() ? s->info(0).items.last()->text : QString();
        };
        const auto leave = [&] { emit qApp->applicationStateChanged(Qt::ApplicationInactive); };
        u.t()->setTool(Tool::Shape);
        u.t()->shape = ShapeKind::Rect;
        u.drag({100, 100}, {260, 200});
        typeOn("Niere");
        QVERIFY(u.editor());
        QTextCursor c = u.editor()->textCursor();
        c.setPosition(2);
        u.editor()->setTextCursor(c);
        leave();
        QVERIFY(u.editor());
        QCOMPARE(u.editor()->textCursor().position(), 2);
        QTRY_COMPARE_WITH_TIMEOUT(stored(), QString("Niere"), 5000);
        leave(); // nichts Neues: nichts passiert
        QTest::keyClicks(u.editor(), "x");
        QCOMPARE(u.editor()->toPlainText(), QString("Nixere"));
        u.c()->finishEditing();
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.last()->text, QString("Nixere"));
        // freies Textfeld und leeres Feld
        u.t()->setTool(Tool::Text);
        u.click({100, 260});
        leave();
        QVERIFY(u.editor());
        QTest::keyClicks(u.editor(), "frei");
        leave();
        QVERIFY(u.editor());
        QTRY_COMPARE_WITH_TIMEOUT(stored(), QString("frei"), 5000);
        QTest::keyClicks(u.editor(), "er");
        u.c()->finishEditing();
        QCOMPARE(u.items(), 2);
        QCOMPARE(u.last()->text, QString("freier"));
        // Text ganz gelöscht: Das Feld verschwindet, die Form daneben bleibt
        u.click(u.last()->bounds.center());
        QVERIFY(u.editor() && u.editor()->toPlainText() == "freier");
        u.editor()->selectAll();
        QTest::keyClick(u.editor(), Qt::Key_Delete);
        leave();
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.last()->type, ItemType::Shape);
    }
    // Form ziehen und lostippen: Die Buchstaben gehen hinein und sind keine Kürzel
    void typeIntoNewShape()
    {
        Ui u;
        u.note(Template::Blank);
        u.w->activateWindow();
        const auto keys = [&](const QString &s) {
            for (QChar ch : s) {
                QWidget *w = QApplication::focusWidget();
                QVERIFY(w);
                QTest::keyClick(w, ch.toLatin1());
            }
        };
        u.t()->setTool(Tool::Shape);
        u.t()->shape = ShapeKind::Rect;
        u.drag({100, 100}, {260, 170});
        QCOMPARE(u.items(), 1);
        QVERIFY(!u.editor());
        const QRectF r = u.last()->rect;
        keys("Pel 1");
        QVERIFY(u.editor());
        QCOMPARE(u.editor()->toPlainText(), QString("Pel 1"));
        QCOMPARE(u.t()->tool(), Tool::Shape);
        const double normal = u.editor()->font().pixelSize();
        u.shot("lostippen");
        keys(" und dann noch sehr viel mehr Text, der bei voller Schrift nie in den kleinen Kasten passt, also wird er kleiner");
        QVERIFY(u.editor()->font().pixelSize() < normal);
        u.shot("lostippen-voll");
        u.c()->finishEditing();
        QCOMPARE(u.items(), 1);
        QVERIFY(u.last()->text.startsWith("Pel 1 und"));
        QCOMPARE(u.last()->rect, r);
        QVERIFY(r.adjusted(-2, -2, 2, 2).contains(u.last()->bounds));
        u.shot("lostippen-fertig");
        // Größer ziehen: Die Schrift wächst mit, aber nicht über die eingestellte Größe
        const double small = shapeFontSize(*u.last()), wish = u.last()->fontSize;
        QVERIFY(small < wish);
        const ItemPtr big = withRect(*u.last(), r.adjusted(0, 0, 200, 200));
        QCOMPARE(shapeFontSize(*big), wish);
        QVERIFY(shapeFontSize(*withRect(*u.last(), r.adjusted(0, 0, 30, 20))) > small);
        // Nächste Form: Nach Berührung, Rückgängig oder Esc sind Buchstaben wieder Kürzel
        u.drag({100, 300}, {260, 370});
        QCOMPARE(u.items(), 2);
        u.d()->undo();
        keys("p");
        QVERIFY(!u.editor());
        QCOMPARE(u.t()->tool(), Tool::Pen);
        u.t()->setTool(Tool::Shape);
        u.drag({100, 300}, {260, 370});
        QTest::keyClick(u.c(), Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(u.items(), 1);
        // Linien nehmen keinen Text
        u.t()->shape = ShapeKind::Line;
        u.drag({100, 500}, {300, 500});
        keys("h");
        QVERIFY(!u.editor());
        QCOMPARE(u.t()->tool(), Tool::Hand);
        // Ausgewählte Form: tippen hängt an, Entf löscht weiterhin
        const QPointF mid = u.d()->page(0).items.first()->rect.center();
        u.click(mid);
        QVERIFY(u.c()->hasSelection());
        keys("X");
        QVERIFY(u.editor());
        QVERIFY(u.editor()->toPlainText().endsWith("kleinerX"));
        u.c()->finishEditing();
        const int n = u.items();
        QTest::keyClick(u.c(), Qt::Key_Delete);
        QCOMPARE(u.items(), n - 1);
        // Freihand gezeichnetes Rechteck, am Ende stillgehalten
        u.t()->setTool(Tool::Pen);
        u.draw(circle({300, 650}, 50, 0.1, 6.35), 0, false, {}, false);
        QTest::qWait(900);
        u.penEvent(QEvent::TabletRelease, u.at({350, 653}), 0);
        QCOMPARE(u.last()->shape, ShapeKind::Ellipse);
        keys("Zelle");
        QVERIFY(u.editor());
        u.c()->finishEditing();
        QCOMPARE(u.last()->text, QString("Zelle"));
        // Nach einem gewöhnlichen Strich bleiben es Kürzel
        u.draw({{100, 600}, {160, 640}});
        keys("e");
        QCOMPARE(u.t()->tool(), Tool::Eraser);
    }
    void textAndTable()
    {
        Ui u;
        u.note(Template::Blank);
        u.t()->setTool(Tool::Text);
        u.click({100, 100});
        QVERIFY(u.c()->isEditing());
        auto *ed = u.editor();
        QVERIFY(ed);
        QTest::keyClicks(ed, "Hallo Vorlesung pel");
        QCOMPARE(u.t()->tool(), Tool::Text); // Buchstaben sind keine Kürzel
        u.c()->finishEditing();
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.last()->text, QString("Hallo Vorlesung pel"));
        // erneut antippen bearbeitet
        u.t()->setTool(Tool::Text);
        u.click(u.last()->bounds.center());
        ed = u.editor();
        QVERIFY(ed);
        QTest::keyClick(ed, Qt::Key_End);
        QTest::keyClicks(ed, "!");
        u.shot("texteingabe");
        u.c()->finishEditing();
        QCOMPARE(u.items(), 1);
        QVERIFY(u.last()->text.contains("!"));
        // Tabelle einfügen, Zellen füllen
        QVERIFY(QMetaObject::invokeMethod(u.w->findChild<TablePanel *>(), "chosen", Q_ARG(int, 3), Q_ARG(int, 4)));
        QCOMPARE(u.items(), 2);
        QCOMPARE(u.last()->type, ItemType::Table);
        QTest::qWait(50);
        const QRectF cell = tableCellRect(*u.last(), 0);
        u.t()->setTool(Tool::Text);
        u.click(cell.center());
        ed = u.editor();
        QVERIFY(ed);
        QTest::keyClicks(ed, "Organ");
        QTest::keyClick(ed, Qt::Key_Tab);
        ed = u.editor();
        QVERIFY(ed);
        QTest::keyClicks(ed, "Funktion");
        u.c()->finishEditing();
        QCOMPARE(u.last()->cells[0], QString("Organ"));
        QCOMPARE(u.last()->cells[1], QString("Funktion"));
        u.shot("tabelle");
    }
    void quickWheel()
    {
        Ui u;
        u.note();
        QuickWheel *q = u.w->wheel();
        u.draw({{300, 300}, {400, 300}});
        waitPenIdle();
        const QPoint before = q->geometry().center();
        QVERIFY(!q->expanded());
        QTest::mouseClick(q, Qt::LeftButton, {}, q->centerPos().toPoint());
        QVERIFY(q->expanded());
        u.shot("schnellkreis");
        const int item = u.items();
        QSignalSpy spy(q, &QuickWheel::triggered);
        QTest::mouseClick(q, Qt::LeftButton, {}, q->actionPos(0).toPoint());
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy[0][0].toString(), QString("undo"));
        QCOMPARE(u.items(), item - 1);
        QTest::mouseClick(q, Qt::LeftButton, {}, q->penPos(2).toPoint());
        QCOMPARE(u.t()->penIndex(), 2);
        QCOMPARE(u.t()->tool(), Tool::Pen);
        // ziehen
        const QPoint m = q->centerPos().toPoint();
        QTest::mousePress(q, Qt::LeftButton, {}, m);
        const QPoint start = q->mapToParent(m);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(q, q->mapFromParent(start + QPoint(-12 * i, -8 * i)));
        QTest::mouseRelease(q, Qt::LeftButton, {}, q->mapFromParent(start + QPoint(-120, -80)));
        QVERIFY(q->expanded());
        Q_UNUSED(before);
        QVERIFY2((q->mapToParent(q->centerPos().toPoint()) - start - QPoint(-120, -80)).manhattanLength() < 6, "nicht mitgezogen");
        QTest::mouseClick(q, Qt::LeftButton, {}, q->centerPos().toPoint());
        QVERIFY(!q->expanded());
        // Fenster verkleinern: bleibt sichtbar
        u.w->resize(700, 500);
        QTest::qWait(50);
        QVERIFY(q->parentWidget()->rect().contains(q->geometry()));
    }
    void widenPdfForNotes()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(3)));
        QCOMPARE(u.d()->pageCount(), 3);
        const double z0 = u.c()->zoomPercent();
        const QSizeF s0 = u.d()->page(0).size;
        auto *ex = u.w->findChild<ExtendPanel *>();
        Template t;
        t.kind = Template::Lined;
        emit ex->apply(0, 0.6, t, ExtendPanel::AllPages);
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(u.d()->page(i).size, s0); // Skript selbst bleibt gleich groß
            QVERIFY(std::abs(u.d()->page(i).rect().width() - 1.6 * s0.width()) < 0.1);
        }
        QVERIFY(u.c()->zoomPercent() < z0);
        // im neuen Bereich schreiben
        u.draw({{s0.width() + 40, 100}, {s0.width() + 200, 110}});
        QCOMPARE(u.items(), 1);
        u.draw({{60, 100}, {240, 100}});
        u.shot("notizplatz");
        QVERIFY(u.d()->saveNow());
        const auto r = PdfSource::open(writePdf(u.d()->state(), {}));
        QVERIFY(std::abs(r->info(0).ext.r - 0.6 * s0.width()) < 0.1);
        // Original wurde gesichert
        QCOMPARE(QDir(QFileInfo(u.d()->path()).path() + "/Originale").entryList({"*.pdf"}).size(), 1);
        emit ex->removeAll(ExtendPanel::AllPages);
        QVERIFY(!u.d()->page(0).ext.any());
    }
    void pageCommands()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(2)));
        u.w->trigger("addpage");
        QCOMPARE(u.d()->pageCount(), 3);
        QVERIFY(u.d()->page(1).blank);
        QCOMPARE(u.c()->currentPage(), 1);
        // Knopf "+ Seite" am Ende der Seiten
        emit u.c()->addPageRequested();
        QCOMPARE(u.d()->pageCount(), 4);
        QVERIFY(u.d()->page(3).blank);
        QCOMPARE(u.c()->currentPage(), 3);
        u.d()->movePages({3}, 0);
        QVERIFY(u.d()->page(0).blank);
        u.d()->removePages({0, 2});
        QCOMPARE(u.d()->pageCount(), 2);
        u.w->trigger("undo");
        QCOMPARE(u.d()->pageCount(), 4);
        u.shot("seiten");
    }
    void searchAndTextMark()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(3)));
        u.w->trigger("search");
        auto *side = u.w->findChild<Sidebar *>();
        QLineEdit *ed = nullptr;
        for (QLineEdit *e : side->findChildren<QLineEdit *>())
            ed = e;
        QVERIFY(ed);
        QTest::keyClicks(ed, "mitoch");
        auto *res = side->findChild<QListWidget *>();
        QTRY_COMPARE(res->count(), 3);
        QTest::keyClick(ed, Qt::Key_Return);
        QTRY_COMPARE(u.c()->currentPage(), 1);
        u.shot("suche");
        u.c()->goToPage(0);
        u.t()->setTool(Tool::TextMark);
        // "Vorlesung Seite 1" überstreichen (y von oben: 720-600=120)
        u.draw({{52, 114}, {230, 114}});
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.last()->type, ItemType::TextMark);
        u.shot("textmarkierung");
    }
    void snipToOtherDocument()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(1)));
        u.t()->setTool(Tool::Snip);
        u.draw({{35, 15}, {260, 170}});
        u.note();
        QCOMPARE(u.w->documentCount(), 2);
        u.c()->paste();
        QCOMPARE(u.items(), 1);
        QCOMPARE(u.last()->type, ItemType::PdfClip);
        u.shot("ausschnitt");
    }
    void imageInsertAndFlatten()
    {
        Ui u;
        u.note(Template::Blank);
        QImage img(300, 200, QImage::Format_RGB32);
        img.fill(QColor(240, 170, 60));
        QByteArray png;
        QBuffer b(&png);
        b.open(QIODevice::WriteOnly);
        img.save(&b, "PNG");
        QVERIFY(u.c()->insertImage(png));
        QCOMPARE(u.items(), 1);
        QVERIFY(u.c()->hasSelection());
        const QRectF r = u.last()->rect;
        QVERIFY(std::abs(r.width() / r.height() - 1.5) < 0.02);
        // Ecke ziehen: Seitenverhältnis bleibt
        u.draw({r.bottomRight(), r.bottomRight() + QPointF(-60, -40)});
        QVERIFY(std::abs(u.last()->rect.width() / u.last()->rect.height() - 1.5) < 0.03);
        QVERIFY(u.last()->rect.width() < r.width() - 30);
        u.t()->setTool(Tool::Pen);
        u.draw({r.center(), r.center() + QPointF(60, 0)});
        QCOMPARE(u.items(), 2);
        QString err;
        QVERIFY2(u.d()->flatten({0}, &err), qPrintable(err));
        QCOMPARE(u.items(), 0);
        u.w->trigger("undo");
        QCOMPARE(u.items(), 2);
    }
    void severalTabs()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(2), "eins.pdf"));
        u.c()->goToPage(1);
        QVERIFY(u.open(foreignPdf(2), "zwei.pdf"));
        QCOMPARE(u.c()->currentPage(), 0);
        QCOMPARE(u.d()->title(), QString("zwei"));
        u.w->openPath(u.dir.path() + "/eins.pdf"); // schon offen -> nur wechseln
        QCOMPARE(u.w->documentCount(), 2);
        QCOMPARE(u.d()->title(), QString("eins"));
        QCOMPARE(u.c()->currentPage(), 1);
        u.w->showStart();
        u.shot("start");
    }
};
UI_TEST_MAIN(TestUi)
#include "test_ui.moc"
