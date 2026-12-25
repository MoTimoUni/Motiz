// Lesezeichen, Inhaltsverzeichnis und die Suche in allen Dateien, bedient mit Finger und Tastatur.
#include "uihelpers.h"

#include "ui/Contents.h"
#include "ui/FileSearch.h"
#include "ui/Keyboard.h"

class TestUiFind : public QObject {
    Q_OBJECT
    static QStringList rows(ContentList *l)
    {
        QStringList r;
        const auto walk = [&](auto &&self, QTreeWidgetItem *it, int depth) -> void {
            if (!it->isHidden())
                r << QString(depth * 2, u' ') + it->text(0);
            for (int i = 0; i < it->childCount(); ++i)
                self(self, it->child(i), depth + 1);
        };
        for (int i = 0; i < l->topLevelItemCount(); ++i)
            walk(walk, l->topLevelItem(i), 0);
        return r;
    }
    static QTreeWidgetItem *row(ContentList *l, const QString &text)
    {
        const auto f = l->findItems(text, Qt::MatchExactly | Qt::MatchRecursive);
        return f.isEmpty() ? nullptr : f.first();
    }
    static QPoint in(Ui &u, QWidget *w, const QPoint &p) { return w->mapTo(u.w.get(), p); }
    static Contents *openContents(Ui &u)
    {
        u.w->findChild<Sidebar *>()->showContents();
        QTest::qWait(30);
        return u.w->findChild<Contents *>();
    }
    static bool choose(Ui &u, const QString &text)
    {
        auto *m = qobject_cast<Menu *>(PopupPanel::current());
        if (!m || !m->row(text))
            return false;
        u.touchTap(u.mid(m->row(text)));
        QTest::qWait(20);
        return true;
    }
    static void put(const QString &name, const QByteArray &data)
    {
        const QString p = paths::library() + "/" + name;
        QDir().mkpath(QFileInfo(p).path());
        QFile f(p);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
private slots:
    void contentsOfScript()
    {
        Ui u;
        QVERIFY(u.open(printedPdf(script())));
        Contents *c = openContents(u);
        QTRY_VERIFY(!c->searching());
        const QStringList want{"Zellbiologie für Anfänger", "1 Die Zelle", "  1.1 Aufbau der Zellmembran und ihre Aufgaben im Stoffwechsel", "  1.2 Mitochondrien",
                               "2 Genetik", "  2.1 Vererbung", "Literatur"};
        QCOMPARE(rows(c->list()), want);
        u.shot("inhalt");
        // Antippen springt hin, und die Liste zeigt, wo man ist
        u.touchTap(in(u, c->list(), c->list()->rowRect(row(c->list(), "2.1 Vererbung")).center() - QPoint(40, 0)));
        QTRY_COMPARE(u.c()->currentPage(), 3);
        const double top = u.at({70, 420}, 3).y();
        QVERIFY2(top > -40 && top < 160, qPrintable(QString::number(top)));
        // Die Seitenvorschau ist beim Zurückwechseln an derselben Stelle
        auto *side = u.w->findChild<Sidebar *>();
        side->openTab(0);
        QTest::qWait(30);
        QVERIFY(side->grid()->rect().contains(side->grid()->pageRect(3).center()));
        side->showContents();
        // Seite davor: Das Verzeichnis zählt mit
        u.d()->insertPages(0, {blankPage(Template::Lined)});
        QTRY_COMPARE(c->toc().last().page, 5);
        QCOMPARE(rows(c->list()), want);
        // Zuklappen am Pfeil
        QTreeWidgetItem *one = row(c->list(), "1 Die Zelle");
        const QRect r = c->list()->rowRect(one);
        u.touchTap(in(u, c->list(), QPoint(r.right() - 12, r.center().y())));
        QTRY_VERIFY(!one->isExpanded());
        const int page = u.c()->currentPage();
        QCOMPARE(u.c()->currentPage(), page);
    }
    void foldTheBar()
    {
        Ui u;
        auto *s = u.w->findChild<StartPage *>();
        QWidget *b = u.find("btn-sidebar"), *grid = s->grid(), *clock = u.find("nav-0");
        QVERIFY(b->isVisible());
        const int before = grid->mapTo(u.w.get(), QPoint()).x();
        const QPoint icon = clock->mapTo(u.w.get(), QPoint());
        u.touchTap(u.mid(b));
        QTRY_VERIFY(!s->railOpen());
        QTRY_VERIFY(grid->mapTo(u.w.get(), QPoint()).x() < before - 100);
        QCOMPARE(clock->mapTo(u.w.get(), QPoint()), icon); // die Symbole springen nicht
        u.shot("leiste-zu-start");
        // eingeklappt weiter bedienbar
        u.touchTap(u.mid(u.find("nav-1")));
        QCOMPARE(QSettings().value("start/tab").toInt(), 1);
        // Neben dem Papier: eigener Zustand, derselbe Knopf
        QVERIFY(u.open(printedPdf(script())));
        auto *side = u.w->findChild<Sidebar *>();
        QVERIFY(side->isVisible() && b->isVisible());
        u.touchTap(u.mid(b));
        QTRY_VERIFY(!side->isVisible());
        u.shot("leiste-zu");
        QCOMPARE(QSettings().value("sidebar").toBool(), false);
        // Vollbild und zurück klappt nichts auf, die Suche schon
        u.w->trigger("focus");
        u.w->trigger("focus");
        QVERIFY(!side->isVisible());
        u.w->trigger("search");
        QVERIFY(side->isVisible());
        u.touchTap(u.mid(b));
        QTRY_VERIFY(!side->isVisible());
        u.touchTap(u.mid(b));
        QTRY_VERIFY(side->isVisible());
        u.w->showStart();
        QVERIFY(!s->railOpen());
        u.touchTap(u.mid(b));
        QTRY_VERIFY(s->railOpen());
        QCOMPARE(grid->mapTo(u.w.get(), QPoint()).x(), before);
        // Hochformat: Die Leiste steht oben, da gibt es nichts einzuklappen
        u.w->resize(720, 900);
        QTRY_VERIFY(!b->isVisible());
    }
    void noContentsForNotes()
    {
        Ui u;
        u.note();
        Contents *c = openContents(u);
        QVERIFY(!c->searching());
        QCOMPARE(rows(c->list()), QStringList{"Merke dir oben Seiten, die du oft brauchst."});
        // Eingescannt
        QVERIFY(u.open(printedPdf(QVector<QVector<Print>>(3)), "scan.pdf"));
        QTRY_VERIFY(!c->searching());
        QVERIFY(c->toc().isEmpty());
        // Zurück zum anderen Dokument
        QVERIFY(u.open(printedPdf(script()), "skript.pdf"));
        QTRY_COMPARE(c->toc().size(), 7);
        u.w->openPath(u.dir.path() + "/scan.pdf");
        QTRY_VERIFY(!c->searching());
        QVERIFY(c->toc().isEmpty());
    }
    void marksWithOneTap()
    {
        Ui u;
        QVERIFY(u.open(printedPdf(script())));
        Contents *c = openContents(u);
        u.c()->goToPage(2);
        u.touchTap(u.mid(u.find("side-mark")));
        QTRY_VERIFY(u.d()->page(2).marked);
        QVERIFY(rows(c->list()).contains("Seite 3"));
        QCOMPARE(rows(c->list()).first(), QString("Lesezeichen"));
        u.c()->goToPage(4);
        u.w->trigger("bookmark");
        QVERIFY(u.d()->page(4).marked);
        // Umbenennen über „⋯“
        QTreeWidgetItem *it = row(c->list(), "Seite 5");
        QVERIFY(it);
        u.touchTap(in(u, c->list(), c->moreRect(it).center()));
        QVERIFY(choose(u, "Umbenennen"));
        QVERIFY(Sheet::active());
        QTest::keyClicks(Sheet::active()->findChild<QLineEdit *>(), "Quellen");
        u.touchTap(u.mid(Sheet::active()->findChild<QWidget *>("sheet-ok")));
        QTRY_COMPARE(u.d()->page(4).mark, QString("Quellen"));
        QVERIFY(row(c->list(), "Quellen"));
        QTRY_VERIFY(!c->searching());
        QCOMPARE(c->findChild<QTreeWidget *>()->findItems("Literatur", Qt::MatchExactly).first()->data(0, Qt::UserRole + 3).toBool(), true); // hier ist man
        u.shot("lesezeichen");
        // Antippen springt
        u.touchTap(in(u, c->list(), c->list()->rowRect(row(c->list(), "Seite 3")).center() - QPoint(30, 0)));
        QTRY_COMPARE(u.c()->currentPage(), 2);
        // Halten: Menü
        u.touchTap(in(u, c->list(), c->list()->rowRect(row(c->list(), "Seite 3")).center() - QPoint(30, 0)), 650);
        QVERIFY(choose(u, "Entfernen"));
        QVERIFY(!u.d()->page(2).marked);
        u.w->trigger("undo");
        QVERIFY(u.d()->page(2).marked);
        QVERIFY(row(c->list(), "Seite 3"));
        // wandert mit
        u.d()->movePages({2}, 0);
        QVERIFY(row(c->list(), "Seite 1"));
        // steht in der Datei
        QVERIFY(u.d()->saveNow());
        const auto back = PdfSource::open(fileBytes(u.d()->path()));
        QVERIFY(back->info(0).marked && back->info(4).marked);
        QCOMPARE(back->info(4).mark, QString("Quellen"));
    }
    void marksFromPagePanel()
    {
        Ui u;
        QVERIFY(u.open(printedPdf(script())));
        u.c()->goToPage(1);
        QTest::mouseClick(u.find("pill-page"), Qt::LeftButton);
        QVERIFY(!u.find("jump-marks")->isEnabled());
        u.shot("seitenfeld");
        QTest::mouseClick(u.find("jump-mark"), Qt::LeftButton);
        QVERIFY(u.d()->page(1).marked);
        QVERIFY(u.find("jump-marks")->isEnabled());
        u.c()->goToPage(4);
        QTest::mouseClick(u.find("jump-marks"), Qt::LeftButton);
        QVERIFY(choose(u, "Seite 2"));
        QCOMPARE(u.c()->currentPage(), 1);
        // Mehrere Seiten auf einmal
        PageGrid *g = u.w->findChild<Sidebar *>()->grid();
        g->selectAll();
        QTest::mouseClick(u.find("side-more"), Qt::LeftButton);
        QVERIFY(choose(u, "Lesezeichen setzen"));
        for (int i = 0; i < 5; ++i)
            QVERIFY(u.d()->page(i).marked);
        u.shot("lesezeichen-seiten");
        QTest::mouseClick(u.find("side-more"), Qt::LeftButton);
        QVERIFY(choose(u, "Lesezeichen entfernen"));
        for (int i = 0; i < 5; ++i)
            QVERIFY(!u.d()->page(i).marked);
        u.w->trigger("undo");
        QVERIFY(u.d()->page(0).marked);
    }
    void searchAllFiles()
    {
        Ui u;
        put("Biologie/Skript Genetik.pdf", printedPdf(script()));
        put("Folien.pdf", printedPdf({{Print{40, 60, 30, "Allele und Vererbung"}}, {Print{40, 60, 30, "Mendel"}}}, {960, 540}));
        DocState st;
        st.pages << withItems(blankPage(Template::Lined), {makeText("Vererbung wiederholen!", {60, 60, 300, 40})});
        put("Notiz Genetik.pdf", writePdf(st));
        u.w->showStart();
        auto *s = u.w->findChild<StartPage *>();
        QVERIFY(s->grid()->isVisible() || s->grid()->count() == 0);
        QTest::mouseClick(s->searchField(), Qt::LeftButton);
        QTest::keyClicks(s->searchField(), "vererbung");
        FileSearch *f = s->results();
        QTRY_VERIFY(f->isVisible() && !f->running() && !f->rows().isEmpty());
        u.shot("suche-alle");
        const QStringList r = f->rows();
        QVERIFY2(r.contains("Skript Genetik") && r.contains("Folien") && r.contains("Notiz Genetik"), qPrintable(r.join('\n')));
        QVERIFY2(r.contains("  S. 4 … wird durch 2.1 Vererbung Satz 2.1. Allele") || r.filter("2.1 Vererbung").size() == 1, qPrintable(r.join('\n')));
        QVERIFY(f->info().contains("in 3 Dateien"));
        QVERIFY(!u.find("open-pdf")->isVisible() && !s->grid()->isVisible());
        // Genau diese Stelle öffnen
        HitList *l = f->list();
        const auto tap = [&](const QString &what) {
            for (int i = 0; i < l->model()->rowCount(); ++i)
                if (f->rows()[i].contains(what))
                    return u.touchTap(in(u, l, l->rowRect(l->model()->index(i, 0)).center())), true;
            return false;
        };
        QTest::qWait(30);
        QVERIFY(tap("2.1 Vererbung"));
        QTRY_COMPARE(u.w->documentCount(), 1);
        QCOMPARE(u.d()->title(), QString("Skript Genetik"));
        QTRY_COMPARE(u.c()->currentPage(), 3);
        auto *res = u.w->findChild<Sidebar *>()->findChild<QListWidget *>();
        QTRY_COMPARE(res->count(), 1);
        QCOMPARE(res->currentRow(), 0);
        u.shot("suche-treffer");
        // Zurück: Das Ergebnis steht noch da, eine offene Datei wird nur gezeigt
        u.w->showStart();
        QCOMPARE(f->rows(), r);
        QTest::qWait(30);
        QVERIFY(tap("Allele und Vererbung"));
        QTRY_COMPARE(u.w->documentCount(), 2);
        u.w->showStart();
        QTest::qWait(30);
        QVERIFY(tap("2.1 Vererbung"));
        QTRY_COMPARE(u.d()->title(), QString("Skript Genetik"));
        QCOMPARE(u.w->documentCount(), 2);
        // Suche beenden
        u.w->showStart();
        u.touchTap(u.mid(u.find("search-end")));
        QTRY_VERIFY(!f->isVisible());
        QVERIFY(s->grid()->isVisible() && u.find("open-pdf")->isVisible());
    }
    void resultsAboveKeyboard()
    {
        Ui u;
        for (int i = 0; i < 12; ++i)
            put("Skript " + QString::number(i) + ".pdf", printedPdf({{Print{50, 100, 12, "Zellkern " + QString::number(i)}}}));
        u.w->showStart();
        auto *s = u.w->findChild<StartPage *>();
        FileSearch *f = s->results();
        const auto bottom = [&] { return f->list()->mapTo(u.w.get(), QPoint(0, f->list()->height())).y(); };
        u.touchTap(u.mid(s->searchField()));
        QTRY_VERIFY(Keyboard::height() > 0);
        const int free = u.w->height() - Keyboard::height();
        Keyboard *k = Keyboard::widget();
        for (QChar c : QString("zellkern"))
            u.touchTap(in(u, k, k->keyCenter(QString(c)).toPoint()));
        QTRY_VERIFY(!f->running() && f->rows().size() == 24);
        QVERIFY2(bottom() <= free + 1, qPrintable(QStringLiteral("%1 > %2").arg(bottom()).arg(free)));
        u.shot("suche-tastatur");
        // Letzten Treffer hervorholen und antippen
        f->list()->scrollToBottom();
        QTest::qWait(30);
        const QModelIndex last = f->list()->model()->index(23, 0);
        u.touchTap(in(u, f->list(), f->list()->rowRect(last).center()));
        QTRY_COMPARE(u.w->documentCount(), 1);
        QTRY_COMPARE(Keyboard::height(), 0);
    }
    void nthHitOnPage()
    {
        Ui u;
        QVector<Print> p;
        for (int i = 0; i < 5; ++i)
            p << Print{50, 100.0 + 120 * i, 12, "Enzym Nummer " + QString::number(i + 1)};
        put("Enzyme.pdf", printedPdf({p, p}));
        u.w->showStart();
        auto *s = u.w->findChild<StartPage *>();
        s->searchField()->setText("Enzym Nummer");
        FileSearch *f = s->results();
        QTRY_VERIFY(!f->running() && f->rows().size() == 5); // Datei, drei Stellen, „weitere“
        HitList *l = f->list();
        QTest::qWait(30);
        u.touchTap(in(u, l, l->rowRect(l->model()->index(4, 0)).center()));
        QTRY_COMPARE(f->rows().size(), 11);
        QTest::qWait(30);
        l->scrollTo(l->model()->index(9, 0));
        QTest::qWait(30);
        u.touchTap(in(u, l, l->rowRect(l->model()->index(9, 0)).center())); // Seite 2, vierter Treffer
        QTRY_COMPARE(u.w->documentCount(), 1);
        auto *res = u.w->findChild<Sidebar *>()->findChild<QListWidget *>();
        QTRY_COMPARE(res->count(), 10);
        QCOMPARE(res->currentRow(), 8);
    }
    void menusAndFoldersInSearch()
    {
        Ui u;
        put("Chemie/Säuren.pdf", printedPdf({{Print{50, 100, 12, "Essig"}}}));
        put("Chemieblatt.pdf", printedPdf({{Print{50, 100, 12, "Basen"}}}));
        u.w->showStart();
        auto *s = u.w->findChild<StartPage *>();
        s->searchField()->setText("Chemie");
        FileSearch *f = s->results();
        QTRY_VERIFY(!f->running() && f->rows().size() == 2);
        QCOMPARE(f->rows(), (QStringList{"Chemie", "Chemieblatt"}));
        u.shot("suche-namen");
        // Umbenennen: Das Ergebnis zieht nach
        HitList *l = f->list();
        QTest::qWait(30);
        u.touchTap(in(u, l, l->rowRect(l->model()->index(1, 0)).center()), 650);
        QVERIFY(choose(u, "Umbenennen"));
        auto *e = Sheet::active()->findChild<QLineEdit *>();
        e->setText("Chemie Übung");
        u.touchTap(u.mid(Sheet::active()->findChild<QWidget *>("sheet-ok")));
        QTRY_COMPARE(f->rows().value(1), QString("Chemie Übung")); // zwischendurch ist die Liste leer
        // Ordner öffnen beendet die Suche
        QTRY_VERIFY(!f->running());
        QTest::qWait(30);
        u.touchTap(in(u, l, l->rowRect(l->model()->index(0, 0)).center()));
        QTRY_VERIFY(!f->isVisible());
        QCOMPARE(s->grid()->count(), 1);
        QCOMPARE(QFileInfo(s->grid()->path(0)).fileName(), QString("Säuren.pdf"));
        // Reiter wechseln beendet sie auch
        s->searchField()->setText("nichts davon");
        QTRY_VERIFY(f->info().startsWith("Nichts gefunden."));
        s->setTab(0);
        QVERIFY(!f->isVisible() && s->searchField()->text().isEmpty());
    }
};
UI_TEST_MAIN(TestUiFind)
#include "test_ui_find.moc"
