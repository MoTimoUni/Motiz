// Inhaltsverzeichnis: mitgebrachtes, aus Überschriften gebautes, und wann es keines gibt. Dazu Lesezeichen in der Datei.
#include "helpers.h"

#include "core/Document.h"
#include "pdf/Fz.h"
#include "pdf/Toc.h"

class TestToc : public QObject {
    Q_OBJECT
    static QStringList names(const QVector<TocEntry> &l)
    {
        QStringList r;
        for (const TocEntry &e : l)
            r << QString(e.level * 2, u' ') + e.title + " @" + QString::number(e.page + 1);
        return r;
    }
    static DocState open(const QByteArray &pdf) { return PdfSource::stateFor(PdfSource::open(pdf)); }
    static DocState reopened(const DocState &st)
    {
        QString err;
        const QByteArray b = writePdf(st, {}, &err);
        if (!err.isEmpty())
            qWarning() << err;
        return open(b);
    }
    // 1 Anfang (S. 1) mit 1.1 Mitte (S. 2), 2 Ende (S. 3), und ein Verweis ins Internet
    static QVector<QByteArray> ownOutline()
    {
        return {"<</Type/Outlines/First 6 0 R/Last 9 0 R/Count 3>>",
                "<</Title(Anfang)/Parent 5 0 R/Next 8 0 R/First 7 0 R/Last 7 0 R/Count -1/Dest[100 0 R/XYZ 0 742 0]>>",
                "<</Title(Mitte)/Parent 6 0 R/Dest[102 0 R/Fit]>>",
                "<</Title(Ende)/Parent 5 0 R/Prev 6 0 R/Next 9 0 R/Dest[104 0 R/XYZ 0 600 0]>>",
                "<</Title(Netz)/Parent 5 0 R/Prev 8 0 R/A<</S/URI/URI(https://example.org)>>>>"};
    }
    static DocState with(DocState st, int page, const std::function<void(PageState &)> &f)
    {
        PageState p = *st.pages[page];
        f(p);
        st.pages[page] = std::make_shared<const PageState>(p);
        return st;
    }
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("nbtest");
        QCoreApplication::setApplicationName("nbtest");
    }
    void headingsOfScript()
    {
        const DocState st = open(printedPdf(script()));
        QVERIFY(toc::startsWithPdf(st));
        QVERIFY(!toc::hasOutline(st));
        const auto l = toc::headings(st);
        QCOMPARE(names(l), (QStringList{"Zellbiologie für Anfänger @1", "1 Die Zelle @2", "  1.1 Aufbau der Zellmembran und ihre Aufgaben im Stoffwechsel @2",
                                        "  1.2 Mitochondrien @3", "2 Genetik @4", "  2.1 Vererbung @4", "Literatur @5"}));
        QVERIFY2(std::abs(l[2].y - 318) < 6, qPrintable(QString::number(l[2].y))); // Oberkante der Zeile
    }
    void headingsWithoutNumbers()
    {
        // Word: Überschriften nur an der Größe zu erkennen, „Kapitel 1“ steht über dem Titel
        const QString body = "Hier steht der ganz normale Text eines Absatzes, der über die Zeile geht.";
        QVector<QVector<Print>> p(3);
        for (int i = 0; i < 3; ++i) {
            p[i] << Print{70, 90, 20, "Kapitel " + QString::number(i + 1), true} << Print{70, 130, 24, QStringList{"Grundlagen", "Methoden", "Ausblick"}[i], true};
            for (int k = 0; k < 20; ++k)
                p[i] << Print{70, 160.0 + 14 * k, 11, body};
            p[i] << Print{70, 460, 15, QStringList{"Begriffe", "Messung", "Offene Fragen"}[i]} << Print{70, 490, 11, body}
                 << Print{70, 520, 11, "Abbildung 3: Messaufbau", true} << Print{70, 540, 30, "∑"} << Print{70, 560, 18, "VCC"};
        }
        QCOMPARE(names(toc::headings(open(printedPdf(p)))),
                 (QStringList{"Kapitel 1: Grundlagen @1", "  Begriffe @1", "Kapitel 2: Methoden @2", "  Messung @2", "Kapitel 3: Ausblick @3", "  Offene Fragen @3"}));
        // Nur fett, aber nicht größer
        for (auto &page : p) {
            page = {Print{70, 100, 11, "Einleitung " + QString(QChar('A' + int(&page - p.data()))) + "nfang", true}, Print{70, 130, 11, body}, Print{70, 144, 11, body}};
        }
        QCOMPARE(toc::headings(open(printedPdf(p))).size(), 3);
    }
    void printedTocIsSkipped()
    {
        auto p = script();
        QVector<Print> list{{70, 100, 20, "Inhaltsverzeichnis", true}};
        const char *rows[] = {"1 Die Zelle", "1.1 Aufbau", "1.2 Mitochondrien", "2 Genetik", "2.1 Vererbung"};
        for (int i = 0; i < 5; ++i)
            list << Print{70, 140.0 + 20 * i, 14, QString(rows[i]) + " . . . . . . . . . . " + QString::number(i + 2), true};
        p.insert(1, list);
        const QStringList l = names(toc::headings(open(printedPdf(p))));
        QCOMPARE(l.size(), 8);
        QCOMPARE(l[1], QString("Inhaltsverzeichnis @2"));
        QCOMPARE(l[2], QString("1 Die Zelle @3"));
    }
    void slideTitles()
    {
        const auto slide = [](const QString &title, const QStringList &points) {
            QVector<Print> p{{40, 60, 32, title}, {800, 525, 10, "Universität"}};
            for (int i = 0; i < points.size(); ++i)
                p << Print{60, 130.0 + 40 * i, 20, points[i]};
            return p;
        };
        const auto section = [](const QString &t) { return QVector<Print>{{200, 280, 40, t}, {800, 525, 10, "Universität"}}; };
        const QStringList some{"Erster Punkt mit etwas Text", "Zweiter Punkt mit etwas mehr Text"};
        QVector<QVector<Print>> p{section("Einführung in die Statistik"), slide("Ablauf", some), section("Grundlagen"), slide("Mittelwert", some), slide("Mittelwert (2)", some),
                                  slide("Streuung", some), slide("Beispiel 1/2", some), slide("Beispiel 2/2", some), section("Testen"), slide("Der t-Test und wann er", some),
                                  slide("Fehler", some), slide("Zusammenfassung", some)};
        p[9] << Print{40, 95, 32, "passt"};
        QCOMPARE(names(toc::headings(open(printedPdf(p, {960, 540})))),
                 (QStringList{"Einführung in die Statistik @1", "Ablauf @2", "Grundlagen @3", "  Mittelwert @4", "  Streuung @6", "  Beispiel @7", "Testen @9",
                              "  Der t-Test und wann er passt @10", "  Fehler @11", "  Zusammenfassung @12"}));
    }
    void nothingForNotesAndPictures()
    {
        // Notizen
        DocState st;
        for (int i = 0; i < 4; ++i)
            st.pages << withItems(blankPage(Template::Lined), {makeText("1 Große Überschrift " + QString::number(i), {60, 60, 300, 40}, 30)});
        QVERIFY(!toc::startsWithPdf(st));
        QVERIFY(toc::headings(st).isEmpty());
        QVERIFY(!toc::startsWithPdf(reopened(st)));
        // Notizen, in die später ein Skript kam
        st.pages += open(printedPdf(script())).pages;
        QVERIFY(!toc::startsWithPdf(st));
        QVERIFY(toc::headings(reopened(st)).isEmpty());
        // Ein Skript mit eigenem Deckblatt bleibt ein Skript
        DocState s = open(printedPdf(script()));
        s.pages.prepend(blankPage(Template::Blank));
        QCOMPARE(toc::headings(s).first().page, 1);
        // Neue Notiz, die mit PDF-Seiten anfängt
        DocState n;
        n.pages = s.pages.mid(1);
        QVERIFY(toc::startsWithPdf(n));
        QCOMPARE(names(toc::headings(reopened(n))), names(toc::headings(n)));
        // Eingescannt: kein Text
        QVERIFY(toc::headings(open(printedPdf(QVector<QVector<Print>>(6)))).isEmpty());
    }
    void ownOutlineWins()
    {
        DocState st = open(printedPdf(script(), {595, 842}, ownOutline()));
        QVERIFY(toc::hasOutline(st));
        QCOMPARE(names(toc::outline(st)), (QStringList{"Anfang @1", "  Mitte @2", "Ende @3"}));
        QCOMPARE(toc::outline(st)[0].y, 100.0);
        // folgt den Seiten
        st.pages.move(2, 0);
        QCOMPARE(names(toc::outline(st)), (QStringList{"Ende @1", "Anfang @2", "  Mitte @3"}));
        // gelöschte Seite: der Oberpunkt zeigt auf seinen ersten Unterpunkt
        st.pages.removeAt(1);
        QCOMPARE(names(toc::outline(st)), (QStringList{"Ende @1", "Anfang @2", "  Mitte @2"}));
        st.pages.removeAt(1);
        QCOMPARE(names(toc::outline(st)), QStringList{"Ende @1"});
        QCOMPARE(names(toc::outline(reopened(st))), QStringList{"Ende @1"});
    }
    void outlineOfInsertedPages()
    {
        // Bringt das Skript ein Verzeichnis mit, kommt das der eingefügten PDF dazu und steht auch in der Datei
        const QByteArray one = printedPdf(script(), {595, 842}, ownOutline());
        DocState st = open(one);
        const DocState other = open(printedPdf(script(), {595, 842}, ownOutline()));
        st.pages = st.pages.mid(0, 2) + QVector<PagePtr>{other.pages[2]} + st.pages.mid(2);
        const QStringList want{"Anfang @1", "  Mitte @2", "Ende @3", "Ende @4"};
        QCOMPARE(names(toc::outline(st)), want);
        const DocState again = reopened(st);
        QCOMPARE(names(toc::outline(again)), want);
        QVERIFY(std::abs(toc::outline(again)[2].y - 242) < 0.1);
        QCOMPARE(names(toc::outline(reopened(again))), want);
    }
    void marksAreStored()
    {
        for (const bool own : {false, true}) {
            DocState st = open(printedPdf(script(), {595, 842}, own ? ownOutline() : QVector<QByteArray>{}));
            st.pages << blankPage(Template::Grid);
            st = with(st, 1, [](PageState &p) { p.marked = true; p.mark = "Klausur: Übung (wichtig) – 100 %"; });
            st = with(st, 5, [](PageState &p) { p.marked = true; });
            const QByteArray pdf = writePdf(st);
            // Andere Programme sehen sie als Verzeichnis, ganz oben und vor dem Rest
            struct Doc {
                fz_context *c = fzx::ctx();
                pdf_document *d;
                explicit Doc(const QByteArray &b) : d(fzx::openMemory(c, b)) {}
                ~Doc() { pdf_drop_document(c, d); }
            } doc(pdf);
            fz_outline *o = fz_load_outline(doc.c, &doc.d->super);
            QCOMPARE(QString::fromUtf8(o->title), QString("Lesezeichen"));
            QVERIFY(o->is_open);
            QCOMPARE(QString::fromUtf8(o->down->title), QString("Klausur: Übung (wichtig) – 100 %"));
            QCOMPARE(o->down->page.page, 1);
            QCOMPARE(QString::fromUtf8(o->down->next->title), QString("Seite 6"));
            QCOMPARE(o->down->next->page.page, 5);
            QCOMPARE(bool(o->next), own);
            if (own)
                QCOMPARE(QString::fromUtf8(o->next->title), QString("Anfang"));
            fz_drop_outline(doc.c, o);
            pdf_obj *root = pdf_dict_get(doc.c, pdf_dict_get(doc.c, pdf_trailer(doc.c, doc.d), PDF_NAME(Root)), PDF_NAME(Outlines));
            QCOMPARE(pdf_dict_get_int(doc.c, root, PDF_NAME(Count)), own ? 6 : 3);

            // Motiz liest sie an der Seite, nicht als Inhalt
            DocState back = open(pdf);
            QVERIFY(back.pages[1]->marked && back.pages[5]->marked && !back.pages[0]->marked);
            QCOMPARE(back.pages[1]->mark, QString("Klausur: Übung (wichtig) – 100 %"));
            QVERIFY(back.pages[5]->mark.isEmpty() && back.pages[5]->blank);
            QCOMPARE(toc::hasOutline(back), own);
            QCOMPARE(toc::outline(back).size(), own ? 3 : 0);
            // Noch einmal gespeichert gibt es sie nicht doppelt, entfernt sind sie weg
            back = open(writePdf(back));
            QCOMPARE(toc::outline(back).size(), own ? 3 : 0);
            for (int i : {1, 5})
                back = with(back, i, [](PageState &p) { p.marked = false; });
            const QByteArray clean = writePdf(back);
            QVERIFY(!clean.contains("NBMark"));
            back = open(clean);
            QVERIFY(!back.pages[1]->marked);
            QCOMPARE(toc::outline(back).size(), own ? 3 : 0);
            Doc end(clean);
            fz_outline *left = fz_load_outline(end.c, &end.d->super);
            QCOMPARE(bool(left), own);
            fz_drop_outline(end.c, left);
        }
    }
    void marksMoveWithPages()
    {
        QTemporaryDir dir;
        Document d(open(printedPdf(script())), dir.path() + "/a.pdf");
        d.setAutosave(false);
        QSignalSpy marks(&d, &Document::marksChanged), pages(&d, &Document::structureChanged);
        d.setMark(3, true);
        d.setMark(3, true); // keine Änderung
        QCOMPARE(marks.size(), 1);
        d.setMark(3, true, "  Prüfung \n Thema ");
        QCOMPARE(d.page(3).mark, QString("Prüfung Thema"));
        QCOMPARE(pages.size(), 0);
        d.movePages({3}, 0);
        QVERIFY(d.page(0).marked && !d.page(3).marked);
        d.duplicatePages({0});
        QVERIFY(d.page(0).marked && !d.page(1).marked && d.page(1).mark.isEmpty());
        QString err;
        QVERIFY2(d.flatten({0}, &err), qPrintable(err));
        QCOMPARE(d.page(0).mark, QString("Prüfung Thema"));
        while (d.canUndo())
            d.undo();
        QVERIFY(!d.page(3).marked);
        d.redo();
        QVERIFY(d.page(3).marked && d.page(3).mark.isEmpty());
        QVERIFY(marks.size() >= 4);
        // Seite mit eigener Kopie: jede hat ihr eigenes Lesezeichen
        d.duplicatePages({3});
        d.setMark(4, true, "Kopie");
        QVERIFY(d.saveNow());
        const DocState back = open([&] { QFile f(d.path()); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }());
        QVERIFY(back.pages[3]->mark.isEmpty() && back.pages[3]->marked);
        QCOMPARE(back.pages[4]->mark, QString("Kopie"));
    }
    void linesDoNotBlockRendering()
    {
        // Gelesen wird aus einem zweiten Dokument, gestoppt wird zwischen den Seiten
        const auto src = PdfSource::open(printedPdf(script()));
        int asked = 0;
        const auto part = src->lines({0, 1, 2, 3}, [&] { return ++asked > 2; });
        QVERIFY(part[0] && part[1] && !part[2] && !part[3]);
        QMutexLocker lock(&src->mutex());
        const auto l = src->lines({3, 0});
        QVERIFY(l[0] && l[1] == part[0]);
        QCOMPARE(l[1]->lines.first().text, QString("Zellbiologie für Anfänger"));
        QVERIFY(l[1]->lines.first().bold);
        QCOMPARE(l[1]->lines.first().size, 25.0);
    }
};
QTEST_MAIN(TestToc)
#include "test_toc.moc"
