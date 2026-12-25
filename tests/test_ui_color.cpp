// Eigene Papierfarbe und Pipette
#include "uihelpers.h"
#include "ui/Eyedropper.h"
#include "ui/Panels.h"

#ifdef NB_PORTAL_TEST
#include <QtDBus>
// Stellt den Dienst des Systems nach, der unter Wayland die Farbe auswählt
class FakePortal : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Screenshot")
public:
    uint code = 0;
    int asked = 0;
public slots:
    QDBusObjectPath PickColor(const QString &, const QVariantMap &o)
    {
        ++asked;
        const QString path = "/org/freedesktop/portal/desktop/request/" + message().service().mid(1).replace('.', '_') + "/" + o.value("handle_token").toString();
        QDBusMessage m = QDBusMessage::createSignal(path, "org.freedesktop.portal.Request", "Response");
        QVariantMap r;
        if (code == 0) {
            QDBusArgument a;
            a.beginStructure();
            a << 0.2 << 0.4 << 0.6;
            a.endStructure();
            r["color"] = QVariant::fromValue(a);
        }
        m << code << r;
        QDBusConnection::sessionBus().send(m); // noch vor dem Rückgabewert
        return QDBusObjectPath(path);
    }
};
#endif

class TestUiColor : public QObject {
    Q_OBJECT
    // Auf jedem Bildschirm liegt eine: die über at, sonst die über der Fenstermitte
    static ColorLoupe *loupe(Ui &u, QPoint at = {})
    {
        if (auto *l = u.w->findChild<ColorLoupe *>())
            return l->isVisible() ? l : nullptr;
        if (at.isNull())
            at = u.w->mapToGlobal(u.w->rect().center());
        for (QWidget *w : QApplication::topLevelWidgets())
            if (auto *l = qobject_cast<ColorLoupe *>(w); l && l->isVisible() && l->geometry().contains(at))
                return l;
        return nullptr;
    }
    static QColor paper(Ui &u) { return u.t()->newPage.tpl.paper; }
    static PagePanel *panel(Ui &u)
    {
        PagePanel *p = u.w->m_pagePanel;
        u.w->showPagePanel(u.find("btn-undo"));
        QTest::qWait(250);
        return p;
    }
    static void press(Ui &u, QWidget *in, const char *name) { u.touchTap(u.mid(in->findChild<QWidget *>(name))); }
    static bool same(const QColor &a, const QColor &b)
    {
        return std::abs(a.red() - b.red()) < 3 && std::abs(a.green() - b.green()) < 3 && std::abs(a.blue() - b.blue()) < 3;
    }

private slots:
    void cleanup() { eyedropper::source = eyedropper::Auto; }

