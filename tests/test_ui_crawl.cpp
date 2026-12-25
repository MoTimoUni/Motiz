// Findet Abstürze an Stellen, an die sonst kein Test denkt: tippt jeden Knopf in jedem Bildschirm an, auch in
// Menüs, Feldern und Einstellungen, und lässt danach zufällige Eingaben auf das Programm los.
#include "uihelpers.h"

#include <QRandomGenerator>

class TestUiCrawl : public QObject {
    Q_OBJECT
    using Setup = std::function<void(Ui &)>;
    QSet<QString> m_seen;
    int m_taps = 0;

    static QString label(QAbstractButton *b)
    {
        const QString t = !b->text().isEmpty() ? b->text() : !b->objectName().isEmpty() ? b->objectName() : b->accessibleName();
        return t.isEmpty() ? QString::fromLatin1(b->metaObject()->className()) : t;
    }
    // Was gerade obenauf liegt: Rückfrage oder Karte, sonst Menü oder Feld, sonst das Fenster
    static QWidget *layer(Ui &u)
    {
        if (Sheet::active())
            return Sheet::active();
        if (PopupPanel::current())
            return PopupPanel::current();
        return u.w.get();
    }
    static QVector<QAbstractButton *> buttons(QWidget *w)
    {
        QVector<QAbstractButton *> l;
        for (auto *b : w->findChildren<QAbstractButton *>())
            if (b->isVisible() && b->isEnabled())
                l << b;
        return l;
    }
    static void closeForeign()
    {
        // Druckdialog und andere Systemfenster nie bedienen, nur schließen
        if (QWidget *m = QApplication::activeModalWidget())
            m->close();
    }
    static void closeAll()
    {
        for (int i = 0; i < 6; ++i) {
            closeForeign();
            PopupPanel::closeCurrent();
            if (Sheet::active())
                QTest::keyClick(Sheet::active(), Qt::Key_Escape);
            QCoreApplication::processEvents();
        }
    }
    struct Result {
        QStringList names; // Knöpfe in der neu geöffneten Ebene
        QString sign;
    };
    Result replay(const Setup &setup, const QVector<int> &path, const QString &trace)
    {
        Ui u;
        setup(u);
        Result r;
        QPointer<QWidget> before;
        bool finished = false;
        // Über Zeitgeber statt nacheinander: Rückfragen warten in einer eigenen Schleife auf die Antwort
        std::function<void(int)> step = [&](int k) {
            QWidget *top = layer(u);
            if (k == path.size()) {
                if (k == 0 || top != before) {
                    for (auto *b : buttons(top))
                        r.names << label(b);
                    r.sign = QString::fromLatin1(top->metaObject()->className()) + r.names.join('|');
                }
                finished = true;
                closeAll();
                return;
            }
            before = top;
            const auto l = buttons(top);
            QTimer::singleShot(25, qApp, [&step, k] { step(k + 1); });
            if (path[k] >= l.size())
                return;
            QPointer<QAbstractButton> b = l[path[k]];
            if (k + 1 == path.size())
                ++m_taps;
            QTest::mouseClick(b, Qt::LeftButton, {}, b->rect().center());
        };
        fprintf(stderr, "Antippen: %s\n", qPrintable(trace)); // letzte Zeile vor einem Absturz
        step(0);
        if (!QTest::qWaitFor([&] { return finished; }, 5000))
            qWarning("hängt: %s", qPrintable(trace));
        closeAll();
        return r;
    }
    void explore(const Setup &setup, const QVector<int> &path, const QString &trace, int depth)
    {
        const Result r = replay(setup, path, trace);
        if (r.names.isEmpty() || depth == 0 || m_seen.contains(r.sign))
            return;
        m_seen << r.sign;
        for (int i = 0; i < r.names.size(); ++i)
            explore(setup, path + QVector<int>{i}, trace + " > " + r.names[i].simplified(), depth - 1);
    }
    static void document(Ui &u)
    {
        u.open(foreignPdf(3));
        u.drag({100, 100}, {200, 120}); // mit der Maus: nach dem Stift wären Eingaben kurz gesperrt
    }
    static void endless(Ui &u)
    {
        u.w->newEndless();
        QTest::qWait(30);
        u.drag({-100, -100}, {100, 20});
    }

private slots:
    void initTestCase()
    {
        // Nichts Echtes starten: weder Browser noch rclone
        const QString bin = sys::home() + "/bin";
        QDir().mkpath(bin);
        for (const char *n : {"rclone", "xdg-open"}) {
            const QString p = fakeProgram(bin + "/" + n, "echo \"didn't find section in config file\" >&2\nexit 1\n",
                                          "echo didn't find section in config file 1>&2\r\nexit 1\r\n");
            QVERIFY(!p.isEmpty());
            if (n[0] == 'r')
                qputenv("NB_RCLONE", p.toUtf8());
        }
        qputenv("PATH", bin.toUtf8() + QDir::listSeparator().toLatin1() + qgetenv("PATH"));
    }
    void init()
    {
        m_seen.clear();
        m_taps = 0;
    }
    void cleanup()
    {
        if (m_taps)
            qInfo("%d Knöpfe angetippt", m_taps);
    }
    void startPage()
    {
        explore([](Ui &) {}, {}, "Start", 2);
        QVERIFY(m_taps > 15);
    }
    void plusMenu()
    {
        // Der Absturz vom ersten Tag auf dem Surface
        for (const bool doc : {false, true}) {
            Ui u;
            if (doc)
                u.note();
            const int n = u.w->documentCount();
            QTest::mouseClick(u.find("btn-plus"), Qt::LeftButton);
            auto *m = qobject_cast<Menu *>(PopupPanel::current());
            QVERIFY(m);
            QTest::mouseClick(m->row("Neue Notiz"), Qt::LeftButton);
            QTRY_COMPARE(u.w->documentCount(), n + 1);
        }
    }
    void documentButtons()
    {
        explore(document, {}, "Dokument", 1);
        QVERIFY(m_taps > 20);
        explore(endless, {}, "Infinity", 1);
        QVERIFY(m_taps > 40);
    }
    void documentMenus_data()
    {
        QTest::addColumn<QString>("button");
        QTest::addColumn<bool>("wide");
        for (const char *b : {"btn-menu", "btn-status", "btn-insert", "btn-plus", "pill-page", "pill-zoom"})
            QTest::newRow(b) << b << false;
        for (const char *b : {"btn-menu", "btn-insert", "pill-zoom"})
            QTest::addRow("Infinity %s", b) << b << true;
    }
    void documentMenus()
    {
        QFETCH(QString, button);
        QFETCH(bool, wide);
        explore([=](Ui &u) {
            wide ? endless(u) : document(u);
            QTest::mouseClick(u.w->findChild<QWidget *>(button), Qt::LeftButton);
        }, {}, "Dokument > " + button, 2);
        QVERIFY(m_taps > 0);
    }
    void toolPanels_data()
    {
        QTest::addColumn<int>("tool");
        for (const Tool t : {Tool::Pen, Tool::Eraser, Tool::Select, Tool::Shape, Tool::Text, Tool::TextMark})
            QTest::addRow("%d", int(t)) << int(t);
    }
    void toolPanels()
    {
        QFETCH(int, tool);
        explore([=](Ui &u) {
            document(u);
            u.t()->setTool(Tool(tool));
            const char *name = Tool(tool) == Tool::Eraser ? "btn-eraser" : Tool(tool) == Tool::Select ? "btn-select" : Tool(tool) == Tool::Shape ? "btn-shapes"
                               : Tool(tool) == Tool::Text ? "btn-text" : Tool(tool) == Tool::TextMark ? "btn-mark" : nullptr;
            if (name) {
                QTest::mouseClick(u.find(name), Qt::LeftButton);
            } else {
                auto *tray = u.w->findChild<PenTray *>();
                QTest::mouseClick(tray, Qt::LeftButton, {}, tray->penRect(u.t()->penIndex()).center());
            }
        }, {}, QStringLiteral("Werkzeug %1").arg(tool), 2);
    }
    void selection()
    {
        explore([](Ui &u) {
            document(u);
            u.t()->setTool(Tool::Select);
            u.c()->selectAll();
        }, {}, "Auswahl", 2);
        explore([](Ui &u) {
            endless(u);
            u.t()->setTool(Tool::Select);
            u.c()->selectAll();
            QTest::qWait(30);
        }, {}, "Auswahl in Infinity", 2);
    }
    void settingsPages_data()
    {
        QTest::addColumn<int>("page");
        for (int i = 0; i < 4; ++i)
            QTest::addRow("%d", i) << i;
    }
    void settingsPages()
    {
        QFETCH(int, page);
        explore([=](Ui &u) { u.w->openSettings(Settings::Page(page)); }, {}, QStringLiteral("Einstellungen %1").arg(page), 2);
        QVERIFY(m_taps > 0);
    }
    void contentsAndSearch()
    {
        explore([](Ui &u) {
            u.open(printedPdf(script()));
            u.d()->setMark(1, true);
            u.w->findChild<Sidebar *>()->showContents();
        }, {}, "Inhalt", 1);
        explore([](Ui &u) {
            u.w->findChild<StartPage *>()->searchField()->setText("n");
        }, {}, "Suche", 1);
        QVERIFY(m_taps > 30);
    }
    void overview()
    {
        explore([](Ui &u) {
            document(u);
            u.w->showOverview();
        }, {}, "Übersicht", 2);
    }
    void overviewFollowsPages()
    {
        // Rückgängig bei offener Übersicht: der Rechtsklick traf eine Seite, die es nicht mehr gab
        Ui u;
        document(u);
        u.w->showOverview();
        PageGrid *g = u.w->m_overview->grid();
        QTest::mouseClick(u.find("over-duplicate"), Qt::LeftButton);
        QCOMPARE(u.d()->pageCount(), 4);
        QVERIFY(!g->pageRect(3).isEmpty());
        const QPoint gone = g->pageRect(3).center();
        u.d()->undo();
        QCOMPARE(u.d()->pageCount(), 3);
        QVERIFY(g->pageRect(3).isEmpty());
        QContextMenuEvent e(QContextMenuEvent::Mouse, gone, g->mapToGlobal(gone));
        QApplication::sendEvent(g, &e);
        QVERIFY(!g->selecting());
    }
    void monkey_data()
    {
        QTest::addColumn<int>("seed");
        QTest::addColumn<bool>("wide");
        const int n = std::max(1, qEnvironmentVariableIntValue("NB_MONKEYS") ? qEnvironmentVariableIntValue("NB_MONKEYS") : 4);
        const int first = qEnvironmentVariableIntValue("NB_SEED");
        for (int i = 0; i < n; ++i)
            QTest::addRow("%d", first + i) << first + i << false;
        for (int i = 0; i < n; ++i)
            QTest::addRow("Infinity %d", first + i) << first + i << true;
    }
    void monkey()
    {
        QFETCH(int, seed);
        QFETCH(bool, wide);
        Ui u;
        wide ? endless(u) : document(u);
        QRandomGenerator rnd(seed);
        int steps = 0;
        const auto rand = [&](int n) { return int(rnd.bounded(std::max(1, n))); };
        const auto point = [&] { return QPoint(rand(u.w->width()), rand(u.w->height())); };
        QObject alive;
        std::function<void()> act = [&] {
            if (steps >= 700) {
                // Der letzte Schritt kann eine Rückfrage geöffnet haben, die noch auf Antwort wartet
                if (Sheet::active() || QApplication::activeModalWidget()) {
                    for (int i = 0; i < u.w->documentCount(); ++i)
                        if (u.d() && u.d()->saveState() == Document::Failed)
                            fprintf(stderr, "  Nicht gespeichert: %s, %s\n", qPrintable(u.d()->path()), qPrintable(u.d()->saveError()));
                    closeAll();
                    QTimer::singleShot(20, &alive, [&] { act(); });
                }
                return;
            }
            ++steps;
            // zuerst den nächsten Schritt bestellen: dieser hier kann in einer Rückfrage stecken bleiben
            QTimer::singleShot(3, &alive, [&] { act(); });
            if (QApplication::activeModalWidget())
                return closeForeign();
            if (!u.w->isVisible())
                u.w->show();
            if (u.w->documentCount() == 0 && rand(3) == 0)
                return u.note();
            const int what = rand(100);
            const QPoint a = point(), b = point();
            if (wide && u.d() && u.d()->endless() && rand(4) == 0) { // weit hinein und hinaus
                const int by = rand(2) ? 120 : -120;
                for (int i = rand(30); i >= 0; --i) {
                    QWheelEvent e(u.c()->mapFrom(u.w.get(), a), u.w->mapToGlobal(a), {}, {0, by}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                    QApplication::sendEvent(u.c(), &e);
                }
            }
            fprintf(stderr, "Schritt %d: Art %d bei %d,%d nach %d,%d\n", steps, what, a.x(), a.y(), b.x(), b.y());
            QWindow *win = u.w->windowHandle();
            if (what < 45) { // ein Knopf, damit nicht alles ins Leere geht
                const auto l = buttons(layer(u));
                if (!l.isEmpty()) {
                    QAbstractButton *x = l[rand(l.size())];
                    fprintf(stderr, "  Knopf %s\n", qPrintable(label(x)));
                    QTest::mouseClick(win, Qt::LeftButton, {}, x->mapTo(u.w.get(), x->rect().center()));
                    if (u.d() && u.d()->saveState() == Document::Failed)
                        fprintf(stderr, "  Speichern schlug fehl: %s, %s\n", qPrintable(u.d()->path()), qPrintable(u.d()->saveError()));
                }
            } else if (what < 60) {
                QTest::mouseClick(win, rand(6) ? Qt::LeftButton : Qt::RightButton, {}, a);
            } else if (what < 70) {
                QTest::mousePress(win, Qt::LeftButton, {}, a);
                for (int i = 1; i <= 6; ++i)
                    QTest::mouseMove(win, a + (b - a) * i / 6);
                QTest::mouseRelease(win, Qt::LeftButton, {}, b);
            } else if (what < 85) {
                const int fingers = 1 + rand(3);
                { auto e = QTest::touchEvent(win, Ui::finger()); for (int f = 0; f < fingers; ++f) e.press(f, a + QPoint(60 * f, 0)); }
                for (int i = 1; i <= 5; ++i) {
                    auto e = QTest::touchEvent(win, Ui::finger());
                    for (int f = 0; f < fingers; ++f)
                        e.move(f, a + QPoint(60 * f, 0) + (b - a) * i * (f + 1) / 10);
                }
                { auto e = QTest::touchEvent(win, Ui::finger()); for (int f = 0; f < fingers; ++f) e.release(f, a + QPoint(60 * f, 0) + (b - a) * (f + 1) / 2); }
            } else if (what < 94) {
                if (u.c()->isVisible() && u.d() && layer(u) == u.w.get()) {
                    const QPointF p(rand(u.c()->width()), rand(u.c()->height())), q(rand(u.c()->width()), rand(u.c()->height()));
                    const bool er = rand(5) == 0;
                    u.penEvent(QEvent::TabletPress, p, 0.5, er);
                    for (int i = 1; i <= 12; ++i)
                        u.penEvent(QEvent::TabletMove, p + (q - p) * i / 12, 0.5, er);
                    u.penEvent(QEvent::TabletRelease, q, 0, er);
                }
            } else if (what < 98) {
                static const Qt::Key keys[] = {Qt::Key_Escape, Qt::Key_Delete, Qt::Key_Return, Qt::Key_A, Qt::Key_P, Qt::Key_E, Qt::Key_L, Qt::Key_T, Qt::Key_1};
                QTest::keyClick(win, keys[rand(9)], rand(3) ? Qt::NoModifier : Qt::ControlModifier);
            } else {
                u.w->resize(420 + rand(1100), 420 + rand(800));
            }
        };
        act();
        QTRY_VERIFY_WITH_TIMEOUT(steps >= 700, 80000);
        closeAll();
    }
};
UI_TEST_MAIN(TestUiCrawl)
#include "test_ui_crawl.moc"
