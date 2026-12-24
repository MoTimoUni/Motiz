// Schrift in Formen, Textfeldern und Tabellen gestalten, Hilfslinien, Seitenbreite, Folien pro Blatt.
#include "uihelpers.h"
#include "pdf/Handout.h"
#include "ui/Keyboard.h"

class TestUiText : public QObject {
    Q_OBJECT
    static void tap(Ui &u, const char *name)
    {
        QWidget *b = u.find(name);
        QVERIFY2(b && b->isVisible() && b->isEnabled(), name);
        QTest::mouseClick(b, Qt::LeftButton);
    }
    static void typeKeys(Ui &u, const QString &t)
    {
        for (const QChar c : t)
            QTest::keyClick(u.editor() ? static_cast<QWidget *>(u.editor()) : u.c(), c.toLatin1());
    }
    // Passt der Text wirklich in die Form?
    static bool fits(const Item &it)
    {
        const QRectF r = shapeTextRect(it).adjusted(-0.6, -0.6, 0.6, 0.6);
        const QTransform back = it.boxTransform().inverted();
        return r.contains(back.map(it.ops.last().path).boundingRect());
    }
    static QByteArray grey(int w, int h)
    {
        QImage i(w, h, QImage::Format_RGB32);
        i.fill(QColor(90, 130, 170));
        QByteArray d;
        QBuffer b(&d);
        b.open(QIODevice::WriteOnly);
        i.save(&b, "PNG");
        return d;
    }
    static ItemPtr box(Ui &u, QPointF a, QPointF b)
    {
        u.t()->setTool(Tool::Shape);
        u.t()->shape = ShapeKind::Rect;
        u.drag(a, b);
        return u.last();
    }
private slots:
    void biggerWhileTyping()
    {
        Ui u;
        u.note(Template::Blank);
        const QRectF r = box(u, {120, 200}, {300, 250})->rect;
        typeKeys(u, "Zellkern und Plasma");
        QVERIFY(u.editor());
        QVERIFY(u.find("sel-textbigger")->isVisible() && u.find("sel-done")->isVisible() && !u.find("sel-trash")->isVisible());
        u.shot("schrift-tippen");
        const double before = u.editor()->font().pixelSize();
        QTextCursor c = u.editor()->textCursor();
        c.setPosition(4);
        u.editor()->setTextCursor(c);
        for (int i = 0; i < 5; ++i)
            tap(u, "sel-textbigger");
        QVERIFY2(u.editor() && u.editor()->hasFocus(), "Das Textfeld bleibt offen");
        QVERIFY(u.editor()->font().pixelSize() > before * 1.4);
        QCOMPARE(u.editor()->textCursor().position(), 4);
        QCOMPARE(u.last()->fontSize, 24.0);
        QVERIFY2(shapeFontSize(*u.last()) > 23.9, qPrintable(QString::number(shapeFontSize(*u.last()))));
        QVERIFY(u.last()->rect.width() > r.width() || u.last()->rect.height() > r.height());
        u.shot("schrift-tippen-gross");
        typeKeys(u, "X");
        tap(u, "sel-bold");
        QVERIFY(u.last()->bold && u.editor()->font().bold());
        tap(u, "sel-done");
        QVERIFY(!u.editor());
        QCOMPARE(u.last()->text, QString("ZellXkern und Plasma"));
        QVERIFY(fits(*u.last()));
        QCOMPARE(u.items(), 1);
        // Die Leiste bietet nun wieder alles, die Schrift weiterhin
        QVERIFY(u.find("sel-trash")->isVisible() && u.find("sel-textsmaller")->isVisible() && !u.find("sel-done")->isVisible());
        u.shot("schrift-fertig");
        // Alles gelöscht und dann die Größe geändert: Die leere Form bleibt, wie sie ist
        const QRectF kept = u.last()->rect;
        u.c()->editSelected();
        u.editor()->clear();
        tap(u, "sel-textbigger");
        u.c()->finishEditing();
        QCOMPARE(u.last()->text, QString());
        QCOMPARE(u.last()->rect, kept);
        u.w->trigger("undo");
        QVERIFY(!u.last()->text.isEmpty());
        u.t()->textSize = 14;
        // Das nächste Rechteck beginnt mit der üblichen Größe, denn geändert wurde nur dieses
        box(u, {120, 500}, {300, 560});
        typeKeys(u, "Neu");
        QCOMPARE(qRound(u.c()->textStyle().fontSize), 14);
        u.c()->finishEditing();
    }
    void shapeGrowsAndShrinksBack()
    {
        Ui u;
        u.note(Template::Blank);
        const ItemPtr b = box(u, {120, 200}, {300, 250});
        typeKeys(u, "Mitochondrium");
        u.c()->finishEditing();
        const QRectF r = u.last()->rect;
        QCOMPARE(r, b->rect);
        u.c()->setTextSize(60);
        const QRectF big = u.last()->rect;
        QVERIFY(big.width() > r.width() * 1.5 && fits(*u.last()));
        QVERIFY(std::abs(big.top() - r.top()) < 0.01);
        QVERIFY(shapeFontSize(*u.last()) > 59.9);
        u.shot("schrift-60");
        u.c()->setTextSize(14);
        QCOMPARE(u.last()->rect, r);
        // Viel zu groß: Blattbreite ist die Grenze, nichts ragt hinaus, mehrfaches Drücken ändert nichts mehr
        u.c()->setTextSize(96);
        for (int i = 0; i < 4; ++i)
            u.c()->stepTextSize(1);
        QVERIFY2(u.d()->page(0).rect().contains(u.last()->bounds), qPrintable(QString::number(u.last()->bounds.right())));
        QVERIFY(fits(*u.last()));
        const QRectF most = u.last()->rect;
        u.c()->stepTextSize(1);
        QVERIFY(std::abs(u.last()->rect.height() - most.height()) < 1);
        // Größe wie angezeigt: Beim Verkleinern wird es sofort kleiner
        const double shown = u.c()->textStyle().fontSize;
        u.c()->stepTextSize(-1);
        QVERIFY(u.c()->textStyle().fontSize < shown - 0.2);
        for (int i = 0; i < 40; ++i)
            u.c()->stepTextSize(-1);
        QVERIFY(u.c()->textStyle().fontSize >= 4);
    }
    void severalAtOnce()
    {
        Ui u;
        u.note(Template::Blank);
        const ItemPtr full = withShapeText(*makeShape(ShapeKind::Rect, {100, 150, 90, 40}, Qt::black), "Endoplasmatisches Retikulum und Golgi-Apparat");
        const ItemPtr text = makeText("frei", {300, 150, 120, 20}, 20), line = makeStroke(PenKind::Ballpoint, {100, 300}, Qt::black, 1.5);
        u.d()->addItems(0, {full, text, line});
        u.t()->setTool(Tool::Select);
        u.c()->select(0, {full, text, line});
        const double was = shapeFontSize(*full);
        u.c()->stepTextSize(1);
        const ItemList l = u.d()->page(0).items;
        QVERIFY(l[0] != full && l[1] != text && l[2] == line);
        QVERIFY(std::abs(shapeFontSize(*l[0]) - nextTextSize(was, 1)) < 0.1);
        QCOMPARE(l[1]->fontSize, 22.0);
        QCOMPARE(u.c()->selection().size(), 3);
        u.w->trigger("undo");
        QCOMPARE(u.d()->page(0).items[0], full);
        QCOMPARE(u.d()->page(0).items[1], text);
    }
    void barFitsNarrowWindow()
    {
        for (int w : {560, 720, 1280}) {
            Ui u({w, 800});
            u.note(Template::Blank);
            if (w == 560) { // im kleinsten Fenster ohne Seitenleiste
                tap(u, "btn-sidebar");
                QTRY_VERIFY(u.c()->width() > 500);
            }
            emit u.w->findChild<TablePanel *>()->chosen(2, 2);
            const QWidget *bar = u.find("sel-font")->parentWidget();
            QVERIFY(bar->isVisible() && u.find("sel-font")->isVisible() && u.find("sel-trash")->isVisible());
            QVERIFY2(bar->parentWidget()->rect().contains(bar->geometry()), qPrintable(QStringLiteral("%1: %2 von %3 breit").arg(w).arg(bar->width()).arg(bar->parentWidget()->width())));
            QCOMPARE(u.find("sel-textbigger")->isVisible(), w == 1280);
            const int n = u.items();
            if (!u.find("sel-duplicate")->isVisible()) { // steht dann unter „Mehr“
                QTest::mouseClick(u.find("sel-more"), Qt::LeftButton);
                auto *m = qobject_cast<Menu *>(PopupPanel::current());
                QVERIFY(m && m->row("Doppeln") && m->row("Kopieren"));
                QTest::mouseClick(m->row("Doppeln"), Qt::LeftButton);
                QCOMPARE(u.items(), n + 1);
            }
            u.shot(QStringLiteral("leiste-%1").arg(w));
        }
    }
    void fullShapeGetsBigger()
    {
        // Voller Kasten: Bisher bewegte der Regler nichts mehr
        for (ShapeKind k : {ShapeKind::Rect, ShapeKind::Ellipse, ShapeKind::Diamond, ShapeKind::Triangle, ShapeKind::Star, ShapeKind::Bubble}) {
            for (double angle : {0.0, 30.0}) {
                Item it = *makeShape(k, {100, 200, 140, 60}, Qt::black, QColor(0, 0, 0, 0), angle);
                const ItemPtr full = withShapeText(it, "Die Photosynthese findet in den Chloroplasten statt und braucht Licht");
                const double was = shapeFontSize(*full), want = nextTextSize(was, 1);
                QVERIFY(was < 14 && want > was);
                const ItemPtr n = withTextSize(*full, want, 560);
                QVERIFY2(shapeFontSize(*n) > want - 0.1, qPrintable(QStringLiteral("%1: %2 statt %3").arg(shapeKindName(k)).arg(shapeFontSize(*n)).arg(want)));
                QVERIFY(fits(*n));
                // Oberkante bleibt stehen, auch gedreht
                const QPointF a = full->boxTransform().map(QPointF(full->rect.center().x(), full->rect.top())), b = n->boxTransform().map(QPointF(n->rect.center().x(), n->rect.top()));
                QVERIFY(QLineF(a, b).length() < 0.01);
            }
        }
        QCOMPARE(nextTextSize(14, 1), 16.0);
        QCOMPARE(nextTextSize(14, -1), 12.0);
        QCOMPARE(nextTextSize(13.2, 1), 14.0);
        QCOMPARE(nextTextSize(96, 1), 96.0);
        QCOMPARE(nextTextSize(5, -1), 5.0);
    }
    void looksSurviveSaving()
    {
        Ui u;
        u.note(Template::Blank);
        box(u, {100, 150}, {340, 260});
        typeKeys(u, "links oben in Rot");
        u.c()->finishEditing();
        tap(u, "sel-font");
        QTest::qWait(250);
        auto *align = u.w->findChild<Segments *>("font-align"), *top = u.w->findChild<Segments *>("font-top");
        QVERIFY(align && align->isVisible() && top && top->isVisible());
        QCOMPARE(align->value(), 1); // in Formen mittig
        const QWidget *panel = PopupPanel::current();
        QVERIFY2(!QRect(panel->mapTo(u.w.get(), QPoint()), panel->size()).intersects(QRect(u.c()->mapTo(u.w.get(), u.c()->selectionRect().topLeft()), u.c()->selectionRect().size())),
                 "Das Feld verdeckt die Form nicht, die man ändert");
        const QWidget *bar = u.find("sel-font")->parentWidget();
        QVERIFY(!QRect(panel->mapTo(u.w.get(), QPoint()), panel->size()).intersects(QRect(bar->mapTo(u.w.get(), QPoint()), bar->size()).adjusted(0, 0, 0, -8)));
        QTest::mouseClick(align, Qt::LeftButton, {}, align->segment(0).center());
        QTest::mouseClick(top, Qt::LeftButton, {}, top->segment(1).center());
        emit u.w->findChild<ColorGrid *>("font-color")->picked(QColor(200, 20, 30));
        u.c()->styleText([](Item &i) { i.italic = true; });
        u.shot("schrift-feld");
        const Item a = *u.last();
        QVERIFY(a.align == TextAlign::Left && a.textTop && a.textColor == QColor(200, 20, 30) && a.color != a.textColor);
        const QRectF ink = a.ops.last().path.boundingRect(), room = shapeTextRect(a);
        QVERIFY(ink.left() < room.left() + 3 && ink.top() < room.top() + 8);
        QCOMPARE(a.ops.last().color, QColor(200, 20, 30));
        PopupPanel::closeCurrent();
        // Rechtsbündiges Textfeld
        Item t = *makeText("rechts", {100, 400, 200, 20});
        t.align = TextAlign::Right;
        const ItemPtr tp = finalize(t);
        QVERIFY(tp->ops.last().path.boundingRect().right() > 294);
        u.d()->addItems(0, {tp});
        const auto back = PdfSource::open(writePdf(u.d()->state(), {}));
        QVERIFY(back);
        const DocState st = PdfSource::stateFor(back);
        const Item b = *st.pages[0]->items[0];
        QVERIFY(b.align == a.align && b.textTop && b.textColor == a.textColor && b.italic && b.color == a.color);
        QVERIFY(st.pages[0]->items[1]->align == TextAlign::Right);
        QVERIFY(imageDiff(paintPage(u.d()->page(0), 1.5), paintPage(*st.pages[0], 1.5)) < 0.4);
        // Beim Ändern sieht das Textfeld genauso aus
        u.t()->setTool(Tool::Select);
        u.click(a.rect.center());
        u.c()->editSelected();
        QVERIFY(u.editor());
        QCOMPARE(u.editor()->document()->defaultTextOption().alignment(), Qt::Alignment(Qt::AlignLeft));
        QVERIFY(u.editor()->geometry().top() < u.at(a.rect.topLeft()).y() + 12);
        u.shot("schrift-feld-tippen");
        u.c()->finishEditing();
        QCOMPARE(u.d()->page(0).items[0]->text, a.text);
    }
    void newTextKeepsTheChoice()
    {
        Ui u;
        u.note(Template::Blank);
        u.t()->setTool(Tool::Text);
        u.click({100, 100});
        typeKeys(u, "Titel");
        for (int i = 0; i < 4; ++i)
            tap(u, "sel-textbigger");
        tap(u, "sel-bold");
        u.shot("schrift-neu");
        QVERIFY(u.editor() && u.editor()->hasFocus());
        QCOMPARE(u.items(), 0);
        u.c()->finishEditing();
        QCOMPARE(u.last()->fontSize, 22.0);
        QVERIFY(u.last()->bold);
        // Weiter geht es in der gewählten Schrift
        u.click({100, 300});
        QVERIFY(u.editor());
        QCOMPARE(u.c()->textStyle().fontSize, 22.0);
        typeKeys(u, "zwei");
        u.c()->finishEditing();
        QCOMPARE(u.items(), 2);
        QVERIFY(u.last()->bold);
        // Vorhandenes Textfeld öffnen, nur die Schrift ändern, Text bleibt
        u.click(u.d()->page(0).items[0]->bounds.center());
        QVERIFY(u.editor());
        QCOMPARE(u.editor()->toPlainText(), QString("Titel"));
        QVERIFY(u.editor());
        tap(u, "sel-textsmaller");
        QTest::keyClick(u.editor(), Qt::Key_B, Qt::ControlModifier);
        u.c()->finishEditing();
        QCOMPARE(u.items(), 2);
        QCOMPARE(u.d()->page(0).items[0]->fontSize, 20.0);
        QVERIFY(!u.d()->page(0).items[0]->bold);
        QCOMPARE(u.d()->page(0).items[0]->text, QString("Titel"));
        u.w->trigger("undo");
        QCOMPARE(u.d()->page(0).items[0]->fontSize, 22.0);
        // Der Speichervorgang beim Wechsel in ein anderes Programm nimmt auch reine Schriftänderungen mit
        u.t()->setTool(Tool::Text);
        u.click(u.d()->page(0).items[0]->bounds.center());
        QVERIFY(u.editor());
        QCOMPARE(u.editor()->toPlainText(), QString("Titel"));
        tap(u, "sel-textsmaller");
        QCOMPARE(u.c()->textStyle().fontSize, 20.0);
        u.c()->storeEditing();
        QCOMPARE(u.d()->page(0).items[0]->fontSize, 20.0);
        u.c()->finishEditing();
    }
    void sliderIsOneStep()
    {
        Ui u;
        u.note(Template::Blank);
        box(u, {120, 300}, {300, 350});
        typeKeys(u, "Regler");
        u.c()->finishEditing();
        const QRectF r = u.last()->rect;
        tap(u, "sel-font");
        QTest::qWait(250);
        auto *s = u.w->findChild<ValueSlider *>("font-size");
        QVERIFY(s && s->isVisible());
        QCOMPARE(qRound(s->value()), 14);
        const QPoint a = s->knob().toPoint();
        QTest::mousePress(s, Qt::LeftButton, {}, a);
        for (int x = a.x(); x <= s->width() - 10; x += 12)
            QTest::mouseMove(s, {x, a.y()});
        QVERIFY(u.last()->rect.width() > r.width());
        QTest::mouseMove(s, a + QPoint(4, 0));
        QTest::mouseRelease(s, Qt::LeftButton, {}, a + QPoint(4, 0));
        QCOMPARE(u.last()->rect, r); // hin und zurück: der Kasten ist wieder wie vorher
        QVERIFY(u.last()->fontSize > 14 && u.last()->fontSize < 20);
        u.w->trigger("undo");
        QCOMPARE(u.last()->fontSize, 14.0);
    }
    void tableRowsGrow()
    {
        Ui u;
        u.note(Template::Blank);
        emit u.w->findChild<TablePanel *>()->chosen(3, 3);
        const QRectF r = u.last()->rect;
        const auto rowHigh = [&](int row) { return u.last()->rows[row] * u.last()->rect.height(); };
        const double h1 = rowHigh(1), h2 = rowHigh(2);
        u.t()->setTool(Tool::Text);
        u.click(tableCellRect(*u.last(), 3).center());
        QVERIFY(u.editor());
        QVERIFY(u.find("sel-textbigger")->isVisible());
        typeKeys(u, "Die Zellmembran trennt das Innere der Zelle von ihrer Umgebung");
        QVERIFY2(u.editor()->height() > tableCellRect(*u.last(), 3).height() * u.c()->view().scale * 1.4, "Das Feld wächst beim Tippen mit");
        QVERIFY(!u.find("sel-done")->parentWidget()->geometry().translated(-u.c()->pos()).intersects(u.c()->editorRect()));
        u.shot("tabelle-tippen");
        QTest::keyClick(u.editor(), Qt::Key_Tab);
        QVERIFY(u.editor());
        QVERIFY(rowHigh(1) > h1 * 1.5);
        QVERIFY(std::abs(rowHigh(2) - h2) < 0.01);
        QCOMPARE(u.last()->rect.topLeft(), r.topLeft());
        // Größere Schrift gilt für die ganze Tabelle, die Eingabe geht weiter
        const double before = rowHigh(1);
        tap(u, "sel-textbigger");
        tap(u, "sel-textbigger");
        QVERIFY(u.editor() && u.editor()->hasFocus());
        QCOMPARE(u.last()->fontSize, 14.0);
        QVERIFY(rowHigh(1) > before);
        typeKeys(u, "ok");
        u.c()->finishEditing();
        QCOMPARE(u.last()->cells[4], QString("ok"));
        // Text und Linien überdecken sich nicht
        const Item t = *u.last();
        const double high = textHeight(t.cells[3], t.family, t.fontSize, false, false, tableCellRect(t, 3).width() - 6);
        QVERIFY(high <= tableCellRect(t, 3).height() + 0.01);
        u.shot("tabelle-gewachsen");
        // Zusammenschieben hält beim Text an
        u.t()->setTool(Tool::Select);
        u.click(t.rect.center());
        QVERIFY(u.c()->hasSelection());
        const QPointF low(t.rect.center().x(), t.rect.bottom());
        u.drag(low, low - QPointF(0, t.rect.height() * 0.8));
        QVERIFY(textHeight(t.cells[3], t.family, t.fontSize, false, false, tableCellRect(*u.last(), 3).width() - 6) <= tableCellRect(*u.last(), 3).height() + 0.01);
        QVERIFY(u.last()->rect.height() < t.rect.height());
        const auto back = PdfSource::open(writePdf(u.d()->state(), {}));
        QVERIFY(back);
        QVERIFY(imageDiff(paintPage(u.d()->page(0), 1.5), paintPage(*PdfSource::stateFor(back).pages[0], 1.5)) < 0.4);
    }
    void guides()
    {
        Ui u;
        u.note(Template::Blank);
        const ItemPtr a = box(u, {100, 150}, {220, 210});
        box(u, {300, 400}, {380, 440});
        u.t()->setTool(Tool::Select);
        int shots = 0;
        const auto grab = [&](QPointF by, Qt::KeyboardModifiers mods = {}) {
            const QPointF from = u.last()->rect.center();
            const QPoint p = u.at(from).toPoint(), q = u.at(from + by).toPoint();
            QTest::mousePress(u.c(), Qt::LeftButton, mods, p);
            for (int i = 1; i <= 8; ++i) {
                QMouseEvent e(QEvent::MouseMove, QPointF(p + (q - p) * i / 8), u.c()->mapToGlobal(QPointF(p + (q - p) * i / 8)), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(u.c(), &e);
            }
            u.shot(QStringLiteral("hilfslinie-%1").arg(++shots));
            QTest::mouseRelease(u.c(), Qt::LeftButton, mods, q);
        };
        u.click(u.last()->rect.center());
        // Fast auf gleicher Höhe: Die Oberkanten liegen danach genau gleich
        const double off = a->rect.top() - u.last()->rect.top();
        grab({30, off + 2.5});
        QVERIFY2(std::abs(u.last()->rect.top() - a->rect.top()) < 0.01, qPrintable(QString::number(u.last()->rect.top() - a->rect.top())));
        // Mitte der Seite
        const double mid = u.d()->page(0).rect().center().x();
        grab({mid - u.last()->rect.center().x() - 2, 100});
        QVERIFY(std::abs(u.last()->rect.center().x() - mid) < 0.01);
        // Mit Alt frei, abgeschaltet auch
        u.w->trigger("undo");
        u.click(u.last()->rect.center());
        const QPointF was = u.last()->rect.center();
        grab({mid - was.x() - 2, 90}, Qt::AltModifier);
        QVERIFY(std::abs(u.last()->rect.center().x() - mid) > 0.5);
        u.t()->snap = false;
        u.t()->changed();
        u.w->trigger("undo");
        u.click(u.last()->rect.center());
        grab({mid - was.x() - 2, 90});
        QVERIFY(std::abs(u.last()->rect.center().x() - mid) > 0.5);
        u.t()->snap = true;
        // Größe ziehen: gleiche rechte Kante wie der andere Kasten
        u.d()->setItems(0, {a, makeShape(ShapeKind::Rect, {100, 400, 80, 40}, Qt::black)}, u.d()->page(0).rect());
        u.click(QPointF(140, 420));
        QCOMPARE(u.c()->selection().size(), 1);
        u.drag({180, 420}, {a->rect.right() + 2, 421});
        QVERIFY2(std::abs(u.last()->rect.right() - a->rect.right()) < 0.01, qPrintable(QString::number(u.last()->rect.right() - a->rect.right())));
        // Handschrift rastet nicht ein
        u.d()->addItems(0, {makeStroke(PenKind::Ballpoint, {250, 600}, Qt::black, 1.5)});
        const ItemPtr s = u.last();
        u.c()->select(0, {s});
        const QPointF c = s->bounds.center();
        u.drag(c, c + QPointF(mid - c.x() - 2, 0));
        QVERIFY(std::abs(u.last()->bounds.center().x() - mid) > 0.8);
    }
    void pageWidth()
    {
        Ui u;
        u.note(Template::Blank);
        QVERIFY(u.c()->insertImage(grey(300, 150)));
        QVERIFY(u.find("sel-wide")->isVisible() && !u.find("sel-textbigger")->isVisible());
        const double ratio = u.last()->rect.width() / u.last()->rect.height(), top = u.last()->rect.top();
        tap(u, "sel-wide");
        const QRectF pr = u.d()->page(0).rect();
        QVERIFY(std::abs(u.last()->rect.width() - (pr.width() - 48)) < 0.1);
        QVERIFY(std::abs(u.last()->rect.width() / u.last()->rect.height() - ratio) < 0.001);
        QVERIFY(std::abs(u.last()->rect.center().x() - pr.center().x()) < 0.1 && std::abs(u.last()->rect.top() - top) < 0.1);
        u.shot("seitenbreite");
        // Hohes Bild: ganz auf die Seite, nicht unten hinaus
        QVERIFY(u.c()->insertImage(grey(100, 600)));
        tap(u, "sel-wide");
        QVERIFY(pr.contains(u.last()->rect));
        QVERIFY(std::abs(u.last()->rect.height() - (pr.height() - 48)) < 0.1);
    }
    void arrowKeysNudge()
    {
        Ui u;
        u.note(Template::Blank);
        const ItemPtr a = box(u, {100, 150}, {220, 210});
        const double pt = 1 / (u.at({1, 0}).x() - u.at({0, 0}).x());
        for (int i = 0; i < 5; ++i)
            QTest::keyClick(u.c(), Qt::Key_Right);
        QVERIFY(std::abs(u.last()->rect.left() - a->rect.left() - 5 * pt) < 0.01);
        QTest::keyClick(u.c(), Qt::Key_Up, Qt::ShiftModifier);
        QVERIFY(std::abs(u.last()->rect.top() - a->rect.top() + 10 * pt) < 0.01);
        // Gedrückt gehalten ist es ein Schritt
        const QRectF r = u.last()->rect;
        QTest::keyPress(u.c(), Qt::Key_Down);
        for (int i = 0; i < 20; ++i) {
            QKeyEvent e(QEvent::KeyPress, Qt::Key_Down, {}, {}, true);
            QApplication::sendEvent(u.c(), &e);
        }
        QTest::keyRelease(u.c(), Qt::Key_Down);
        QVERIFY(u.last()->rect.top() > r.top() + 15 * pt);
        u.w->trigger("undo");
        QVERIFY(std::abs(u.last()->rect.top() - r.top()) < 0.01);
        QCOMPARE(u.items(), 1);
    }
    void keyboardStaysOpen()
    {
        // Am Surface: Finger tippt ins Rechteck, Bildschirmtastatur ist offen, „Größer“ mit dem Finger
        Ui u({1440, 960});
        u.note(Template::Blank);
        Keyboard::setEnabled(true);
        box(u, {120, 260}, {300, 320});
        u.t()->setTool(Tool::Text);
        const QPoint p = u.c()->mapTo(u.w.get(), u.at({210, 290}).toPoint());
        u.touchTap(p);
        QTRY_VERIFY(u.editor());
        QTRY_VERIFY(Keyboard::height() > 0);
        u.editor()->insertPlainText("Osmose"); // eine echte Tastatur klappte die andere weg
        const int high = Keyboard::height();
        QTest::qWait(100);
        QWidget *b = u.find("sel-textbigger");
        QVERIFY(b->isVisible());
        QSignalSpy moved(Keyboard::widget(), SIGNAL(heightChanged(int)));
        const QPoint at = u.mid(b);
        QVERIFY2(at.y() < u.w->height() - high, "Die Leiste liegt nicht unter der Tastatur");
        QVERIFY(!QRect(u.editor()->mapTo(u.w.get(), QPoint()), u.editor()->size()).intersects(QRect(b->mapTo(u.w.get(), QPoint()), b->size())));
        u.shot("schrift-tastatur");
        u.touchTap(at);
        QTest::qWait(60);
        QVERIFY(u.editor() && u.editor()->hasFocus());
        QCOMPARE(u.last()->fontSize, 16.0);
        QCOMPARE(Keyboard::height(), high);
        QCOMPARE(u.mid(b), at); // steht noch unter dem Finger
        qInfo("Tastatur hat sich %d-mal bewegt", int(moved.size()));
        u.touchTap(at);
        QCOMPARE(u.last()->fontSize, 18.0);
        QCOMPARE(u.last()->text, QString("Osmose"));
        u.c()->finishEditing();
    }
    void slidesPerSheet()
    {
        const QSizeF a4(210 * kMm, 297 * kMm);
        for (int n : {2, 3, 4})
            for (QSizeF s : {QSizeF(960, 540), QSizeF(720, 540), QSizeF(595, 842)}) {
                const auto r = handoutSpots(a4, QVector<QSizeF>(n, s), n);
                QCOMPARE(r.size(), n);
                for (int i = 0; i < n; ++i) {
                    QVERIFY(QRectF(QPointF(0, 0), a4).adjusted(30, 30, -30, -30).contains(r[i]));
                    QVERIFY(std::abs(r[i].width() / r[i].height() - s.width() / s.height()) < 0.01);
                    QVERIFY(!i || r[i].top() > r[i - 1].bottom() + 10);
                }
            }
        Ui u;
        u.note(Template::Lined);
        QFile f(u.dir.path() + "/folien.pdf");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(foreignPdf(5));
        f.close();
        u.w->insertPdfPages(f.fileName(), 1);
        QTRY_VERIFY(u.find<PagePicker>(""));
        auto *pick = u.find<PagePicker>("");
        QTest::mouseClick(u.find("pages-all"), Qt::LeftButton);
        auto *seg = u.find<Segments>("pages-sheets");
        QTest::mouseClick(seg, Qt::LeftButton, {}, seg->segment(2).center());
        auto *ok = pick->findChild<TextButton *>("sheet-ok");
        QCOMPARE(ok->text(), QString("Als 2 Blätter einfügen"));
        u.shot("folien-wahl");
        QTest::mouseClick(ok, Qt::LeftButton);
        QTRY_COMPARE(u.d()->pageCount(), 3);
        QCOMPARE(u.c()->currentPage(), 1);
        QCOMPARE(u.items(1), 0); // die Folien gehören fest zum Blatt
        QVERIFY(std::abs(u.d()->page(1).size.width() - a4.width()) < 1 && std::abs(u.d()->page(1).size.height() - a4.height()) < 1);
        u.shot("folien");
        // Text bleibt durchsuchbar, darauf schreiben und speichern geht
        const auto text = u.d()->page(1).src->text(u.d()->page(1).srcPage, 0);
        QVERIFY(text && !text->text.trimmed().isEmpty());
        u.draw({{400, 100}, {520, 120}}, 1);
        QCOMPARE(u.items(1), 1);
        const auto back = PdfSource::open(writePdf(u.d()->state(), {}));
        QVERIFY(back);
        QCOMPARE(back->pageCount(), 3);
        for (int i = 0; i < 3; ++i)
            QVERIFY(imageDiff(paintPage(u.d()->page(i), 1), paintPage(*PdfSource::stateFor(back).pages[i], 1)) < 0.6);
        // Große Skripte bleiben flott
        QVector<int> all;
        const auto big = PdfSource::open(foreignPdf(150));
        for (int i = 0; i < 150; ++i)
            all << i;
        QElapsedTimer t;
        t.start();
        const auto sheets = makeHandout(big, all, 2, u.d()->page(0));
        QVERIFY(sheets);
        QCOMPARE(sheets->pageCount(), 75);
        qInfo("150 Folien auf 75 Blätter: %lld ms", t.elapsed());
    }
};

UI_TEST_MAIN(TestUiText)
#include "test_ui_text.moc"