    void paperFromPipette_data()
    {
        QTest::addColumn<int>("source");
        QTest::newRow("Bildschirm") << int(eyedropper::Auto);
        QTest::newRow("Fenster") << int(eyedropper::Inside);
    }
    void paperFromPipette()
    {
        QFETCH(int, source);
        eyedropper::source = eyedropper::Source(source);
        Ui u;
        // Eine auffällige Fläche mitten auf dem Papier
        u.note(Template::Lined);
        QWidget mark(u.w->centralWidget());
        mark.setStyleSheet("background:#3FA66B");
        mark.setGeometry(620, 560, 80, 60);
        mark.show();
        PagePanel *p = panel(u);
        QCOMPARE(paper(u), QColor(Qt::white));
        u.shot("papier-vorher");
        press(u, p, "paper-own");
        QTRY_VERIFY(Sheet::active() && Sheet::active()->isVisible());
        QPointer<Sheet> s = Sheet::active();
        QTest::qWait(250);
        press(u, Sheet::active(), "color-pipette");
        QTRY_VERIFY(loupe(u));
        QVERIFY(!s->isVisible() && !p->isVisible()); // beides aus dem Weg
        ColorLoupe *l = loupe(u);
        u.shot(QStringLiteral("vor-pipette%1").arg(source));
        const QPoint at = l->mapFromGlobal(mark.mapToGlobal(QPoint(40, 30)));
        QVERIFY2(same(l->colorAt(at), QColor("#3FA66B")), qPrintable(l->colorAt(at).name()));
        // Daneben ansetzen, hinziehen, loslassen
        QTest::mousePress(l, Qt::LeftButton, {}, at + QPoint(-90, 10));
        QTest::mouseMove(l, at + QPoint(-20, 5));
        QTest::mouseMove(l, at);
        u.shot(QStringLiteral("pipette%1").arg(source));
        QTest::mouseRelease(l, Qt::LeftButton, {}, at);
        QTRY_VERIFY(!loupe(u));
        QVERIFY(s && s->isVisible() && p->isVisible());
        QCOMPARE(paper(u), QColor(Qt::white)); // erst „Übernehmen“ zählt
        u.shot("farbe-aus-pipette");
        for (auto *b : s->findChildren<TextButton *>())
            if (b->text() == "Übernehmen")
                u.touchTap(u.mid(b));
        QTRY_VERIFY(!Sheet::active());
        QVERIFY(p->isVisible());
        QVERIFY(same(paper(u), QColor("#3FA66B")));
        QTest::qWait(100);
        u.shot("papier-eigen");
        // Die neue Seite bekommt sie, und sie steht auch nach dem Speichern noch da
        for (auto *b : p->findChildren<TextButton *>())
            if (b->isVisible() && b->text() == "Danach")
                u.touchTap(u.mid(b));
        QTRY_COMPARE(u.d()->pageCount(), 2);
        QVERIFY(same(u.d()->page(1).tpl.paper, QColor("#3FA66B")));
        QVERIFY(u.d()->page(1).tpl.line != Template().line);
        QCOMPARE(u.d()->page(0).tpl.paper, QColor(Qt::white));
        const DocState back = PdfSource::stateFor(PdfSource::open(writePdf(u.d()->state(), {})));
        QVERIFY(same(back.pages[1]->tpl.paper, QColor("#3FA66B")));
        // Beim nächsten Mal ist sie noch gewählt
        QVERIFY(same(QColor(QSettings().value("paper/own").toString()), QColor("#3FA66B")));
    }
    void cancelKeepsEverything()
    {
        Ui u;
        u.note();
        PagePanel *p = panel(u);
        press(u, p, "paper-own");
        QTRY_VERIFY(Sheet::active() && Sheet::active()->isVisible());
        QTest::qWait(250);
        for (const bool button : {false, true}) {
            press(u, Sheet::active(), "color-pipette");
            QTRY_VERIFY(loupe(u));
            ColorLoupe *l = loupe(u);
            if (button)
                QTest::mouseClick(l->findChild<QWidget *>("eyedropper-cancel"), Qt::LeftButton);
            else
                QTest::keyClick(l, Qt::Key_Escape);
            QTRY_VERIFY(!loupe(u));
            QVERIFY(Sheet::active() && Sheet::active()->isVisible() && p->isVisible());
        }
        QTest::keyClick(Sheet::active(), Qt::Key_Escape);
        QTRY_VERIFY(!Sheet::active());
        QVERIFY(p->isVisible());
        QCOMPARE(paper(u), QColor(Qt::white));
        // Tippen daneben schließt das Feld wie immer
        u.touchTap({1000, 640});
        QTRY_VERIFY(!p->isVisible());
    }
    // Farbe aus einem fremden Fenster neben Motiz. Braucht einen echten Bildschirm: QT_QPA_PLATFORM=windows
    void outsideTheWindow()
    {
        if (QGuiApplication::platformName() == "offscreen")
            QSKIP("kein echter Bildschirm");
        Ui u({900, 700});
        u.w->move(60, 60);
        QWidget other(nullptr, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        other.setStyleSheet("background:#C2447A");
        other.setGeometry(1000, 200, 200, 200);
        other.show();
        QTest::qWait(400);
        QColor got;
        int n = 0;
        eyedropper::pick(u.w.get(), [&](const QColor &c) { ++n, got = c; });
        QTRY_VERIFY(loupe(u));
        QTest::qWait(200);
        const QPoint at = other.mapToGlobal(QPoint(100, 100));
        ColorLoupe *l = loupe(u, at);
        QVERIFY(l && !u.w->geometry().contains(at));
        QTest::mouseClick(l, Qt::LeftButton, {}, l->mapFromGlobal(at));
        QTRY_COMPARE(n, 1);
        QVERIFY2(same(got, QColor("#C2447A")), qPrintable(got.name()));
        QTRY_VERIFY(!loupe(u));
    }
    void loupeHitsThePixel()
    {
        QImage i(400, 300, QImage::Format_RGB32);
        i.fill(Qt::white);
        i.setPixelColor(201, 101, Qt::red);
        ColorLoupe l(nullptr, i, false);
        l.resize(200, 150); // zwei Bildpunkte je Einheit
        QCOMPARE(l.colorAt({100.6, 50.6}), QColor(Qt::red));
        QCOMPARE(l.colorAt({100.4, 50.6}), QColor(Qt::white));
        QCOMPARE(l.colorAt({-50, 900}), QColor(Qt::white));
        l.show();
        QSignalSpy spy(&l, &ColorLoupe::picked);
        QTest::mousePress(&l, Qt::LeftButton, {}, {20, 20});
        QTest::mouseRelease(&l, Qt::LeftButton, {}, {-30, 20}); // außerhalb: noch nichts gewählt
        QCOMPARE(spy.size(), 0);
        QTest::mouseClick(&l, Qt::LeftButton, {}, {20, 20});
        QTest::keyClick(&l, Qt::Key_Escape);
        QCOMPARE(spy.size(), 1); // genau eine Antwort
        QCOMPARE(spy[0][0].value<QColor>(), QColor(Qt::white));
    }
    // Muster, Linienabstand und Farbe vorhandener Seiten
    void paperOfOldPages()
    {
        Ui u;
        u.note(Template::Lined);
        u.w->quickAddPage(false);
        u.w->quickAddPage(false);
        QCOMPARE(u.d()->pageCount(), 3);
        u.c()->goToPage(1);
        QTest::qWait(1100);
        const auto tpl = [&](int i) { return u.d()->page(i).tpl; };
        QVERIFY(u.w->preparePaper({1}));
        PaperPanel *p = u.w->m_paperPanel;
        p->popup(u.find("btn-undo"));
        QTest::qWait(250);
        auto *all = p->findChild<QWidget *>("paper-all");
        QVERIFY(all->isVisible());
        u.shot("papier", nullptr);
        const auto tiles = p->findChild<TemplatePicker *>()->findChildren<Tile *>();
        const auto tile = [&](const QString &name) {
            for (Tile *t : tiles)
                if (t->text() == name)
                    return t;
            return static_cast<Tile *>(nullptr);
        };
        QVERIFY(tile("Punkte") && tile("Hellgelb") && tile("Blanko"));
        // Nur diese Seite, und die Farbe bleibt beim Wechsel des Musters
        u.touchTap(u.mid(tile("Hellgelb")));
        u.touchTap(u.mid(tile("Punkte")));
        QCOMPARE(tpl(1).kind, Template::Dots);
        QCOMPARE(tpl(1).paper, QColor("#FFF9C9"));
        QCOMPARE(tpl(0).kind, Template::Lined);
        QCOMPARE(tpl(2).kind, Template::Lined);
        // Linienabstand ziehen ist ein Schritt zurück
        auto *space = p->findChild<ValueSlider *>();
        const double before = tpl(1).effectiveSpacing();
        const QPoint k = space->mapTo(u.w.get(), space->knob().toPoint());
        u.touchDrag(k, k + QPoint(60, 0));
        QVERIFY(tpl(1).effectiveSpacing() > before + 1);
        u.w->trigger("undo");
        QCOMPARE(tpl(1).effectiveSpacing(), before);
        // Muster weg, dann für alle
        u.touchTap(u.mid(tile("Blanko")));
        QCOMPARE(tpl(1).kind, Template::Blank);
        QCOMPARE(tpl(1).paper, QColor("#FFF9C9"));
        u.touchTap(u.mid(all));
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(tpl(i).kind, Template::Blank);
            QCOMPARE(tpl(i).paper, QColor("#FFF9C9"));
        }
        QTRY_VERIFY(!p->isVisible());
        // Gilt auch noch nach dem Speichern
        QVERIFY(u.d()->saveNow());
        const QString f = u.d()->path();
        const auto src = PdfSource::open(fileBytes(f));
        QVERIFY(src);
        const DocState again = PdfSource::stateFor(src);
        QCOMPARE(again.pages.size(), 3);
        QCOMPARE(again.pages[1]->tpl, tpl(1));
    }
    // In einer fremden PDF gibt es kein Papier von Motiz
    void noPaperInOtherPdfs()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf()));
        QVERIFY(!u.w->preparePaper({0}));
    }
    // Eine blass gefüllte Form lässt sich nachträglich kräftiger machen, nicht nur blasser
    void fillGetsStronger()
    {
        Ui u;
        u.note();
        u.t()->shape = ShapeKind::Rect;
        u.t()->shapeFill = QColor(60, 140, 250, 89);
        u.t()->setTool(Tool::Shape);
        u.draw({{100, 100}, {260, 220}});
        QCOMPARE(u.items(), 1);
        const auto item = [&] { return u.d()->page(0).items.last(); };
        QCOMPARE(item()->fill.alpha(), 89);
        u.c()->select(0, {item()});
        QTest::qWait(1100); // gleich nach dem Stift wäre der Finger der Handballen
        auto *strong = u.find<ValueSlider>("sel-fill-opacity"), *all = u.find<ValueSlider>("sel-opacity");
        const auto open = [&] { u.touchTap(u.mid(u.find("sel-palette"))); QTest::qWait(300); };
        open();
        QVERIFY(strong->isVisible() && all->isVisible());
        QCOMPARE(qRound(strong->value()), 35);
        QCOMPARE(all->value(), 100.0);
        const auto pull = [&](ValueSlider *s, int percent) {
            const QPoint k = s->knob().toPoint(), to(14 + (s->width() - 28) * (percent - 5) / 95, k.y());
            u.touchDrag(s->mapTo(u.w.get(), k), s->mapTo(u.w.get(), to));
        };
        u.shot("fuellung", nullptr);
        pull(strong, 100);
        QCOMPARE(item()->fill.alpha(), 255);
        QCOMPARE(item()->opacity, 1.0);
        QCOMPARE(QColor(item()->fill.rgb()), QColor(60, 140, 250));
        u.shot("fuellung-voll", nullptr);
        pull(strong, 50);
        QVERIFY(std::abs(item()->fill.alphaF() - 0.5) < 0.02);
        // Die ganze Form: runter und wieder rauf
        pull(all, 40);
        QVERIFY(std::abs(item()->opacity - 0.4) < 0.02);
        pull(all, 100);
        QCOMPARE(item()->opacity, 1.0);
        QVERIFY(std::abs(item()->fill.alphaF() - 0.5) < 0.02);
        // Einmal ziehen ist ein Schritt zurück
        for (int i = 0; i < 4; ++i)
            u.w->trigger("undo");
        QCOMPARE(item()->fill.alpha(), 89);
        // Ohne Füllung gibt es nichts zu decken
        if (PopupPanel::current())
            PopupPanel::current()->hide();
        u.c()->select(0, {item()});
        u.c()->modifySelection([](Item &i) { i.fill = QColor(0, 0, 0, 0); });
        open();
        QVERIFY(!strong->isVisible() && all->isVisible());
        // Neue Farbe dazu: Der Regler erscheint, und das Feld wächst mit
        auto *fill = strong->parentWidget()->findChild<ColorGrid *>();
        u.touchTap(fill->mapTo(u.w.get(), QPoint(60, 20)));
        QTest::qWait(50);
        QVERIFY(strong->isVisible());
        QCOMPARE(qRound(item()->fill.alphaF() * 100), 35);
        QWidget *panel = PopupPanel::current();
        QVERIFY(panel);
        QVERIFY2(panel->height() >= panel->sizeHint().height() && panel->geometry().bottom() <= u.w->height(), qPrintable(QString("%1 %2 %3").arg(panel->height()).arg(panel->sizeHint().height()).arg(panel->geometry().bottom())));
        // Niedriges Fenster: Auch der unterste Regler bleibt erreichbar
        panel->hide();
        u.w->resize(1000, 560);
        QTest::qWait(300);
        u.c()->select(0, {item()});
        open();
        u.shot("fuellung-niedrig", nullptr);
        const QRect r = PopupPanel::current()->geometry(), low(all->mapTo(u.w.get(), QPoint()), all->size());
        QVERIFY2(r.top() >= 0 && r.bottom() <= u.w->height(), qPrintable(QString("%1 bis %2 von %3").arg(r.top()).arg(r.bottom()).arg(u.w->height())));
        QVERIFY2(low.bottom() <= u.w->height() && low.top() >= 0, qPrintable(QString("Regler %1 bis %2").arg(low.top()).arg(low.bottom())));
    }
    void linesShowOnEveryPaper()
    {
        for (int r = 0; r <= 255; r += 51)
            for (int g = 0; g <= 255; g += 51)
                for (int b = 0; b <= 255; b += 51) {
                    const QColor c(r, g, b), l = lineOn(c);
                    const int d = std::abs(qGray(c.rgb()) - qGray(l.rgb()));
                    QVERIFY2(d >= 14 && d < 90, qPrintable(c.name() + " " + l.name() + " " + QString::number(d)));
                }
    }
