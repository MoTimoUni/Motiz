// Seltenere Abläufe: gedrehte Seiten, Tabellen umbauen, Passwort, Änderungen von außen, Sitzung, Abgleich.
#include "uihelpers.h"
#include "ui/Stage.h"

#include <QDesktopServices>

class Opener : public QObject { // fängt Links ab, statt den Browser zu öffnen
    Q_OBJECT
public:
    explicit Opener(QStringList *to) : m_to(to) {}
public slots:
    void open(const QUrl &u) { *m_to << u.toString(); }
private:
    QStringList *m_to;
};

class TestUiMore : public QObject {
    Q_OBJECT
private slots:
    void writeOnRotatedPage()
    {
        for (int rot : {90, 180, 270}) {
            Ui u;
            QVERIFY(u.open(foreignPdf(1, rot)));
            u.draw({{100, 100}, {220, 130}});
            QCOMPARE(u.items(), 1);
            u.d()->rotatePages({0}, 90);
            QCOMPARE(u.items(), 1);
            u.draw({{60, 300}, {160, 300}});
            QCOMPARE(u.items(), 2);
            QVERIFY(QLineF(u.last()->pts.first().pos(), {60, 300}).length() < 1.5);
            const QImage before = paintPage(u.d()->page(0), 1.5);
            const auto src = PdfSource::open(writePdf(u.d()->state(), {}));
            QVERIFY(src);
            const DocState st = PdfSource::stateFor(src);
            QCOMPARE(st.pages[0]->items.size(), 2);
            QVERIFY(imageDiff(before, paintPage(*st.pages[0], 1.5)) < 0.6);
        }
    }
    void tableRowsAndLines()
    {
        Ui u;
        u.note(Template::Blank);
        emit u.w->findChild<TablePanel *>()->chosen(3, 3);
        const ItemPtr t0 = u.last();
        // Spaltenlinie verschieben
        const QRectF r = t0->rect;
        const QPointF line(r.x() + r.width() / 3, r.y()); // Griff sitzt am oberen Rand
        u.draw({line, line + QPointF(30, 0)});
        QCOMPARE(u.items(), 1);
        QVERIFY2(u.last()->cols[0] > t0->cols[0] + 0.05, qPrintable(QString::number(u.last()->cols[0])));
        QVERIFY(std::abs(std::accumulate(u.last()->cols.begin(), u.last()->cols.end(), 0.0) - 1) < 1e-6);
        // Ecke ziehen: beide Richtungen frei
        const QRectF q = u.last()->rect;
        u.draw({q.bottomRight(), q.bottomRight() + QPointF(-60, 90)});
        QVERIFY(std::abs(u.last()->rect.height() - q.height() - 90) < 8 || u.last()->rect.width() != q.width());
        u.w->trigger("undo");
        u.w->trigger("undo");
        QCOMPARE(u.last()->cols[0], t0->cols[0]);
    }
    void zoomLevelsStaySharp()
    {
        // Gleicher Seitenpunkt landet bei jedem Zoom unter dem Stift
        Ui u;
        u.note();
        int n = 0;
        for (double z : {33.0, 75.0, 111.0, 250.0, 800.0}) {
            u.c()->setZoomPercent(z);
            u.c()->goToPage(0, 0);
            const QPointF a = u.c()->mapFromPage(0, {0, 0});
            const QPointF pt = (QPointF(300, 200) - a) / (u.c()->mapFromPage(0, {1, 0}).x() - a.x());
            const QPointF p(std::clamp(pt.x(), 20.0, 400.0), std::clamp(pt.y(), 20.0, 400.0));
            const double len = 100 / (u.c()->mapFromPage(0, {1, 0}).x() - a.x());
            u.draw({p, p + QPointF(len, 0)});
            QCOMPARE(u.items(), ++n);
            const double tol = 1.6 / (u.c()->mapFromPage(0, {1, 0}).x() - a.x()) + 0.05;
            QVERIFY2(QLineF(u.last()->pts.first().pos(), p).length() < tol, qPrintable(QStringLiteral("%1 %: %2").arg(z).arg(QLineF(u.last()->pts.first().pos(), p).length())));
        }
        u.shot("zoom800");
    }
    void outsideChangeIsLoaded()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(2), "geteilt.pdf"));
        const QString p = u.d()->path();
        QTest::qWait(20);
        QString err;
        QVERIFY(paths::writeAtomically(p, foreignPdf(5), &err));
        u.d()->checkExternalChange();
        QTRY_COMPARE(u.d()->pageCount(), 5);
        // Eigene ungespeicherte Änderung und gleichzeitig Änderung von außen: nichts geht verloren
        u.d()->setAutosave(false);
        u.draw({{100, 300}, {200, 300}});
        QVERIFY(paths::writeAtomically(p, foreignPdf(7), &err));
        QVERIFY(u.d()->saveNow());
        QStringList pdfs = QDir(u.dir.path()).entryList({"*.pdf"}, QDir::Files);
        bool seven = false, mine = false;
        for (const QString &f : pdfs) {
            const auto s = PdfSource::open(fileBytes(u.dir.path() + "/" + f));
            QVERIFY(s);
            seven |= s->pageCount() == 7;
            mine |= s->pageCount() == 5 && s->info(0).items.size() == 1;
        }
        QVERIFY2(seven && mine, qPrintable(pdfs.join(", ")));
    }
    void sessionComesBack()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(1), "a.pdf"));
        QVERIFY(u.open(foreignPdf(1), "b.pdf"));
        u.draw({{100, 300}, {200, 300}});
        QVERIFY(u.w->closeAll());
        MainWindow w2;
        w2.show();
        w2.restoreSession();
        QTRY_COMPARE(w2.documentCount(), 2);
        int items = 0;
        for (const char *f : {"a.pdf", "b.pdf"})
            items += PdfSource::open(fileBytes(u.dir.path() + "/" + f))->info(0).items.size();
        QCOMPARE(items, 1);
    }
    void unusedNoteLeavesNoFile()
    {
        Ui u;
        u.note();
        const QString p = u.d()->path();
        QVERIFY(u.w->closeAll());
        QVERIFY(!QFileInfo::exists(p));
    }
    void coffee()
    {
        // Überall derselbe Knopf, und er öffnet nur die Seite im Browser
        QStringList opened;
        const auto press = [&](QWidget *in) {
            for (auto *b : in->findChildren<TextButton *>("btn-coffee"))
                if (b->isVisible())
                    return QTest::mouseClick(b, Qt::LeftButton), true;
            return false;
        };
        Opener catcher(&opened);
        QDesktopServices::setUrlHandler("https", &catcher, "open");
        Ui u;
        QVERIFY(press(u.w->findChild<QWidget *>("start")));
        QCOMPARE(opened, QStringList{"https://ko-fi.com/motimo"});
        u.w->resize(700, 1000); // Hochformat: nur das Symbol
        QTest::qWait(50);
        QVERIFY(press(u.w->findChild<QWidget *>("start")));
        QCOMPARE(opened.size(), 2);
        // Der Quelltext gehört zur Lizenz, der Weg dorthin steht in der Hilfe
        u.w->openSettings(Settings::Help);
        auto *source = u.w->findChild<TextButton *>("btn-source");
        QVERIFY(source);
        u.shot("hilfe", source->parentWidget());
        source->click();
        QCOMPARE(opened.last(), QString("https://github.com/MoTimoUni/Motiz"));
        QDesktopServices::unsetUrlHandler("https");
    }
    void cloudFolderDefault()
    {
        // Ohne Angabe Applications/Motiz, nie die oberste Ebene: sonst käme die ganze pCloud auf das Gerät
        const QString def = "notizblatt-pcloud:Applications/Motiz";
        for (const char *t : {"", "  ", "/", "//", ".", "..", "../..", " / ", "Applications", "/Applications/"})
            QCOMPARE(SyncConfig::remoteFor(t), def);
        QCOMPARE(SyncConfig::remoteFor("/Uni/Notizen/ "), QString("notizblatt-pcloud:Uni/Notizen"));
        QCOMPARE(SyncConfig::folderFor({}, "/w/pCloudDrive"), QString("/w/pCloudDrive/Applications/Motiz"));
        QCOMPARE(SyncConfig::folderFor("/w/pCloudDrive/", "/w/pCloudDrive"), QString("/w/pCloudDrive/Applications/Motiz"));
        QCOMPARE(SyncConfig::folderFor("/w/pCloudDrive/Applications", "/w/pCloudDrive"), QString("/w/pCloudDrive/Applications/Motiz"));
        QCOMPARE(SyncConfig::folderFor("/w/pCloudDrive/Uni", "/w/pCloudDrive"), QString("/w/pCloudDrive/Uni"));
        Ui u;
        QCOMPARE(SyncConfig::load().remote, def);
        QSettings().setValue("sync/remote", "notizblatt-pcloud:"); // so hätte 0.2.1 ein leeres Feld gespeichert
        QCOMPARE(SyncConfig::load().remote, def);
        // Feld leeren und verlassen
        u.w->openSettings(Settings::Storage);
        auto *f = Sheet::active()->findChild<QLineEdit *>("cloud-path");
        QVERIFY(f);
        QCOMPARE(f->text(), SyncConfig::defaultPath());
        f->setText("Uni");
        emit f->editingFinished();
        QCOMPARE(SyncConfig::load().remotePath(), QString("Uni"));
        f->clear();
        emit f->editingFinished();
        QCOMPARE(SyncConfig::load().remote, def);
        QCOMPARE(f->text(), SyncConfig::defaultPath());
    }
    void whereNotesAndPdfsGo()
    {
        const QString drive = sys::home() + "/pCloudDrive";
        QVERIFY(QDir().mkpath(drive + "/Uni"));
        QFile f(drive + "/Uni/Skript.pdf");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(foreignPdf(2));
        f.close();
        {
            Ui u;
            StartPage *s = u.w->m_start;
            QCOMPARE(s->targetFolder(), paths::library());
            s->setTab(2);
            QCOMPARE(s->targetFolder(), paths::library()); // nicht einfach nach pCloud
            // Direkt aus pCloud geöffnet: bleibt an ihrer Stelle, keine Kopie im Notizordner
            u.w->openPath(f.fileName());
            QTRY_COMPARE(u.w->documentCount(), 1);
            QTest::qWait(30);
            u.draw({{100, 100}, {200, 120}});
            QVERIFY(u.d()->saveNow());
            QCOMPARE(u.d()->path(), f.fileName());
            const auto src = PdfSource::open(fileBytes(f.fileName()));
            QVERIFY(src);
            QCOMPARE(int(src->info(0).items.size()), 1);
            QVERIFY(QDir(paths::library()).entryList({"*.pdf"}).isEmpty());
            // Bewusst geöffneter Unterordner: neue Notizen dorthin
            s->reveal(f.fileName());
            QCOMPARE(s->targetFolder(), drive + "/Uni");
            // Schreibgeschützt oder inzwischen gelöscht: in den Notizordner, sonst ließe sie sich nie speichern
#ifndef Q_OS_WIN // dort gilt der Schreibschutz nicht für Ordner
            QFile::setPermissions(drive + "/Uni", QFile::ReadOwner | QFile::ExeOwner);
            QCOMPARE(s->targetFolder(), paths::library());
            u.note();
            u.draw({{100, 100}, {200, 120}});
            QVERIFY(u.d()->saveNow());
            QFile::setPermissions(drive + "/Uni", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
#endif
            QCOMPARE(s->targetFolder(), drive + "/Uni");
            QVERIFY(QDir(drive + "/Uni").removeRecursively());
            QCOMPARE(s->targetFolder(), paths::library());
        }
        QDir(drive).removeRecursively();
    }
    void cloudWithoutLogin()
    {
        // "Direkt anmelden" nur ausgewählt: Hinweis statt Dauerfehler. Die Anmeldung überlebt das Schließen der Einstellungen.
        QTemporaryDir bin;
        const QString ok = bin.filePath("angemeldet");
        const QByteArray flag = QDir::toNativeSeparators(ok).toLocal8Bit();
        const QString prog = fakeProgram(bin.filePath("rclone"),
               "if [ \"$1\" = config ]; then sleep 0.4; touch " + ok.toUtf8() + "; exit 0; fi\n"
               "if [ ! -e " + ok.toUtf8() + " ]; then echo \"Failed to create file system: didn't find section in config file\" >&2; exit 1; fi\n"
               "case \"$*\" in *lsjson*) echo '[]';; esac\n",
               "if \"%1\"==\"config\" goto config\r\n"
               "if exist \"" + flag + "\" goto da\r\n"
               "echo Failed to create file system: didn't find section in config file 1>&2\r\nexit 1\r\n"
               ":da\r\necho %* | findstr lsjson >nul && echo []\r\nexit 0\r\n"
               ":config\r\nping -n 2 127.0.0.1 >nul\r\necho x> \"" + flag + "\"\r\nexit 0\r\n");
        QVERIFY(!prog.isEmpty());
        Ui u;
        SyncConfig c;
        c.mode = SyncConfig::Rclone;
        c.remote = "notizblatt-pcloud:Motiz";
        c.save();
        SyncService *s = u.w->findChild<SyncService *>();
        QVERIFY(s);
        s->program = prog;
        s->reload();
        QTRY_COMPARE(s->state(), SyncService::NeedLogin);
        u.w->openSettings(Settings::Storage);
        TextButton *b = nullptr;
        for (auto *x : Sheet::active()->findChildren<TextButton *>())
            if (x->text() == "Bei pCloud anmelden")
                b = x;
        QVERIFY(b && b->isVisible());
        QTest::mouseClick(b, Qt::LeftButton);
        QVERIFY(s->loggingIn());
        QCOMPARE(b->text(), QString("Abbrechen"));
        QTest::keyClick(Sheet::active(), Qt::Key_Escape);
        QTRY_VERIFY(!Sheet::active());
        QVERIFY(s->loggingIn());
        QTRY_COMPARE_WITH_TIMEOUT(s->state(), SyncService::Idle, 8000);
        c.mode = SyncConfig::Off;
        c.save();
    }
    void syncWithCloudFolder()
    {
        Ui u;
        const QString cloud = u.dir.path() + "/pCloudDrive/Motiz";
        QDir().mkpath(u.dir.path() + "/pCloudDrive"); // Laufwerk ist eingehängt, der Unterordner entsteht von selbst
        SyncConfig c;
        c.mode = SyncConfig::Folder;
        c.folder = cloud;
        c.save();
        auto *sync = u.w->findChild<SyncService *>();
        sync->reload();
        u.note();
        u.draw({{100, 100}, {200, 100}});
        QVERIFY(u.d()->saveNow());
        const QString name = QFileInfo(u.d()->path()).fileName();
        sync->syncNow();
        QTRY_VERIFY2_WITH_TIMEOUT(QFileInfo::exists(cloud + "/" + name), qPrintable(sync->message()), 8000);
        // Auf einem anderen Gerät ergänzt: kommt im offenen Dokument an
        QTRY_VERIFY(sync->state() == SyncService::Idle);
        auto src = PdfSource::open(fileBytes(cloud + "/" + name));
        DocState st = PdfSource::stateFor(src);
        st.pages << blankPage(Template::Grid);
        QTest::qWait(1100);
        QString err;
        QVERIFY(paths::writeAtomically(cloud + "/" + name, writePdf(st, {}), &err));
        sync->syncNow();
        QTRY_COMPARE_WITH_TIMEOUT(u.d()->pageCount(), 2, 8000);
        QCOMPARE(u.items(), 1);
        SyncConfig{}.save();
        sync->reload();
    }
    // Außerhalb von Motiz aufgeräumt: Es fragt, und jede Störung hat einen Ausweg
    void brokenSyncCanBeSolved()
    {
        Ui u({900, 700});
        const QString lib = paths::library(), drive = u.dir.path() + "/pCloudDrive", cloud = drive + "/Motiz";
        QDir().mkpath(drive);
        const QByteArray pdf = foreignPdf(1);
        const auto put = [&](const QString &f, const QByteArray &b) { QVERIFY(paths::writeAtomically(f, b, nullptr)); };
        const auto count = [](const QString &d) { return int(QDir(d).entryList({"*.pdf"}, QDir::Files).size()); };
        for (int i = 0; i < 12; ++i)
            put(lib + QStringLiteral("/Notiz 2026-12-24 13-%1.pdf").arg(i + 10), pdf);
        SyncConfig c;
        c.mode = SyncConfig::Folder;
        c.folder = cloud;
        c.save();
        auto *sync = u.w->findChild<SyncService *>();
        sync->reload();
        QTRY_COMPARE_WITH_TIMEOUT(sync->state(), SyncService::Idle, 8000);
        QCOMPARE(count(cloud), 12);
        const auto lose = [&](const QString &d) {
            for (const QString &f : QDir(d).entryList({"Notiz*.pdf"}, QDir::Files).mid(0, 10))
                QVERIFY(QFile::remove(d + "/" + f));
            sync->syncNow();
            QTRY_COMPARE_WITH_TIMEOUT(sync->state(), SyncService::Error, 8000);
        };
        const auto card = [&] {
            u.touchTap(u.mid(u.find("btn-status")));
            QTRY_VERIFY(u.find("menu-cloudbad"));
            QTest::qWait(250);
            u.shot("abgleich-menue");
            u.touchTap(u.mid(u.find("menu-cloudbad")));
            QTRY_VERIFY(u.find("solve-sync-card"));
            QTest::qWait(400);
        };
        const auto choose = [&](const char *row) {
            u.touchTap(u.mid(u.find(row)));
            QTRY_VERIFY(!u.find("solve-sync-card"));
            QTRY_COMPARE_WITH_TIMEOUT(sync->state(), SyncService::Idle, 8000);
        };
        // In pCloud gelöscht. Der Hinweis führt direkt zur Frage
        lose(cloud);
        auto *t = u.w->findChild<Toast *>();
        QTRY_VERIFY(t->isVisible() && t->button()->isVisible());
        QTest::qWait(250);
        u.shot("abgleich-hinweis");
        u.touchTap(u.mid(t->button()));
        QTRY_VERIFY(u.find("solve-sync-card"));
        QTest::qWait(400);
        u.shot("abgleich-frage");
        // Wegtippen heißt später: nichts passiert, und es drängelt nicht
        QTest::keyClick(Sheet::active(), Qt::Key_Escape);
        QTRY_VERIFY(!u.find("solve-sync-card"));
        t->hide();
        sync->syncNow();
        QTRY_COMPARE_WITH_TIMEOUT(sync->state(), SyncService::Error, 8000);
        QVERIFY(!t->isVisible());
        QCOMPARE(count(lib), 12);
        card();
        choose("menu-trash");
        QCOMPARE(count(lib), 2);
        QCOMPARE(count(cloud), 2);
        // Hier gelöscht, wiederholen
        for (int i = 0; i < 12; ++i)
            put(lib + QStringLiteral("/Notiz B%1.pdf").arg(i + 10), pdf);
        sync->syncNow();
        QTRY_COMPARE_WITH_TIMEOUT(count(cloud), 14, 8000);
        QTRY_COMPARE_WITH_TIMEOUT(sync->state(), SyncService::Idle, 8000);
        lose(lib);
        card();
        u.shot("abgleich-hier");
        choose("menu-download");
        QCOMPARE(count(lib), 14);
        // So lassen, diesmal über die Einstellungen
        lose(cloud);
        u.w->openSettings(Settings::Storage);
        QTRY_VERIFY(u.find("solve-sync"));
        QTest::qWait(400);
        u.shot("abgleich-einstellungen");
        QTest::mouseClick(u.find("solve-sync"), Qt::LeftButton);
        QTRY_VERIFY(u.find("solve-sync-card"));
        QTest::qWait(400);
        choose("menu-check");
        QCOMPARE(count(lib), 14);
        QCOMPARE(count(cloud), 4);
        // Ganzer Ordner in pCloud weg
        QVERIFY(QDir(cloud).removeRecursively());
        sync->syncNow();
        QTRY_COMPARE_WITH_TIMEOUT(sync->state(), SyncService::Error, 8000);
        theme::setDark(true);
        u.w->resize(560, 460); // kleinstes Fenster
        QTest::qWait(200);
        card();
        u.shot("abgleich-ordner");
        choose("menu-cloud");
        QCOMPARE(count(cloud), 14);
        lose(cloud);
        card();
        u.shot("abgleich-klein");
        choose("menu-cloud");
        QCOMPARE(count(cloud), 14);
        u.w->resize(900, 700);
        // Eine Datei klemmt. Auslassen gibt es erst, wenn es wirklich an ihr liegt
        QVERIFY(QDir().mkpath(cloud + "/Klemmt.pdf/x"));
        put(lib + "/Klemmt.pdf", pdf);
        sync->syncNow();
        QTRY_COMPARE_WITH_TIMEOUT(sync->state(), SyncService::Error, 8000);
        card();
        QVERIFY(!u.find("menu-check"));
        u.touchTap(u.mid(u.find("menu-sync")));
        QTRY_VERIFY(!sync->stuck().isEmpty() && sync->state() == SyncService::Error);
        QTest::qWait(250);
        card();
        u.shot("abgleich-klemmt");
        choose("menu-check");
        QVERIFY(QFile::exists(lib + "/Klemmt.pdf"));
        u.w->solveSync(); // zu spät getippt: keine leere Karte
        QVERIFY(!u.find("solve-sync-card"));
        theme::setDark(false);
        SyncConfig{}.save();
        sync->reload();
    }
    void damagedAndMissingFiles()
    {
        Ui u;
        u.w->openPath(u.dir.path() + "/gibtsnicht.pdf");
        QFile f(u.dir.path() + "/kaputt.pdf");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("das ist keine PDF");
        f.close();
        u.w->openPath(f.fileName());
        QTest::qWait(300);
        QCOMPARE(u.w->documentCount(), 0);
    }
    void passwordPdf()
    {
        Ui u;
        const QString plain = u.dir.path() + "/offen.pdf", locked = u.dir.path() + "/geheim.pdf";
        QFile f(plain);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(foreignPdf(2));
        f.close();
        if (QProcess::execute("qpdf", {"--encrypt", "auf", "chef", "256", "--", plain, locked}) != 0)
            QSKIP("qpdf fehlt");
        u.w->openPath(locked);
        QTRY_VERIFY(Sheet::active());
        Sheet::active()->findChild<QLineEdit *>()->setText("auf");
        QTest::mouseClick(Sheet::active()->findChild<TextButton *>("sheet-ok"), Qt::LeftButton);
        QVERIFY(!Sheet::active());
        QTRY_COMPARE_WITH_TIMEOUT(u.w->documentCount(), 1, 5000);
        u.draw({{100, 300}, {200, 300}});
        QVERIFY2(u.d()->saveNow(), qPrintable(u.d()->saveError()));
        // Der Schutz darf nicht stillschweigend verschwinden
        PdfSource::Status st;
        const auto none = PdfSource::open(fileBytes(locked), {}, &st);
        const auto with = PdfSource::open(fileBytes(locked), "auf", &st);
        qInfo("ohne Passwort lesbar: %d, mit Passwort lesbar: %d", bool(none), bool(with));
        QVERIFY(none || with);
        QCOMPARE((with ? with : none)->info(0).items.size(), 1);
        QVERIFY2(!none, "Datei wurde ungeschützt gespeichert");
    }
    // ---------------------------------------------------------------- Einfügen
    static QByteArray picture(int w = 400, int h = 200, const char *format = "PNG", bool alpha = false)
    {
        // Vier Farbfelder: links oben rot, rechts oben grün, links unten blau, rechts unten gelb
        QImage img(w, h, alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
        const QColor q[] = {QColor(200, 40, 40), QColor(40, 160, 60), QColor(40, 70, 200), QColor(240, 200, 40)};
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                img.setPixelColor(x, y, q[(y >= h / 2) * 2 + (x >= w / 2)]);
        if (alpha)
            for (int y = 0; y < h / 8; ++y)
                for (int x = 0; x < w; ++x)
                    img.setPixelColor(x, y, Qt::transparent);
        QByteArray d;
        QBuffer b(&d);
        b.open(QIODevice::WriteOnly);
        img.save(&b, format, 95);
        return d;
    }
    static QString store(const Ui &u, const QString &name, const QByteArray &d)
    {
        QFile f(u.dir.path() + "/" + name);
        return f.open(QIODevice::WriteOnly) && f.write(d) == d.size() ? f.fileName() : QString();
    }
    static bool alike(const QColor &a, const QColor &b) { return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()) < 45; }
    static QPointF side(const Item &it, double x, double y) { return it.boxTransform().map(QPointF(it.rect.x() + x * it.rect.width(), it.rect.y() + y * it.rect.height())); }
    void cropImage_data()
    {
        QTest::addColumn<double>("angle");
        QTest::addColumn<QByteArray>("data");
        QTest::newRow("png") << 0.0 << picture();
        QTest::newRow("jpg gedreht") << 30.0 << picture(1200, 600, "JPG");
        QTest::newRow("durchsichtig") << -90.0 << picture(400, 200, "PNG", true);
    }
    void cropImage()
    {
        QFETCH(double, angle);
        QFETCH(QByteArray, data);
        Ui u;
        u.note(Template::Blank);
        QVERIFY(u.c()->insertImage(data));
        u.c()->modifySelection([&](Item &i) { i.angle = angle; });
        const ItemPtr whole = u.last();
        const QImage before = paintPage(u.d()->page(0), 2);
        const auto at = [](const QImage &i, QPointF p) { return i.pixelColor((p * 2).toPoint()); };
        QVERIFY(u.find("sel-crop") && u.find("sel-crop")->isVisible() && !u.find("sel-cropdone")->isVisible());
        QTest::mouseClick(u.find("sel-crop"), Qt::LeftButton);
        QVERIFY(u.c()->isCropping());
        QVERIFY(!u.find("sel-crop")->isVisible() && u.find("sel-cropdone")->isVisible() && u.find("sel-cropall")->isVisible() && !u.find("sel-trash")->isVisible());
        // Linken Rand um ein Viertel hinein, dann die rechte untere Ecke
        u.drag(side(*whole, 0, 0.5), side(*whole, 0.25, 0.5));
        QCOMPARE(u.items(), 1);
        QVERIFY2(std::abs(u.last()->crop.left() - 0.25) < 0.02 && u.last()->crop.right() == 1 && u.last()->crop.height() == 1, qPrintable(QString::number(u.last()->crop.left())));
        u.drag(side(*u.last(), 1, 1), side(*whole, 0.9, 0.75));
        const Item cut = *u.last();
        QVERIFY(std::abs(cut.crop.right() - 0.9) < 0.02 && std::abs(cut.crop.bottom() - 0.75) < 0.03 && cut.crop.top() == 0);
        QVERIFY(u.c()->isCropping());
        u.shot("zuschneiden" + QString::number(int(angle)));
        // Nichts rutscht: Innen ist jeder Punkt wie vorher, außen ist Papier
        const auto same = [&](const QImage &now) {
            for (const QPointF &q : {QPointF(0.35, 0.3), QPointF(0.6, 0.3), QPointF(0.35, 0.65), QPointF(0.8, 0.65)})
                if (!alike(at(now, side(*whole, q.x(), q.y())), at(before, side(*whole, q.x(), q.y()))))
                    return false;
            for (const QPointF &q : {QPointF(0.1, 0.3), QPointF(0.1, 0.65), QPointF(0.95, 0.3), QPointF(0.6, 0.9)})
                if (!alike(at(now, side(*whole, q.x(), q.y())), Qt::white))
                    return false;
            return true;
        };
        QVERIFY(same(paintPage(u.d()->page(0), 2)));
        // Über das Bild hinaus geht es nicht, und der Ausschnitt lässt sich verschieben
        u.drag(side(cut, 0, 0.5), side(cut, -0.9, 0.5));
        QVERIFY(u.last()->crop.left() == 0);
        u.w->trigger("undo");
        QVERIFY(u.c()->isCropping() && u.c()->hasSelection());
        QCOMPARE(u.last()->crop, cut.crop);
        u.drag(side(cut, 0.5, 0.5), side(cut, 0.5, 0.6));
        QVERIFY(std::abs(u.last()->crop.height() - cut.crop.height()) < 1e-6 && u.last()->crop.top() > 0.05);
        u.w->trigger("undo");
        // Antippen des Bildes bleibt beim Zuschneiden, Enter beendet es
        u.click(side(cut, 0.5, 0.5));
        QVERIFY(u.c()->isCropping());
        QTest::keyClick(u.c(), Qt::Key_Return);
        QVERIFY(!u.c()->isCropping() && u.c()->hasSelection());
        QVERIFY(u.find("sel-crop")->isVisible() && !u.find("sel-cropdone")->isVisible());
        // In der PDF sieht es gleich aus, das Original ist noch ganz da
        const auto back = PdfSource::open(writePdf(u.d()->state(), {}));
        QVERIFY(back);
        const DocState st = PdfSource::stateFor(back);
        QCOMPARE(st.pages[0]->items.size(), 1);
        const Item &r = *st.pages[0]->items[0];
        QVERIFY(QLineF(r.crop.topLeft(), cut.crop.topLeft()).length() + QLineF(r.crop.bottomRight(), cut.crop.bottomRight()).length() < 1e-6);
        QCOMPARE(r.image.size(), whole->image.size());
        QVERIFY(same(paintPage(*st.pages[0], 2)));
        // Geflattet zeichnet ihn MuPDF: Der Ausschnitt muss auch in anderen Programmen stimmen
        WriteOptions o;
        o.flattenAll = true;
        const auto flat = PdfSource::open(writePdf(u.d()->state(), o));
        QVERIFY(flat);
        QVERIFY(same(paintPage(*PdfSource::stateFor(flat).pages[0], 2)));
        // Ganzes Bild zurückholen
        u.c()->startCrop();
        QTest::mouseClick(u.find("sel-cropall"), Qt::LeftButton);
        QCOMPARE(u.last()->crop, QRectF(0, 0, 1, 1));
        QVERIFY(QLineF(u.last()->rect.topLeft(), whole->rect.topLeft()).length() < 0.05 && QLineF(u.last()->rect.bottomRight(), whole->rect.bottomRight()).length() < 0.05);
        QTest::mouseClick(u.find("sel-cropdone"), Qt::LeftButton);
        QVERIFY(!u.c()->isCropping());
    }
    // Auch mit Finger und Stift, und danebentippen beendet es
    void cropByTouch()
    {
        Ui u;
        u.note(Template::Blank);
        QVERIFY(u.c()->insertImage(picture()));
        const ItemPtr whole = u.last();
        u.c()->startCrop();
        u.draw({side(*whole, 1, 0.5), side(*whole, 0.5, 0.5)});
        QVERIFY(std::abs(u.last()->crop.width() - 0.5) < 0.03);
        waitPenIdle();
        QTest::qWait(700);
        const auto pos = [&](QPointF p) { return u.c()->mapTo(u.w.get(), u.at(p).toPoint()); };
        u.touchDrag(pos(side(*u.last(), 0.5, 1)), pos(side(*whole, 0.25, 0.5)));
        QVERIFY2(std::abs(u.last()->crop.height() - 0.5) < 0.1, qPrintable(QString::number(u.last()->crop.height())));
        QVERIFY(u.c()->isCropping());
        u.click({40, 40});
        QVERIFY(!u.c()->isCropping() && !u.c()->hasSelection());
        // Anderes Werkzeug: Es bleibt nichts hängen
        u.c()->select(0, {u.last()});
        u.c()->startCrop();
        u.t()->setTool(Tool::Pen);
        QVERIFY(!u.c()->isCropping() && !u.c()->hasSelection());
        u.c()->select(0, {u.last()});
        u.c()->startCrop();
        u.c()->deleteSelection();
        QVERIFY(!u.c()->isCropping());
        QCOMPARE(u.items(), 0);
    }
    void cropPdfObject()
    {
        Ui u;
        u.note(Template::Blank);
        const auto src = PdfSource::open(foreignPdf(2));
        QVERIFY(src);
        u.c()->insertPdfObjects(src, {1});
        const ItemPtr whole = u.last();
        const QImage before = paintPage(u.d()->page(0), 2);
        u.c()->startCrop();
        QVERIFY(u.c()->isCropping());
        u.drag(side(*whole, 0.5, 1), side(*whole, 0.5, 0.4));
        u.drag(side(*u.last(), 0.5, 0), side(*whole, 0.5, 0.1));
        const Item cut = *u.last();
        QVERIFY(cut.rect.height() < whole->rect.height() * 0.35);
        u.shot("zuschneiden-pdf");
        const auto same = [&](const QImage &now, double most) {
            const QRect in = QRectF(cut.rect.topLeft() * 2, cut.rect.size() * 2).toRect().adjusted(6, 6, -6, -6);
            return imageDiff(now.copy(in), before.copy(in)) < most;
        };
        QVERIFY(same(paintPage(u.d()->page(0), 2), 2));
        u.c()->endCrop();
        const auto back = PdfSource::open(writePdf(u.d()->state(), {}));
        QVERIFY(back);
        const DocState st = PdfSource::stateFor(back);
        QVERIFY(same(paintPage(*st.pages[0], 2), 2));
        // Auch nach dem Speichern und Öffnen lässt sich der Rest zurückholen
        const ItemPtr r = withCrop(*st.pages[0]->items[0], uncropped(*st.pages[0]->items[0]));
        QVERIFY(QLineF(r->rect.topLeft(), whole->rect.topLeft()).length() < 0.1 && QLineF(r->rect.bottomRight(), whole->rect.bottomRight()).length() < 0.1);
    }
    void dropAt(Ui &u, const QStringList &files, const QPoint &pos)
    {
        QMimeData m;
        QList<QUrl> l;
        for (const QString &f : files)
            l << QUrl::fromLocalFile(f);
        m.setUrls(l);
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        QDragEnterEvent in(QPointF(pos), Qt::CopyAction, &m, Qt::LeftButton, Qt::NoModifier);
#else
        QDragEnterEvent in(pos, Qt::CopyAction, &m, Qt::LeftButton, Qt::NoModifier);
#endif
        QApplication::sendEvent(u.w.get(), &in);
        QVERIFY(in.isAccepted());
        QDropEvent e(pos, Qt::CopyAction, &m, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(u.w.get(), &e);
        QTest::qWait(20);
    }
    void dropImages()
    {
        Ui u;
        u.note(Template::Blank);
        const auto pos = [&](QPointF p) { return u.c()->mapTo(u.w.get(), u.at(p).toPoint()); };
        const QString a = store(u, "a.png", picture(200, 100)), b = store(u, "b.jpg", picture(300, 300, "JPG")), c = store(u, "c.png", picture(100, 400));
        dropAt(u, {a}, pos({200, 250}));
        QCOMPARE(u.items(), 1);
        QVERIFY2(QLineF(u.last()->rect.center(), {200, 250}).length() < 2, qPrintable(QString::number(u.last()->rect.center().x())));
        // Am Rand losgelassen bleibt es auf der Seite
        dropAt(u, {a}, pos({3, 3}));
        QVERIFY(u.d()->page(0).rect().contains(u.last()->rect));
        // Mehrere: nebeneinander, keins verdeckt das andere, ein Schritt zurück nimmt alle weg
        dropAt(u, {a, b, c}, pos({300, 400}));
        QCOMPARE(u.items(), 5);
        QCOMPARE(u.c()->selection().size(), 3);
        for (int i = 2; i < 5; ++i) {
            QVERIFY(u.d()->page(0).rect().contains(u.d()->page(0).items[i]->rect));
            for (int k = i + 1; k < 5; ++k)
                QVERIFY(!u.d()->page(0).items[i]->rect.intersects(u.d()->page(0).items[k]->rect));
        }
        u.shot("bilder");
        u.w->trigger("undo");
        QCOMPARE(u.items(), 2);
        // Ganz nah dran und viele auf einmal: Alle bleiben brauchbar groß und auf der Seite
        u.c()->setZoomPercent(500);
        dropAt(u, QStringList(30, a), u.mid(u.c()));
        QCOMPARE(u.items(), 32);
        for (int i = 2; i < 32; ++i) {
            const QRectF r = u.d()->page(0).items[i]->rect;
            QVERIFY2(r.width() > 40 && u.d()->page(0).rect().adjusted(-0.1, -0.1, 0.1, 0.1).contains(r), qPrintable(QString::number(r.width())));
        }
        u.w->trigger("undo");
        u.c()->fitWidth();
        // Kein Bild: Meldung statt leerer Rahmen
        dropAt(u, {store(u, "x.docx", "kein Bild")}, pos({200, 250}));
        QCOMPARE(u.items(), 2);
    }
    void pasteFiles()
    {
        Ui u;
        u.note(Template::Blank);
        auto *m = new QMimeData;
        m->setUrls({QUrl::fromLocalFile(store(u, "a.png", picture())), QUrl::fromLocalFile(store(u, "b.png", picture()))});
        QApplication::clipboard()->setMimeData(m);
        u.c()->paste();
        QCOMPARE(u.items(), 2);
        for (const ItemPtr &it : u.d()->page(0).items)
            QCOMPARE(it->type, ItemType::Image); // vorher kam der Pfad als Text an
        // Text bleibt Text
        QApplication::clipboard()->setText("Hallo");
        u.c()->paste();
        QCOMPARE(u.last()->type, ItemType::Text);
    }
    void dropPdfAsks()
    {
        Ui u;
        u.note(Template::Blank);
        const auto pos = [&](QPointF p) { return u.c()->mapTo(u.w.get(), u.at(p).toPoint()); };
        const QString f = store(u, "folien.pdf", foreignPdf(5));
        const auto menu = [&](const char *row) {
            Menu *m = qobject_cast<Menu *>(PopupPanel::current());
            TouchButton *b = m ? m->row(QString::fromUtf8(row)) : nullptr;
            if (b)
                QTest::mouseClick(b, Qt::LeftButton);
            return b != nullptr;
        };
        const auto picker = [&] { return qobject_cast<PagePicker *>(Sheet::active()); };
        // Als Bild auf die Seite: zwei aussuchen
        dropAt(u, {f}, pos({300, 300}));
        u.shot("pdf-frage");
        QVERIFY(menu("Als Bild auf die Seite"));
        QTRY_VERIFY(picker());
        QCOMPARE(picker()->chosen(), QVector<int>());
        QVERIFY(!picker()->findChild<QWidget *>("sheet-ok")->isEnabled());
        QTest::qWait(30);
        for (int p : {3, 1, 2, 2})
            QTest::mouseClick(picker()->list()->viewport(), Qt::LeftButton, {}, picker()->cardRect(p).center());
        QCOMPARE(picker()->chosen(), (QVector<int>{1, 3}));
        QCOMPARE(picker()->findChild<QLineEdit *>()->text(), QString("2, 4"));
        u.shot("seiten-aussuchen");
        QTest::mouseClick(picker()->findChild<QWidget *>("sheet-ok"), Qt::LeftButton);
        QCOMPARE(u.items(), 2);
        QCOMPARE(u.last()->type, ItemType::PdfClip);
        QCOMPARE(u.last()->clipPage, 3);
        QVERIFY(!u.d()->page(0).items[0]->rect.intersects(u.d()->page(0).items[1]->rect));
        // Seiten einfügen: eintippen
        dropAt(u, {f}, pos({300, 300}));
        QVERIFY(menu("Seiten einfügen"));
        QTRY_VERIFY(picker());
        QTest::keyClicks(picker()->findChild<QLineEdit *>(), "4-5, 1");
        QCOMPARE(picker()->chosen(), (QVector<int>{0, 3, 4}));
        QTest::keyClick(picker()->findChild<QLineEdit *>(), Qt::Key_Return);
        QCOMPARE(u.d()->pageCount(), 4);
        QCOMPARE(u.d()->page(1).srcPage, 0);
        QCOMPARE(u.d()->page(2).srcPage, 3);
        QCOMPARE(u.d()->page(0).items.size(), 2);
        // Abbrechen ändert nichts
        const QPoint mid = u.mid(u.c()); // inzwischen ist eine andere Seite zu sehen
        dropAt(u, {f}, mid);
        QVERIFY(menu("Seiten einfügen"));
        QTRY_VERIFY(picker());
        QTest::mouseClick(picker()->findChild<QWidget *>("sheet-other"), Qt::LeftButton);
        QCOMPARE(u.d()->pageCount(), 4);
        // Öffnen, und auf die Kopfzeile gezogen ohne Rückfrage
        dropAt(u, {f}, mid);
        QVERIFY(menu("Öffnen"));
        QTRY_COMPARE(u.w->documentCount(), 2);
        dropAt(u, {store(u, "zwei.pdf", foreignPdf(1))}, QPoint(u.w->width() / 2, 6));
        QTRY_COMPARE(u.w->documentCount(), 3);
        // Auf der Startseite genauso
        u.w->showStart();
        dropAt(u, {store(u, "drei.pdf", foreignPdf(1))}, u.w->rect().center());
        QTRY_COMPARE(u.w->documentCount(), 4);
    }
    void pageRanges()
    {
        QCOMPARE(PagePicker::parse("1-3, 8", 10), (QVector<int>{0, 1, 2, 7}));
        QCOMPARE(PagePicker::parse(QStringLiteral("5 \u2013 3;12 0 2"), 10), (QVector<int>{1, 2, 3, 4}));
        QCOMPARE(PagePicker::parse("abc", 10), QVector<int>());
        QCOMPARE(PagePicker::parse("4-", 10), QVector<int>{3});
        QCOMPARE(PagePicker::parse("99999999999-1", 3), (QVector<int>{0, 1, 2}));
        QCOMPARE(PagePicker::text({0, 1, 2, 7, 9, 10}), QString("1-3, 8, 10-11"));
        QCOMPARE(PagePicker::text({}), QString());
    }
    void reorderInsertExport()
    {
        Ui u;
        QVERIFY(u.open(foreignPdf(4), "haupt.pdf"));
        const QVector<PagePtr> p0 = u.d()->state().pages;
        // Letzte Seite mit dem Finger halten und an die zweite Stelle ziehen
        u.w->trigger("overview");
        PageGrid *g = u.w->findChild<Overview *>()->grid();
        QTest::qWait(30);
        const QRect to = g->pageRect(1);
        u.touchDrag(g->mapTo(u.w.get(), g->pageRect(3).center()), g->mapTo(u.w.get(), QPoint(to.left() + 8, to.center().y())), 450);
        QTRY_COMPARE(u.d()->page(1).id, p0[3]->id);
        QCOMPARE(u.d()->page(2).id, p0[1]->id);
        // Seiten aus einer anderen PDF
        const QString other = u.dir.path() + "/anhang.pdf";
        QFile f(other);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(foreignPdf(2, 90));
        f.close();
        u.w->insertPdfPages(other, 2);
        QTRY_VERIFY(u.find<PagePicker>(""));
        QTest::mouseClick(u.find("pages-all"), Qt::LeftButton);
        QTest::mouseClick(Sheet::active()->findChild<QWidget *>("sheet-ok"), Qt::LeftButton);
        QTRY_COMPARE(u.d()->pageCount(), 6);
        QCOMPARE(u.d()->page(2).srcPage, 0);
        u.draw({{100, 100}, {200, 120}}, u.c()->currentPage());
        const auto back = PdfSource::open(writePdf(u.d()->state(), {}));
        QVERIFY(back);
        QCOMPARE(back->pageCount(), 6);
        for (int i = 0; i < 6; ++i)
            QVERIFY(imageDiff(paintPage(u.d()->page(i), 1), paintPage(*PdfSource::stateFor(back).pages[i], 1)) < 0.6);
        // Geflattete Fassung: keine Anmerkungen mehr, gleiches Aussehen
        WriteOptions o;
        o.flattenAll = true;
        const auto flat = PdfSource::open(writePdf(u.d()->state(), o));
        QVERIFY(flat);
        for (int i = 0; i < 6; ++i)
            QCOMPARE(flat->info(i).items.size(), 0);
        // Papier unter vorhandenen Notizen wechseln
        u.w->trigger("addpage");
        const int c = u.c()->currentPage();
        Template t;
        t.kind = Template::Dots;
        u.d()->setTemplate({c}, t);
        QCOMPARE(u.d()->page(c).tpl.kind, Template::Dots);
    }
    // „Explorer“ in der Dateiauswahl: das Fenster des Systems, danach geht es weiter wie sonst
    void systemFileDialog()
    {
        Ui u;
        const QString dir = u.dir.path() + "/Woanders";
        QVERIFY(QDir().mkpath(dir));
        for (const char *n : {"a.pdf", "b.pdf"}) {
            QFile f(dir + "/" + n);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(foreignPdf(2)) > 0);
        }
        QStringList got;
        const auto open = [&](FilePicker::Mode m, const QString &start) {
            FilePicker::choose(u.w.get(), m, "Auswahl", start, [&got](const QString &f) { got << f; });
            QTest::qWait(30);
            u.touchTap(u.mid(Sheet::active()->findChild<QWidget *>("pick-system")));
            QFileDialog *d = nullptr;
            (void)QTest::qWaitFor([&] { return (d = u.w->findChild<QFileDialog *>()) && d->isVisible(); }, 3000);
            return d;
        };
        const auto finish = [&](QFileDialog *d, const QString &file) {
            QPointer<QFileDialog> p = d;
            d->findChild<QLineEdit *>("fileNameEdit")->setText(QDir::toNativeSeparators(file));
            QMetaObject::invokeMethod(d, "accept");
            return QTest::qWaitFor([&] { return !p && !Sheet::active(); }, 3000);
        };
        // Abbrechen führt zurück zur Auswahl
        QPointer<QFileDialog> d = open(FilePicker::Pdf, dir);
        QVERIFY(d);
        QCOMPARE(QDir(d->directory()).absolutePath(), QDir(dir).absolutePath());
        QCOMPARE(d->nameFilters(), QStringList{"PDF (*.pdf)"});
        d->reject();
        QTRY_VERIFY(!d);
        QVERIFY(Sheet::active());
        QVERIFY(got.isEmpty());
        Sheet::active()->done();
        // PDF: Pfad kommt an, der Ordner ist fürs nächste Mal gemerkt
        d = open(FilePicker::Pdf, u.dir.path());
        QVERIFY(d);
        d->setDirectory(dir);
        QVERIFY(finish(d, dir + "/b.pdf"));
        QCOMPARE(got, QStringList{dir + "/b.pdf"});
        QCOMPARE(QSettings().value("pick/pdf").toString(), dir);
        // Unter „Zuletzt“ beginnt es in diesem Ordner
        StartPage::addRecent(dir + "/a.pdf");
        QSettings().remove("pick/pdf");
        d = open(FilePicker::Pdf, {});
        QVERIFY(d);
        QCOMPARE(qobject_cast<FilePicker *>(Sheet::active())->folder(), QString());
        QVERIFY(d->directory().exists());
        d->reject();
        QTRY_VERIFY(!d);
        Sheet::active()->done();
        // Bild, Ordner
        d = open(FilePicker::Image, dir);
        QVERIFY(d);
        QVERIFY(d->nameFilters().first().contains("*.webp"));
        d->reject();
        QTRY_VERIFY(!d);
        Sheet::active()->done();
        got.clear();
        d = open(FilePicker::Folder, u.dir.path());
        QVERIFY(d);
        QCOMPARE(d->fileMode(), QFileDialog::Directory);
        QVERIFY(finish(d, dir));
        QCOMPARE(got, QStringList{dir});
        // Speichern: Name samt Endung, ohne zweite Rückfrage
        got.clear();
        d = open(FilePicker::Save, dir + "/Neu.pdf");
        QVERIFY(d);
        QCOMPARE(d->acceptMode(), QFileDialog::AcceptSave);
        QCOMPARE(QFileInfo(d->selectedFiles().value(0)).completeBaseName(), QString("Neu"));
        QVERIFY(finish(d, dir + "/Neu"));
        QCOMPARE(got, QStringList{dir + "/Neu.pdf"});
    }
    // Der Knopf passt auch ins schmale Fenster und neben einen langen Pfad
    void systemButtonFits()
    {
        for (const QSize s : {QSize(1280, 860), QSize(560, 900), QSize(420, 800)}) {
            Ui u(s);
            const QString deep = paths::library() + "/Wintersemester 2026/Naturwissenschaften/Biologie und Chemie/Vorlesungen und Skripte";
            QVERIFY(QDir().mkpath(deep));
            for (FilePicker::Mode m : {FilePicker::Pdf, FilePicker::Save}) {
                auto *f = FilePicker::choose(u.w.get(), m, m == FilePicker::Save ? "Kopie speichern" : "PDF öffnen", m == FilePicker::Save ? deep + "/Mitschrift.pdf" : deep, [](const QString &) {});
                QTest::qWait(300);
                auto *b = f->findChild<QWidget *>("pick-system");
                QVERIFY(f->findChild<QLabel *>("heading")->text().endsWith("Skripte")); // der Ordner selbst bleibt lesbar
                const QRect r(b->mapTo(u.w.get(), QPoint()), b->size());
                u.shot(QStringLiteral("explorer-%1-%2").arg(s.width()).arg(m == FilePicker::Save ? "speichern" : "pdf"));
                QVERIFY2(u.w->rect().adjusted(12, 0, -12, 0).contains(r), qPrintable(QStringLiteral("%1: %2 bis %3").arg(s.width()).arg(r.left()).arg(r.right())));
                f->done();
                QTest::qWait(50);
            }
        }
    }
    void holdPenAndDoubleTap()
    {
        Ui u;
        u.note();
        const double z = u.c()->zoomPercent();
        for (int i = 0; i < 2; ++i) {
            QTest::touchEvent(u.c(), u.finger()).press(1, QPoint(500, 300), u.c());
            QTest::touchEvent(u.c(), u.finger()).release(1, QPoint(500, 300), u.c());
            QTest::qWait(110);
        }
        QTRY_VERIFY(std::abs(u.c()->zoomPercent() / z - 2) < 0.05); // gleitet hin
        QCOMPARE(u.items(), 0);
    }
};
UI_TEST_MAIN(TestUiMore)
#include "test_ui_more.moc"
