// Speichern und Wiederöffnen: Aussehen, Bearbeitbarkeit und Verträglichkeit mit anderen Programmen.
#include "helpers.h"

#include <QProcess>
#include <QTemporaryDir>

class TestPdf : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_keep = qEnvironmentVariable("NB_KEEP"); // Ordner für Ansichtsbilder

    static ItemList everything()
    {
        ItemList l;
        double y = 40;
        for (int k = 0; k < int(PenKind::Count); ++k, y += 34)
            l << makeStroke(PenKind(k), {30, y}, QColor::fromHsv(k * 55, 220, 170), k == int(PenKind::Highlighter) ? 14 : 3.2,
                            k == int(PenKind::Highlighter) ? 0.6 : 1);
        l << makeStroke(PenKind::Ballpoint, {30, y}, Qt::darkGreen, 2, 0.5, LineDash::Dashed);
        l << makeStroke(PenKind::Ballpoint, {30, y + 34}, Qt::darkRed, 2, 1, LineDash::Dotted);
        for (int i = 0; i < int(ShapeKind::Count); ++i)
            l << makeShape(ShapeKind(i), QRectF(260 + (i % 4) * 78, 40 + (i / 4) * 62, 62, 44), QColor(30, 60, 90),
                           i % 2 ? QColor(255, 220, 120, 160) : QColor(0, 0, 0, 0), i % 3 == 0 ? 20 : 0);
        l << makeText(QStringLiteral("Größe & Übung: Σ x² → ∞\nZweite Zeile mit Umbruch, die etwas länger ist."), QRectF(40, 430, 220, 10));
        l << makeTable(QRectF(300, 430, 240, 120), 4, 3);
        Item im;
        im.type = ItemType::Image;
        im.image = QImage(120, 80, QImage::Format_ARGB32);
        im.image.fill(Qt::transparent);
        {
            QPainter p(&im.image);
            p.setBrush(QColor(200, 30, 90));
            p.drawEllipse(5, 5, 110, 70);
            p.fillRect(0, 0, 30, 20, Qt::blue);
        }
        im.rect = QRectF(50, 560, 180, 120);
        im.angle = 12;
        l << finalize(im);
        Item cl;
        cl.type = ItemType::PdfClip;
        cl.clipSrc = PdfSource::open(foreignPdf());
        cl.clipRect = QRectF(20, 0, 300, 200);
        cl.rect = QRectF(300, 580, 240, 160);
        cl.angle = -8;
        l << withClipPreview(finalize(cl));
        return l;
    }

    static bool sameItem(const Item &a, const Item &b)
    {
        return a.type == b.type && a.toCbor() == b.toCbor();
    }

    QImage poppler(const QByteArray &pdf, int page, double scale)
    {
        const QString f = m_dir.filePath("p.pdf"), o = m_dir.filePath("p");
        QFile file(f);
        if (!file.open(QIODevice::WriteOnly)) return {};
        file.write(pdf);
        file.close();
        QProcess::execute("pdftoppm", {"-r", QString::number(72 * scale), "-f", QString::number(page + 1), "-l",
                                       QString::number(page + 1), "-singlefile", "-png", f, o});
        return QImage(o + ".png");
    }

    QString qpdfCheck(const QByteArray &pdf)
    {
        const QString f = m_dir.filePath("c.pdf");
        QFile file(f);
        if (!file.open(QIODevice::WriteOnly)) return "io";
        file.write(pdf);
        file.close();
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start("qpdf", {"--check", f});
        p.waitForFinished();
        return p.exitCode() == 0 ? QString() : QString::fromUtf8(p.readAll());
    }

    void keep(const QString &name, const QImage &i)
    {
        if (!m_keep.isEmpty())
            i.save(m_keep + "/" + name + ".png");
    }

    // Vergleicht unsere Zeichnung mit einer fest eingebrannten Fassung in MuPDF und Poppler
    void compareRenderers(const DocState &st, int page, const QString &name, double tol = 1.2, double popTol = 2)
    {
        const QImage ours = paintPage(*st.pages[page], 2);
        keep(name + "_notizblatt", ours);
        const QByteArray pdf = writePdf(st);
        QVERIFY(!pdf.isEmpty());
        QCOMPARE(qpdfCheck(pdf), QString());
        const QImage pop = poppler(pdf, page, 2);
        keep(name + "_poppler", pop);
        QVERIFY(std::abs(pop.width() - ours.width()) <= 2);
        double w = 0;
        double d = imageDiff(ours, pop, &w);
        qInfo() << name << "Poppler: Mittel" << d << "max" << w;
        QVERIFY(d < popTol);

        WriteOptions fo;
        fo.flattenAll = true;
        const QByteArray flat = writePdf(st, fo);
        QVERIFY(!flat.isEmpty());
        QCOMPARE(qpdfCheck(flat), QString());
        const auto src = PdfSource::open(flat);
        QVERIFY(src);
        QCOMPARE(src->info(page).items.size(), 0); // nichts mehr bearbeitbar
        const QImage mu = src->render(page, 2, QRect(QPoint(0, 0), ours.size()));
        keep(name + "_mupdf", mu);
        d = imageDiff(ours, mu, &w);
        qInfo() << name << "MuPDF flach: Mittel" << d << "max" << w;
        QVERIFY(d < tol);
    }