#ifdef NB_PORTAL_TEST
    void portal()
    {
        if (!QDBusConnection::sessionBus().isConnected())
            QSKIP("kein Sitzungsbus");
        FakePortal f;
        QVERIFY(QDBusConnection::sessionBus().registerObject("/org/freedesktop/portal/desktop", &f, QDBusConnection::ExportAllSlots));
        eyedropper::source = eyedropper::Portal;
        Ui u;
        u.note();
        int n = 0;
        QColor got;
        const auto take = [&](const QColor &c) { ++n, got = c; };
        eyedropper::pick(u.w.get(), take); // noch kein Dienst: im eigenen Fenster
        QTRY_VERIFY(loupe(u));
        QTest::keyClick(loupe(u), Qt::Key_Escape);
        QTRY_COMPARE(n, 1);
        QVERIFY(!got.isValid());
        QVERIFY(QDBusConnection::sessionBus().registerService("org.freedesktop.portal.Desktop"));
        eyedropper::pick(u.w.get(), take);
        QTRY_COMPARE(n, 2);
        QCOMPARE(got.name(), QString("#336699"));
        f.code = 1; // abgebrochen
        eyedropper::pick(u.w.get(), take);
        QTRY_COMPARE(n, 3);
        QVERIFY(!got.isValid() && !loupe(u));
        f.code = 2; // ging nicht: im eigenen Fenster
        eyedropper::pick(u.w.get(), take);
        QTRY_VERIFY(loupe(u));
        QCOMPARE(f.asked, 3);
        QTest::keyClick(loupe(u), Qt::Key_Escape);
        QTRY_COMPARE(n, 4);
    }
#endif
};

UI_TEST_MAIN(TestUiColor)
#include "test_ui_color.moc"
