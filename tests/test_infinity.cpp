// Endlose Fläche: Zahlen, Umrechnung, Zuschneiden, Ändern, Speichern. Die Bedienung prüft test_ui_infinity.
#include "core/Document.h"
#include "helpers.h"
#include "infinity/Sheet.h"

#include <QRandomGenerator>

using namespace inf;

static QImage picture(const Shown &s, double scale, QSize px)
{
    QImage img(px, QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(px.width() / 2.0, px.height() / 2.0);
    p.scale(scale, scale);
    paint(p, s);
    return img;
}

static DocState emptyWorld()
{
    DocState s;
    s.world = std::make_shared<const World>();
    return s;
}

static Frame zoomed(const Frame &f, const QPointF &at, int doublings) // at rückt in die Mitte
{
    Frame n = f.at(at);
    n.exp -= doublings;
    return n;
}

class TestInfinity : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> d;

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("nbtest");
        QCoreApplication::setApplicationName("nbtest");
    }
    void init() { d = std::make_unique<QTemporaryDir>(); }

    void numbersStayExact()
    {
        auto *r = QRandomGenerator::global();
        const auto any = [&] { return std::ldexp(r->bounded(2.0) - 1, int(r->bounded(60)) - 30); };
        for (int i = 0; i < 3000; ++i) {
            const double a = any(), b = any(), f = any();
            QCOMPARE(Big(a).value(), a);
            QCOMPARE((Big(a) + Big(b)).value(), a + b); // auf das nächste double gerundet
            QCOMPARE((Big(a) - Big(b)).value(), a - b);
            QCOMPARE(Big(a).times(f).value(), a * f);
            QCOMPARE(Big(a).shifted(77).value(-77), a);
            QVERIFY(((Big(a) + Big(b)) - Big(b)) == Big(a)); // hier ginge mit double etwas verloren
            QVERIFY((Big(a).times(f) + Big(b).times(f)) == (Big(a) + Big(b)).times(f));
            QVERIFY(Big::fromBytes(Big(a).times(f).bytes()) == Big(a).times(f));
        }
        QVERIFY((Big(5) - Big(5)).isZero());
        QVERIFY(Big::fromBytes(Big().bytes()).isZero());
        // Weit auseinander: 1 + 2^-900 ist nicht 1
        const Big fine = Big(1) + Big(1).shifted(-900);
        QVERIFY(!(fine == Big(1)));
        QCOMPARE((fine - Big(1)).value(900), 1.0);
        QCOMPARE(fine.rounded(-10).value(), 1.0);
        QCOMPARE(Big(13.75).rounded(0).value(), 14.0);
        QCOMPARE(Big(-13.75).rounded(0).value(), -14.0);
        QCOMPARE(Big(13.75).above(2).value(), 1.75);
        QCOMPARE(Big(-13.75).above(2).value(), 2.25);
        // Kaputte Dateien dürfen nichts anrichten
        for (int i = 0; i < 200; ++i) {
            QByteArray junk;
            for (int k = r->bounded(20); k >= 0; --k)
                junk += char(r->bounded(256));
            Big::fromBytes(junk).value();
        }
    }

    void framesReachAnyDepth()
    {
        Frame f;
        QVector<QPointF> way;
        for (int i = 0; i < 400; ++i) { // 400 Schritte hinein, jedes Mal um eine andere Stelle
            const QPointF p(std::sin(i) * 300, std::cos(i * 1.7) * 200);
            way << p;
            f = f.at(p).scaled(0.37);
        }
        QVERIFY(f.exp < -570);
        Frame back = f;
        for (int i = 399; i >= 0; --i)
            back = back.scaled(1 / 0.37).at(-way[i]);
        // Zurück am Anfang fehlt höchstens der Rundungsrest
        QVERIFY2(std::abs(back.x.value()) < 1e-9 && std::abs(back.y.value()) < 1e-9, qPrintable(QString::number(back.x.value())));
        QCOMPARE(back.exp, back.unit > 1.5 ? -1 : 0);
        QVERIFY2(f.x.bytes().size() < 100, "die Zahlen wachsen nur mit der Tiefe");
    }

    void sameLookAtEveryScale_data()
    {
        QTest::addColumn<double>("k");
        for (double k : {0.06, 0.1, 0.3, 1.0, 3.7, 25.0, 60.0})
            QTest::newRow(qPrintable(QString::number(k))) << k;
    }
    // Vergleich mit dem gewöhnlichen Zeichnen, solange das noch rechnet
    void sameLookAtEveryScale()
    {
        QFETCH(double, k);
        const FramePtr base = std::make_shared<const Frame>();
        World w;
        QVector<Thing> l;
        int y = -60;
        for (PenKind p : {PenKind::Ballpoint, PenKind::Fountain, PenKind::Brush, PenKind::Calligraphy, PenKind::Highlighter, PenKind::Pencil})
            l << thing(makeStroke(p, {-100, double(y += 18)}, QColor(200, 40, 60), p == PenKind::Highlighter ? 12 : 3), base);
        l << thing(makeShape(ShapeKind::Rect, {-60, -40, 90, 50}, Qt::darkBlue, QColor(80, 200, 120, 90), 20, 4), base);
        Item dashed = *makeShape(ShapeKind::Ellipse, {-30, -20, 60, 44}, Qt::black);
        dashed.dash = LineDash::Dashed;
        l << thing(finalize(dashed), base) << thing(makeText("Hallo Welt", {-90, 20, 160, 30}, 18), base);
        w = w.appended(l);
        Frame f = Frame().at({12, 9});
        f = f.scaled(1 / k);
        const Shown s = show(w, f, 700);
        Shown plain;
        for (const Thing &t : l)
            plain.items << t.item;
        const QImage a = picture(s, 1, {800, 600});
        QImage b(800, 600, QImage::Format_RGB32);
        b.fill(Qt::white);
        QPainter p(&b);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(400, 300);
        p.scale(k, k);
        p.translate(-12, -9);
        paint(p, plain);
        p.end();
        double worst = 0;
        const double diff = imageDiff(a, b, &worst);
        if (qEnvironmentVariableIsSet("NB_KEEP")) {
            a.save(qEnvironmentVariable("NB_KEEP") + QStringLiteral("/inf-%1-a.png").arg(k));
            b.save(qEnvironmentVariable("NB_KEEP") + QStringLiteral("/inf-%1-b.png").arg(k));
        }
        QVERIFY2(diff < 0.9, qPrintable(QStringLiteral("%1 (schlimmste Stelle %2)").arg(diff).arg(worst)));
    }

    void edgesStaySharpDeepInside()
    {
        // Auf die Kante eines Kreises zoomen: Immer verläuft sie durch die Mitte, und je tiefer, desto gerader ist sie
        const FramePtr base = std::make_shared<const Frame>();
        const ItemPtr disc = makeShape(ShapeKind::Ellipse, {-100, -100, 200, 200}, QColor(0, 0, 0, 0), QColor(30, 90, 200), 0, 0);
        World w = World().appended({thing(disc, base)});
        for (int deep : {4, 12, 24, 45}) {
            const Shown s = show(w, zoomed(*base, {100, 0}, deep), 2000);
            QCOMPARE(s.items.size(), 1);
            const QImage img = picture(s, 1, {600, 600});
            QCOMPARE(img.pixelColor(40, 300), QColor(30, 90, 200));
            QCOMPARE(img.pixelColor(560, 300), QColor(Qt::white));
            QCOMPARE(img.pixelColor(290, 300), QColor(30, 90, 200));
            QCOMPARE(img.pixelColor(310, 300), QColor(Qt::white));
        }
        // Noch tiefer wird aus der Kante Fläche oder nichts, aber nie Unsinn
        for (int deep : {200, 900}) {
            const Shown in = show(w, zoomed(*base, {60, 10}, deep), 2000);
            QCOMPARE(in.items.size(), 1);
            QVERIFY(in.items[0]->fixed);
            QCOMPARE(picture(in, 1, {60, 60}).pixelColor(30, 30), QColor(30, 90, 200));
            QVERIFY(show(w, zoomed(*base, {160, 10}, deep), 2000).items.isEmpty());
        }
    }

    void detailsKeepTheirPlace()
    {
        // Auf einem Strich zeichnen, tief hineingezoomt: Das Detail liegt in jeder Vergrößerung an derselben Stelle
        const FramePtr base = std::make_shared<const Frame>();
        const ItemPtr line = makeShape(ShapeKind::Line, {-50, 0, 100, 0.001}, Qt::black, {}, 0, 2);
        World w = World().appended({thing(line, base)});
        for (int deep : {10, 40, 300}) {
            const Frame there = zoomed(*base, {7.3, 0.2}, deep);
            const FramePtr f = std::make_shared<const Frame>(there);
            w = w.appended({thing(makeShape(ShapeKind::Rect, {-40, -30, 80, 60}, Qt::red, Qt::red, 0, 0.5), f)});
            for (int back : {0, 1, 3, 5}) {
                Frame v = there;
                v.exp += back;
                const Shown s = show(w, v, 3000);
                const double h = std::ldexp(40.0, -back);
                bool found = false;
                for (const ItemPtr &i : s.items)
                    if (i->color == QColor(Qt::red) && std::abs(i->rect.width() - 2 * h) < 1e-9 * h) {
                        QVERIFY(std::abs(i->rect.center().x()) < 1e-9 && std::abs(i->rect.center().y()) < 1e-9);
                        found = true;
                    }
                QVERIFY(found);
            }
        }
        // Aus der Ferne bleibt vom Kleinsten nichts übrig, und nichts davon wird gezeichnet
        QCOMPARE(show(w, Frame(), 3000).items.size(), 1);
    }

    void smallThingsBecomeSpecks()
    {
        const FramePtr base = std::make_shared<const Frame>();
        QVector<Thing> l;
        for (int i = 0; i < 400; ++i)
            l << thing(makeShape(ShapeKind::Rect, {double(i % 20) * 10, double(i / 20) * 10, 9, 9}, Qt::red, Qt::red, 0, 0.5), base);
        const World w = World().appended(l);
        Frame far = Frame().at({100, 100});
        far.exp += 6;
        const Shown s = show(w, far, 1000);
        QVERIFY(s.items.isEmpty());
        QCOMPARE(s.specks.size(), 400);
        // Als Fläche betrachtet stimmt die Farbe ungefähr
        const QImage a = picture(s, 100, {300, 300});
        QVERIFY(a.pixelColor(150, 150).red() > 230 && a.pixelColor(150, 150).green() < 120);
        far.exp += 6;
        const Shown t = show(w, far, 1000); // ganze Päckchen auf einmal
        QVERIFY2(t.items.isEmpty() && t.specks.size() <= 2, qPrintable(QString::number(t.specks.size())));
        far.exp += 60;
        QVERIFY(show(w, far, 1000).specks.isEmpty());
    }

    // ------------------------------------------------ Dokument

    void editingAndUndo()
    {
        Document doc(emptyWorld(), d->filePath("a.pdf"));
        doc.setAutosave(false);
        QVERIFY(doc.endless());
        QCOMPARE(doc.pageCount(), 1);
        const ItemPtr a = makeStroke(PenKind::Ballpoint, {0, 0}, Qt::black, 2);
        doc.addItems(0, {a});
        QCOMPARE(doc.page(0).items.size(), 1);
        const Frame home = *doc.sheet().frame();
        doc.lookAt(zoomed(home, {100, 0}, 80));
        const ItemPtr deep = makeStroke(PenKind::Brush, {-100, 0}, Qt::red, 5);
        doc.addItems(0, {deep});
        QCOMPARE(doc.world().count(), 2);
        QCOMPARE(doc.page(0).items.last()->id, deep->id);
        // Am Ausgangspunkt: das Detail ist unsichtbar klein, aber da
        doc.lookAt(home);
        QCOMPARE(doc.page(0).items.size(), 1);
        QCOMPARE(doc.page(0).items[0]->id, a->id);
        doc.undo(); // auch von hier aus rückgängig
        QCOMPARE(doc.world().count(), 1);
        doc.redo();
        QCOMPARE(doc.world().count(), 2);
        doc.lookAt(zoomed(home, {100, 0}, 80));
        bool there = false;
        for (const ItemPtr &i : doc.page(0).items)
            there |= i->id == deep->id && std::abs(i->bounds.width() - deep->bounds.width()) < 0.1;
        QVERIFY(there);
        doc.undo();
        doc.undo();
        QVERIFY(doc.world().isEmpty() && doc.page(0).items.isEmpty() && !doc.canUndo());
    }

    void movedDrawingKeepsItsDetails()
    {
        Document doc(emptyWorld(), d->filePath("a.pdf"));
        doc.setAutosave(false);
        const Frame home = *doc.sheet().frame();
        doc.addItems(0, {makeShape(ShapeKind::Rect, {-50, -50, 100, 100}, Qt::black, Qt::yellow)});
        const Frame inside = zoomed(home, {20, 20}, 90);
        doc.lookAt(inside);
        ItemList faces;
        for (int i = 0; i < 5; ++i)
            faces << makeShape(ShapeKind::Ellipse, {i * 30.0, 0, 25, 25}, Qt::red);
        doc.addItems(0, faces);
        // Zurück: alles mit dem Lasso, auch das Unsichtbare
        doc.lookAt(home);
        QCOMPARE(doc.page(0).items.size(), 1);
        QPainterPath lasso;
        lasso.addRect(-60, -60, 120, 120);
        QVERIFY(doc.reveal(lasso));
        QCOMPARE(doc.page(0).items.size(), 6);
        QVERIFY(!doc.reveal(lasso));
        QTransform t;
        t.translate(300, 70);
        t.rotate(90);
        t.scale(2, 2);
        const ItemList moved = doc.sheet().moved(doc.world(), doc.page(0).items, t);
        doc.setItems(0, moved, {});
        QCOMPARE(doc.world().count(), 6);
        const QPointF to = t.map(QPointF(20, 20));
        QVERIFY(std::abs(to.x() - 260) < 1e-9 && std::abs(to.y() - 110) < 1e-9);
        // Wo die Gesichter jetzt sein müssen
        doc.lookAt(zoomed(home, to, 89));
        QVector<QRectF> seen;
        for (const ItemPtr &i : doc.page(0).items)
            if (i->color == QColor(Qt::red))
                seen << i->bounds;
        QCOMPARE(seen.size(), 5);
        for (int i = 0; i < 5; ++i) {
            const QPointF c = seen[i].center(), want(-12.5, i * 30 + 12.5);
            QVERIFY2(std::hypot(c.x() - want.x(), c.y() - want.y()) < 0.01, qPrintable(QStringLiteral("%1: %2 %3").arg(i).arg(c.x()).arg(c.y())));
        }
        doc.undo();
        doc.lookAt(inside);
        QCOMPARE(doc.page(0).items.size(), 6);
    }

    void erasingCutsExactly()
    {
        Document doc(emptyWorld(), d->filePath("a.pdf"));
        doc.setAutosave(false);
        const Frame home = *doc.sheet().frame();
        const ItemPtr a = makeShape(ShapeKind::Line, {-100, 0, 200, 0}, Qt::black);
        Item st;
        st.type = ItemType::Stroke;
        st.width = 4;
        for (int i = -100; i <= 100; i += 10)
            st.pts << StrokePoint{float(i), 0, 0.5f};
        doc.addItems(0, {finalize(st)});
        // 2^12-fach hineingezoomt ein Loch von 200 Punkten schneiden
        doc.lookAt(zoomed(home, {3, 0}, 12));
        QCOMPARE(doc.page(0).items.size(), 1);
        bool changed = false;
        const ItemList rest = doc.sheet().erased(doc.world(), doc.page(0).items[0], {0, -9000}, {0, 9000}, 100, changed);
        QVERIFY(changed);
        QCOMPARE(rest.size(), 2);
        doc.setItems(0, rest, {});
        QCOMPARE(doc.world().count(), 2);
        const auto hole = [&] {
            double l = -1e9, r = 1e9;
            for (const ItemPtr &i : doc.page(0).items)
                i->bounds.center().x() < 0 ? l = std::max(l, i->bounds.right()) : r = std::min(r, i->bounds.left());
            return r - l;
        };
        // Runde Enden ragen hinein: das Loch ist in der Mitte zu, außen aber da. Deshalb die Punkte prüfen
        doc.lookAt(home);
        double l = -1e9, r = 1e9;
        for (const ItemPtr &i : doc.page(0).items) {
            if (i->pts.first().x < -50)
                l = i->pts.last().x;
            else
                r = i->pts.first().x;
        }
        QVERIFY2(std::abs(l - (3 - 100 / 4096.0)) < 0.006 && std::abs(r - (3 + 100 / 4096.0)) < 0.006, qPrintable(QStringLiteral("%1 %2").arg(l).arg(r)));
        QVERIFY(hole() < 5);
        Q_UNUSED(a);
    }

    void savesEverything()
    {
        const QString path = d->filePath("welt.pdf");
        Frame deep, view;
        ItemPtr s1 = makeStroke(PenKind::Pencil, {-100, 0}, Qt::black, 2), s2;
        {
            Document doc(emptyWorld(), path);
            Template t;
            t.kind = Template::Dots;
            t.paper = QColor(20, 24, 33);
            doc.setPaper(t);
            doc.addItems(0, {s1, makeText("Außen", {0, 40, 200, 30}, 20)});
            QImage img(40, 30, QImage::Format_RGB32);
            img.fill(Qt::magenta);
            Item pic;
            pic.type = ItemType::Image;
            pic.image = img;
            QBuffer b(&pic.imageData);
            b.open(QIODevice::WriteOnly);
            img.save(&b, "PNG");
            pic.rect = {-100, -100, 40, 30};
            Item pic2 = pic;
            pic2.rect.translate(60, 0);
            doc.addItems(0, {finalize(pic), finalize(pic2)});
            deep = zoomed(*doc.sheet().frame(), {-30, 5}, 333);
            doc.lookAt(deep);
            s2 = makeStroke(PenKind::Fountain, {-100, 0}, Qt::blue, 3);
            view = deep.scaled(3);
            doc.viewNow = [&] { return view; };
            doc.addItems(0, {s2});
            QVERIFY(doc.saveNow());
        }
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QString err;
        auto src = PdfSource::open(bytes, {}, nullptr, &err);
        QVERIFY2(src, qPrintable(err));
        QCOMPARE(src->pageCount(), 1);
        QVERIFY(src->createdByUs());
        // Andere Programme sehen den Überblick
        const QSizeF ps = src->info(0).size;
        const QImage over = src->render(0, 1, QRect(0, 0, int(ps.width()), int(ps.height())));
        const QColor corner = over.pixelColor(2, 2);
        QVERIFY(std::abs(corner.red() - 20) < 3 && std::abs(corner.green() - 24) < 3 && std::abs(corner.blue() - 33) < 3);
        bool magenta = false;
        for (int y = 0; y < over.height(); y += 3)
            for (int x = 0; x < over.width(); x += 3)
                magenta |= over.pixelColor(x, y) == QColor(Qt::magenta);
        QVERIFY(magenta);

        Document doc(PdfSource::stateFor(src), path);
        QVERIFY(doc.endless());
        QCOMPARE(doc.world().count(), 5);
        QVERIFY(doc.world().paper.kind == Template::Dots && doc.world().paper.paper == QColor(20, 24, 33));
        QVERIFY(doc.savedView() && *doc.savedView() == view);
        doc.lookAt(deep);
        const ItemPtr b = doc.page(0).items.last();
        QCOMPARE(b->id, s2->id);
        QCOMPARE(b->pts.size(), s2->pts.size());
        for (int i = 0; i < b->pts.size(); ++i)
            QVERIFY(std::abs(b->pts[i].x - s2->pts[i].x) <= 1 / 256.0 && std::abs(b->pts[i].y - s2->pts[i].y) <= 1 / 256.0);
        QVERIFY(b->pen == PenKind::Fountain && b->color == QColor(Qt::blue));
        // Noch einmal speichern ändert an den Zahlen nichts mehr
        const Stored one = pack(doc.world(), deep);
        Stored plain = one;
        for (QByteArray &c : plain.chunks) {
            QByteArray n(4, '\0');
            n[1] = 1; // ungefähre Größe, qUncompress vergrößert von selbst
            c = qUncompress(n + c);
        }
        Frame v;
        const WorldPtr again = unpack(plain, v);
        QVERIFY(again && v == deep);
        QCOMPARE(pack(*again, deep).chunks, one.chunks);
        // Geflattet weitergeben: nur das Bild, nicht die Fläche
        WriteOptions flat;
        flat.flattenAll = true;
        const auto given = PdfSource::open(writePdf(doc.state(), flat, &err));
        QVERIFY(given && !given->world());
    }

    void ordinaryFilesStayOrdinary()
    {
        const auto src = PdfSource::open(foreignPdf(1));
        QVERIFY(!src->world());
        Document doc(PdfSource::stateFor(src), d->filePath("b.pdf"));
        QVERIFY(!doc.endless() && !doc.page(0).endless);
        doc.addItems(0, {makeStroke(PenKind::Ballpoint, {50, 50}, Qt::black, 2)});
        const QByteArray b = writePdf(doc.state(), {}, nullptr);
        QVERIFY(!b.contains("NBWorld"));
    }

    void manyThingsAreFast()
    {
        // Eine sehr volle Fläche: 60 000 Striche, verteilt über viele Größenordnungen
        World w;
        QVector<Thing> l;
        auto *r = QRandomGenerator::global();
        Frame f;
        for (int layer = 0; layer < 12; ++layer) {
            const FramePtr p = std::make_shared<const Frame>(f);
            for (int i = 0; i < 5000; ++i) {
                Item s;
                s.type = ItemType::Stroke;
                s.width = 1.4;
                s.color = QColor::fromHsv(int(r->bounded(360)), 200, 200);
                const double x = r->bounded(4000.0) - 2000, y = r->bounded(4000.0) - 2000;
                for (int k = 0; k < 14; ++k)
                    s.pts << StrokePoint{float(x + k * 3), float(y + 8 * std::sin(k + i)), 0.5f};
                l << thing(finalize(s), p);
            }
            f = zoomed(f, {r->bounded(500.0), r->bounded(500.0)}, 5);
        }
        QElapsedTimer t;
        t.start();
        w = w.appended(l);
        const qint64 build = t.restart();
        Sheet sheet{Frame()};
        qint64 worst = 0;
        Frame v;
        v.exp = 6;
        for (int i = 0; i < 20; ++i) {
            t.restart();
            sheet.moveTo(v);
            const PagePtr p = sheet.page(w);
            worst = std::max(worst, t.elapsed());
            v = zoomed(v, {}, 3);
        }
        t.restart();
        const Stored s = pack(w, v);
        const qint64 first = t.restart();
        const Stored again = pack(w.appended({l.first()}), v);
        const qint64 second = t.elapsed();
        qInfo() << "bauen" << build << "ms, Seite höchstens" << worst << "ms, packen" << first << "ms, danach" << second << "ms";
        QVERIFY2(worst < 1500, qPrintable(QString::number(worst)));
        QVERIFY(second < 200);
    }
};

QTEST_MAIN(TestInfinity)
#include "test_infinity.moc"