private slots:
    void blankPageAllItems()
    {
        DocState st;
        st.pages << withItems(blankPage(Template::Grid), everything());
        compareRenderers(st, 0, "alles");

        // Wieder öffnen: alles bleibt bearbeitbar und identisch
        const QByteArray pdf = writePdf(st);
        const auto src = PdfSource::open(pdf);
        QVERIFY(src);
        QVERIFY(src->createdByUs());
        const PdfPageInfo &in = src->info(0);
        QVERIFY(in.blank);
        QCOMPARE(int(in.tpl.kind), int(Template::Grid));
        QCOMPARE(in.items.size(), st.pages[0]->items.size());
        for (int i = 0; i < in.items.size(); ++i) {
            const Item &a = *st.pages[0]->items[i], &b = *in.items[i];
            QCOMPARE(int(a.type), int(b.type));
            QCOMPARE(a.id, b.id);
            QVERIFY2(std::abs(a.bounds.x() - b.bounds.x()) < 0.1 && std::abs(a.bounds.width() - b.bounds.width()) < 0.2,
                     qPrintable(QString::number(i)));
        }
        const DocState again = PdfSource::stateFor(src);
        double w = 0;
        const double d = imageDiff(paintPage(*st.pages[0], 2), paintPage(*again.pages[0], 2), &w);
        QVERIFY2(d < 0.2, qPrintable(QString::number(d)));

        // Mehrfaches Speichern ohne Änderung wächst nicht
        const QByteArray p2 = writePdf(again), p3 = writePdf(PdfSource::stateFor(PdfSource::open(p2)));
        qInfo() << "Dateigrößen" << pdf.size() << p2.size() << p3.size();
        QVERIFY(std::abs(p3.size() - p2.size()) < 200);
        QVERIFY(p3.size() < pdf.size() * 1.1);
    }

    void templates_data()
    {
        QTest::addColumn<int>("kind");
        for (int k = 0; k < Template::Count; ++k)
            QTest::newRow(qPrintable(Template::name(Template::Kind(k)))) << k;
    }
    void templates()
    {
        QFETCH(int, kind);
        DocState st;
        st.pages << blankPage(Template::Kind(kind));
        compareRenderers(st, 0, QStringLiteral("vorlage_%1").arg(kind), 1.2, 12); // Poppler zeichnet Haarlinien immer mindestens 1 px breit
    }

    void foreignWithNotes_data()
    {
        QTest::addColumn<int>("rotate");
        QTest::addColumn<int>("box0");
        QTest::addColumn<double>("l");
        QTest::addColumn<double>("r");
        for (int rot : {0, 90, 180, 270})
            QTest::newRow(qPrintable(QString::number(rot))) << rot << 0 << 0.0 << 400.0;
        QTest::newRow("links") << 0 << 0 << 300.0 << 0.0;
        QTest::newRow("versetzte Box") << 0 << 100 << 100.0 << 200.0;
        QTest::newRow("versetzt+gedreht") << 90 << -50 << 100.0 << 200.0;
    }
    void foreignWithNotes()
    {
        QFETCH(int, rotate);
        QFETCH(int, box0);
        QFETCH(double, l);
        QFETCH(double, r);
        const auto src = PdfSource::open(foreignPdf(2, rotate, {}, {}, box0));
        QVERIFY(src);
        DocState st = PdfSource::stateFor(src);
        const QImage before = paintPage(*st.pages[0], 2);
        PageState p = *st.pages[0];
        p.ext.l = l;
        p.ext.r = r;
        p.ext.tpl.kind = Template::Lined;
        const double nx = r > 0 ? p.size.width() + 20 : -l + 20;
        p.items << makeStroke(PenKind::Fountain, {60, 120}, Qt::red, 3) << makeStroke(PenKind::Ballpoint, {nx, 200}, Qt::blue, 2)
                << makeShape(ShapeKind::Arrow, QRectF(100, 200, 150, 40), Qt::darkGreen);
        st.pages[0] = std::make_shared<const PageState>(p);
        compareRenderers(st, 0, QStringLiteral("fremd_%1").arg(QTest::currentDataTag()));

        const auto s2 = PdfSource::open(writePdf(st));
        QVERIFY(s2);
        const PdfPageInfo &in = s2->info(0);
        QCOMPARE(in.items.size(), 3);
        QVERIFY(std::abs(in.ext.r - r) < 0.01 && std::abs(in.ext.l - l) < 0.01);
        QVERIFY(std::abs(in.size.width() - p.size.width()) < 0.01);
        // Verbreiterung und Notizen lassen sich spurlos zurücknehmen
        DocState st2 = PdfSource::stateFor(s2);
        PageState q = *st2.pages[0];
        q.ext = {};
        q.items.clear();
        st2.pages[0] = std::make_shared<const PageState>(q);
        const auto s3 = PdfSource::open(writePdf(st2));
        QVERIFY(s3);
        QVERIFY(imageDiff(before, paintPage(*PdfSource::stateFor(s3).pages[0], 2)) < 0.01);
        QVERIFY(!s3->text(0)->find("mitochondrien").isEmpty());
    }

    void pageOperations()
    {
        const auto a = PdfSource::open(foreignPdf(4)), b = PdfSource::open(foreignPdf(3, 90));
        DocState st = PdfSource::stateFor(a);
        auto dup = [](const PagePtr &p) {
            PageState s = *p;
            s.id = newPageId();
            return std::make_shared<const PageState>(s);
        };
        // Reihenfolge: a3, neu, b1, a1, a1 (Kopie mit Notiz), a1 gedreht; a2 und a4 gelöscht
        PageState turned = *st.pages[0];
        turned.id = newPageId();
        turned.rot = 90;
        turned.size.transpose();
        DocState o;
        o.primary = a;
        o.pages << st.pages[2] << blankPage(Template::Dots) << PdfSource::stateFor(b).pages[0]
                << withItems(st.pages[0], {makeStroke(PenKind::Brush, {50, 50}, Qt::red, 4)}) << dup(st.pages[0])
                << std::make_shared<const PageState>(turned);
        QString err;
        const QByteArray pdf = writePdf(o, {}, &err);
        QVERIFY2(!pdf.isEmpty(), qPrintable(err));
        QCOMPARE(qpdfCheck(pdf), QString());
        const auto s = PdfSource::open(pdf);
        QVERIFY(s);
        QCOMPARE(s->pageCount(), 6);
        QVERIFY(s->text(0)->text.contains("Seite 3"));
        QVERIFY(s->info(1).blank);
        QVERIFY(s->text(2)->text.contains("Seite 1"));
        QCOMPARE(s->info(2).size, QSizeF(720, 512));
        QCOMPARE(s->info(3).items.size(), 1);
        QCOMPARE(s->info(4).items.size(), 0);
        for (int i = 0; i < 6; ++i) {
            double w;
            const double d = imageDiff(paintPage(*o.pages[i], 1.5), paintPage(*PdfSource::stateFor(s).pages[i], 1.5), &w);
            QVERIFY2(d < 0.1, qPrintable(QStringLiteral("Seite %1: %2").arg(i).arg(d)));
        }
    }

    void foreignAnnotations()
    {
        const QByteArray ink = "/Annots[<</Type/Annot/Subtype/Ink/Rect[90 390 310 510]/InkList[[100 400 200 500 300 400][100 420 300 420]]"
                               "/C[1 0 0]/BS<</W 4>>/CA 0.5>>"
                               "<</Type/Annot/Subtype/Highlight/Rect[50 590 250 625]/QuadPoints[50 625 250 625 50 595 250 595]/C[1 1 0]>>"
                               "9 0 R<</Type/Annot/Subtype/Link/Rect[0 0 50 50]/A<</S/URI/URI(https://example.org)>>>>]";
        const QByteArray sq = "<</Type/Annot/Subtype/Square/Rect[300 300 400 350]/C[0 0 1]/IC[0.8 1 0.8]/BS<</W 2>>>>";
        const auto src = PdfSource::open(foreignPdf(1, 0, ink, sq));
        QVERIFY(src);
        const ItemList l = src->info(0).items;
        QCOMPARE(l.size(), 4);
        QCOMPARE(l[0]->width, 4.0);
        QCOMPARE(l[0]->opacity, 0.5);
        QCOMPARE(l[0]->pts[0].pos(), QPointF(100, 320));
        QCOMPARE(int(l[2]->type), int(ItemType::TextMark));
        QCOMPARE(int(l[3]->shape), int(ShapeKind::Rect));
        // Unverändert gespeichert bleibt das Original stehen, der Link sowieso
        const DocState st = PdfSource::stateFor(src);
        const auto s2 = PdfSource::open(writePdf(st));
        QCOMPARE(s2->info(0).items.size(), 4);
        QCOMPARE(s2->links(0).size(), 1);
        // Ein Objekt löschen, eins verschieben
        PageState p = *st.pages[0];
        p.items.removeAt(1);
        p.items.last() = transformed(*p.items.last(), QTransform::fromTranslate(10, 20));
        DocState st3 = st;
        st3.pages[0] = std::make_shared<const PageState>(p);
        const auto s4 = PdfSource::open(writePdf(st3));
        QCOMPARE(s4->info(0).items.size(), 3);
        QVERIFY(std::abs(s4->info(0).items[2]->rect.x() - 311) < 0.1);
    }

    void movedByOtherApp()
    {
        DocState st;
        st.pages << withItems(blankPage(Template::Blank), {makeStroke(PenKind::Fountain, {100, 100}, Qt::black, 2)});
        QByteArray pdf = writePdf(st);
        // Rect per qpdf im Klartext verschieben
        const QString f = m_dir.filePath("m.pdf"), g = m_dir.filePath("m2.pdf");
        QFile file(f);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(pdf);
        file.close();
        QProcess::execute("qpdf", {"--qdf", "--object-streams=disable", f, g});
        QFile in(g);
        QVERIFY(in.open(QIODevice::ReadOnly));
        QByteArray t = in.readAll();
        const qsizetype a = t.indexOf("/Rect ["), e = t.indexOf(']', a);
        QVERIFY(a > 0);
        QList<QByteArray> n = t.mid(a + 7, e - a - 7).simplified().split(' ');
        const QByteArray repl = "/Rect [" + QByteArray::number(n[0].toDouble() + 50) + ' ' + QByteArray::number(n[1].toDouble() - 30) + ' ' +
                                QByteArray::number(n[2].toDouble() + 50) + ' ' + QByteArray::number(n[3].toDouble() - 30);
        t.replace(a, e - a, repl);
        const auto src = PdfSource::open(t);
        QVERIFY(src);
        QCOMPARE(src->info(0).items.size(), 1);
        const QPointF d = src->info(0).items[0]->pts[0].pos() - st.pages[0]->items[0]->pts[0].pos();
        QVERIFY2(std::abs(d.x() - 50) < 0.1 && std::abs(d.y() - 30) < 0.1, qPrintable(QString::number(d.x())));
    }

    void flattenOnePage()
    {
        const auto src = PdfSource::open(foreignPdf(2));
        DocState st = PdfSource::stateFor(src);
        const ItemList notes{makeStroke(PenKind::Highlighter, {60, 110}, Qt::yellow, 16, 0.8), makeText("Notiz", {600, 100, 100, 10})};
        for (PagePtr &p : st.pages) {
            PageState s = *p;
            s.items = notes;
            s.ext.r = 300;
            p = std::make_shared<const PageState>(s);
        }
        WriteOptions o;
        o.flattenPages << st.pages[0]->id;
        const auto s2 = PdfSource::open(writePdf(st, o));
        QVERIFY(s2);
        QCOMPARE(s2->info(0).items.size(), 0);
        QCOMPARE(s2->info(1).items.size(), 2);
        QCOMPARE(s2->info(0).size.width(), 812.0);
        const DocState r = PdfSource::stateFor(s2);
        for (int i : {0, 1})
            QVERIFY(imageDiff(paintPage(*st.pages[i], 2), paintPage(*r.pages[i], 2)) < 0.6);
    }

    void brokenInput()
    {
        PdfSource::Status s;
        QString e;
        QVERIFY(!PdfSource::open("kein pdf", {}, &s, &e));
        QCOMPARE(s, PdfSource::Broken);
        QByteArray half = foreignPdf(3);
        half.truncate(half.size() / 2);
        PdfSource::open(half, {}, &s, &e); // darf nur nicht abstürzen
    }

    void fileSizePerStroke()
    {
        // Eine volle Vorlesung: 2000 Schriftzüge
        ItemList l;
        for (int i = 0; i < 2000; ++i)
            l << makeStroke(PenKind::Fountain, {20.0 + (i % 3) * 5, 20.0 + (i % 750)}, Qt::black, 1.4);
        DocState st;
        st.pages << withItems(blankPage(Template::Lined), l);
        QElapsedTimer t;
        t.start();
        const QByteArray pdf = writePdf(st);
        const qint64 tw = t.restart();
        const auto s = PdfSource::open(pdf);
        qInfo() << "2000 Striche:" << pdf.size() / 1024 << "KB, schreiben" << tw << "ms, lesen" << t.elapsed() << "ms";
        QCOMPARE(s->info(0).items.size(), 2000);
        QVERIFY(pdf.size() < 6 * 1024 * 1024);
    }
};

QTEST_MAIN(TestPdf)
#include "test_pdf.moc"
