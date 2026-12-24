// Englische Oberfläche: Nirgends steht noch deutscher Text, und alles passt auf seine Knöpfe.
#include "uihelpers.h"

#include "core/Language.h"
#include "ui/Files.h"
#include "ui/Keyboard.h"

class TestUiLanguage : public QObject {
    Q_OBJECT
    QHash<QString, QString> m_words; // deutsch -> englisch, wo sich beides unterscheidet
    QStringList m_german;
    void check(const QWidget *root, const QString &where)
    {
        QList<const QWidget *> all{root};
        for (const QWidget *w : root->findChildren<QWidget *>())
            all << w;
        for (const QWidget *w : all) {
            QStringList texts{w->toolTip(), w->accessibleName(), w->windowTitle()};
            if (auto *l = qobject_cast<const QLabel *>(w))
                texts << l->text();
            if (auto *b = qobject_cast<const QAbstractButton *>(w))
                texts << b->text();
            if (auto *e = qobject_cast<const QLineEdit *>(w))
                texts << e->placeholderText();
            if (auto *s = qobject_cast<const Segments *>(w))
                texts << s->names();
            for (const QString &t : texts)
                if (m_words.contains(t) || t.contains(QRegularExpression("[äöüßÄÖÜ„]")))
                    m_german << where + ": " + t;
        }
    }
private slots:
    void initTestCase()
    {
        QFile f(NB_SOURCE "/src/core/English.inc");
        QVERIFY(f.open(QIODevice::ReadOnly));
        static const QRegularExpression entry("T\\(\"((?:[^\"\\\\]|\\\\.)*)\",\\s*\"((?:[^\"\\\\]|\\\\.)*)\"\\)");
        QSet<QString> english;
        for (auto it = entry.globalMatch(QString::fromUtf8(f.readAll())); it.hasNext();) {
            const auto m = it.next();
            m_words.insert(m.captured(1).section('|', -1), m.captured(2));
            english << m.captured(2);
        }
        QVERIFY(m_words.size() > 400);
        for (const QString &w : english) // „Text“ oder „Marker“ gibt es in beiden Sprachen
            m_words.remove(w);
        lang::use(true);
    }
    void cleanupTestCase() { lang::use(false); }
    void nothingGerman()
    {
        Ui u({1440, 960});
        check(u.w.get(), "Startseite");
        u.shot("en-start");
        u.note(Template::Grid);
        u.d()->addItems(0, {makeStroke(PenKind::Ballpoint, {80, 200}, Qt::black, 1.5), makeShape(ShapeKind::Rect, {100, 300, 180, 90}, Qt::blue),
                            makeTable({100, 450, 300, 90}, 3, 3)});
        check(u.w.get(), "Fenster");
        u.shot("en-fenster");
        u.t()->setTool(Tool::Select);
        for (int i = 0; i < 3; ++i) {
            u.c()->select(0, {u.d()->page(0).items[i]});
            QTest::qWait(30);
            check(u.w.get(), QStringLiteral("Auswahl %1").arg(i));
            u.shot(QStringLiteral("en-auswahl-%1").arg(i));
        }
        u.c()->clearSelection();
        int n = 0;
        for (PopupPanel *p : u.w->findChildren<PopupPanel *>()) {
            p->popup(u.find("btn-shapes"));
            QTest::qWait(30);
            check(p, p->metaObject()->className());
            u.shot(QStringLiteral("en-feld-%1-%2").arg(n++).arg(p->metaObject()->className()), p);
        }
        PopupPanel::closeCurrent();
        for (const char *b : {"btn-insert", "btn-menu", "btn-new"}) {
            if (!u.find(b))
                continue;
            QTest::mouseClick(u.find(b), Qt::LeftButton);
            QTest::qWait(30);
            check(u.w.get(), b);
            u.shot(QStringLiteral("en-%1").arg(b));
            PopupPanel::closeCurrent();
        }
        u.w->trigger("overview");
        check(u.w.get(), "Übersicht");
        u.shot("en-uebersicht");
        QVERIFY2(m_german.isEmpty(), qPrintable(m_german.join('\n')));
    }
    void settingsAndSheets()
    {
        Ui u({1280, 960});
        u.note();
        auto *s = new Settings(u.t(), u.w->findChild<SyncService *>(), u.w->updater(), u.w.get());
        s->open();
        for (int i = 0; i < 4; ++i) {
            s->showPage(Settings::Page(i));
            QTest::qWait(30);
            check(s, QStringLiteral("Einstellungen %1").arg(i));
            u.shot(QStringLiteral("en-einstellungen-%1").arg(i));
        }
        // Sprache umstellen: gemerkt für den nächsten Start
        s->showPage(Settings::Look);
        auto *l = s->findChild<Segments *>("language");
        QVERIFY(l);
        QCOMPARE(l->value(), 0);
        QTest::mouseClick(l, Qt::LeftButton, {}, l->segment(1).center());
        QCOMPARE(lang::chosen(), QString("de"));
        s->done();
        const auto src = PdfSource::open(foreignPdf(5));
        auto *p = PagePicker::choose(u.w.get(), "Which pages?", src, true, [](const QVector<int> &, int) {});
        QTest::qWait(300);
        check(p, "Seitenwahl");
        u.shot("en-seiten");
        p->done();
        auto *f = FilePicker::choose(u.w.get(), FilePicker::Pdf, "Open PDF", u.dir.path(), [](const QString &) {});
        QTest::qWait(300);
        check(f, "Dateiauswahl");
        u.shot("en-dateien");
        f->done();
        QVERIFY2(m_german.isEmpty(), qPrintable(m_german.join('\n')));
    }
    void keyboardIsEnglish()
    {
        Ui u({1280, 860});
        Sheet::ask(u.w.get(), "Rename", {}, "", "Rename", [](const QString &) {});
        auto *k = Keyboard::widget();
        k->popup();
        const auto type = [&](const QString &key) {
            const QPointF p = k->keyCenter(key);
            QVERIFY2(p.x() > 0, qPrintable(key));
            QTest::mouseClick(k, Qt::LeftButton, {}, p.toPoint());
        };
        for (const char *c : {"shift", "Y", "e", "s", "'", ";", "/", "shift", "?", "shift", "@"})
            type(c);
        auto *e = qobject_cast<QLineEdit *>(QApplication::focusWidget());
        QVERIFY(e);
        QCOMPARE(e->text(), QString("Yes';/?@"));
        QVERIFY(k->keyCenter("ü").x() < 0);
        u.shot("en-tastatur");
        Sheet::active()->done();
    }
};
UI_TEST_MAIN(TestUiLanguage)
#include "test_ui_language.moc"
