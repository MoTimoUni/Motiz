// Bildschirmfotos für den Microsoft Store: die echte App mit Beispielinhalten aus szenen.py.
// Aufruf: store_bilder <Ordner von szenen.py> <Zielordner> <de|en> [Name der App]     Größe über QT_SCALE_FACTOR
#include "uihelpers.h"

#include "core/Language.h"
#include "pdf/Handout.h"
#include "ui/Contents.h"
#include "ui/FileSearch.h"
#include "ui/Files.h"

#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

static QJsonObject g_pages;
static QString g_in, g_out, g_name;
static int g_shots = 0;

static QString L(const char *german, const char *english) { return QString::fromUtf8(lang::english() ? english : german); }

static QColor colorOf(const QJsonValue &v)
{
    // #RRGGBB oder #RRGGBBAA
    const QString s = v.toString();
    QColor c(s.left(7));
    if (s.size() == 9)
        c.setAlpha(s.mid(7).toInt(nullptr, 16));
    return c;
}
static QRectF rectOf(const QJsonValue &v)
{
    const QJsonArray a = v.toArray();
    return {a[0].toDouble(), a[1].toDouble(), a[2].toDouble(), a[3].toDouble()};
}
static ShapeKind shapeOf(const QString &n)
{
    static const QHash<QString, ShapeKind> m{{"Rect", ShapeKind::Rect}, {"RoundRect", ShapeKind::RoundRect}, {"Ellipse", ShapeKind::Ellipse},
                                             {"Star", ShapeKind::Star}, {"Arrow", ShapeKind::Arrow}, {"Line", ShapeKind::Line}};
    if (!m.contains(n))
        qFatal("Form %s fehlt", qPrintable(n));
    return m[n];
}

static ItemList load(const QString &page)
{
    if (!g_pages.contains(page))
        qFatal("Seite %s fehlt", qPrintable(page));
    ItemList l;
    for (const QJsonValue &v : g_pages[page].toArray()) {
        const QJsonObject o = v.toObject();
        const QString t = o["t"].toString();
        Item it;
        it.color = colorOf(o["color"]);
        it.width = o["w"].toDouble(1);
        it.opacity = o["op"].toDouble(1);
        it.fontSize = o["size"].toDouble(14);
        it.bold = o["bold"].toBool();
        it.text = o["text"].toString();
        if (t == "stroke") {
            it.type = ItemType::Stroke;
            it.pen = o["pen"].toString() == "Highlighter" ? PenKind::Highlighter : PenKind::Fountain;
            QVector<StrokePoint> raw;
            for (const QJsonValue &p : o["pts"].toArray())
                raw << StrokePoint{float(p[0].toDouble()), float(p[1].toDouble()), float(p[2].toDouble())};
            it.pts = fitStroke(raw, 0.03);
        } else if (t == "shape") {
            it.type = ItemType::Shape;
            it.shape = shapeOf(o["kind"].toString());
            it.rect = rectOf(o["r"]);
            if (!o["fill"].isNull())
                it.fill = colorOf(o["fill"]);
            if (!o["tcolor"].isNull())
                it.textColor = colorOf(o["tcolor"]);
        } else if (t == "line") {
            it.type = ItemType::Shape;
            it.shape = shapeOf(o["kind"].toString());
            for (const char *k : {"a", "b"})
                it.pts << StrokePoint{float(o[k][0].toDouble()), float(o[k][1].toDouble()), 0.5f};
        } else if (t == "text") {
            it.type = ItemType::Text;
            it.rect = rectOf(o["r"]);
        } else if (t == "table") {
            it.type = ItemType::Table;
            it.rect = rectOf(o["r"]);
            const int rows = o["rows"].toInt(), cols = o["cols"].toInt();
            it.rows = QVector<double>(rows, 1.0 / rows);
            it.cols = QVector<double>(cols, 1.0 / cols);
            for (const QJsonValue &c : o["cells"].toArray())
                it.cells << c.toString();
        } else if (t == "mark") {
            it.type = ItemType::TextMark;
            it.mark = MarkKind::Highlight;
            for (const QJsonValue &q : o["quads"].toArray())
                it.quads << rectOf(q);
        } else {
            qFatal("Art %s fehlt", qPrintable(t));
        }
        l << finalize(it);
    }
    return l;
}

static PagePtr sheet(Template::Kind k, const QString &page) { return withItems(blankPage(k), load(page)); }

static std::shared_ptr<PdfSource> pdf(const QString &name)
{
    auto s = PdfSource::open(fileBytes(g_in + "/" + name));
    if (!s)
        qFatal("%s fehlt", qPrintable(name));
    return s;
}
static DocState biology()
{
    DocState st = PdfSource::stateFor(pdf("skript.pdf"));
    for (int i = 0; i < 3; ++i)
        st.pages[i] = withItems(st.pages[i], load(QStringLiteral("skript%1").arg(i + 1)));
    return st;
}
static DocState statistics()
{
    const auto s = makeHandout(pdf("folien.pdf"), {0, 1, 2, 3, 4, 5}, 3, *blankPage(Template::Lined));
    DocState st = PdfSource::stateFor(s);
    st.pages[0] = withItems(st.pages[0], load("folien"));
    return st;
}
static DocState of(const QVector<PagePtr> &pages)
{
    DocState st;
    st.pages = pages;
    return st;
}

struct Shot : Ui {
    explicit Shot(bool dark = false, QSize size = {1600, 900}) : Ui(size, false)
    {
        QSettings().setValue("hint/finger", 99);
        theme::load();
        theme::setDark(dark);
        w->setWindowTitle(g_name);
        for (QLabel *l : w->findChildren<QLabel *>("sheetTitle"))
            if (l->text() == "Motiz")
                l->setText(g_name);
    }
    QString put(const QString &name, const DocState &st) const
    {
        const QString f = paths::library() + "/" + name + ".pdf";
        QDir().mkpath(QFileInfo(f).path());
        QFile o(f);
        if (!o.open(QIODevice::WriteOnly) || o.write(writePdf(st, {})) < 100)
            qFatal("%s lässt sich nicht schreiben", qPrintable(f));
        return f;
    }
    void show(const QString &name, const DocState &st, double zoom = 0)
    {
        const int n = w->documentCount();
        w->openPath(put(name, st));
        if (!QTest::qWaitFor([&] { return w->documentCount() == n + 1; }, 8000))
            qFatal("%s öffnet nicht", qPrintable(name));
        QTest::qWait(150);
        if (zoom > 0)
            c()->setZoomPercent(zoom);
        c()->goToPage(0);
    }
    void save(const QString &name) const
    {
        QTest::qWait(900); // Kacheln, Vorschaubilder und Einblendungen fertig werden lassen
        const QImage i = w->grab().toImage().convertToFormat(QImage::Format_RGB888);
        const QString f = QStringLiteral("%1/%2-%3.png").arg(g_out).arg(++g_shots).arg(name);
        if (!i.save(f))
            qFatal("%s lässt sich nicht schreiben", qPrintable(f));
        qInfo("%s %dx%d", qPrintable(f), i.width(), i.height());
    }
};

int main(int argc, char **argv)
{
    static QTemporaryDir home;
    for (const char *v : {"HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_DATA_HOME", "NB_HOME"})
        qputenv(v, home.path().toUtf8());
    QCoreApplication::setOrganizationName("MotizStore");
    QCoreApplication::setApplicationName("MotizStore" + ownName());
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, home.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, home.path());
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    if (argc < 4)
        qFatal("Aufruf: store_bilder <Szenen> <Ziel> <de|en> [Name]");
    lang::use(app.arguments()[3] == "en");
    g_in = app.arguments()[1];
    g_out = app.arguments()[2];
    g_name = app.arguments().value(4, "Motiz");
    g_pages = QJsonDocument::fromJson(fileBytes(g_in + "/szenen.json")).object();
    theme::load();

    { // PDF mit Notizen am Rand
        Shot s;
        s.show(L("Zellatmung", "Cell respiration"), biology(), 118);
        s.save("pdf-beschriften");
    }
    { // Handschrift und Schnellkreis
        Shot s;
        s.show(L("Mathe Mitschrift", "Math notes"), of({sheet(Template::Grid, "mathe"), blankPage(Template::Grid)}), 118);
        s.w->wheel()->show();
        s.w->wheel()->setExpanded(true);
        s.w->wheel()->move(s.w->wheel()->parentWidget()->width() - s.w->wheel()->width() - 10, s.w->wheel()->parentWidget()->height() - s.w->wheel()->height() - 10);
        s.w->wheel()->keepInside();
        s.save("mitschreiben");
    }
    { // Folien mit Platz zum Mitschreiben
        Shot s;
        s.show(L("Statistik Vorlesung", "Statistics lecture"), statistics(), 112);
        s.save("folien");
    }
    { // Formen mit Text, Schrift ändern
        Shot s;
        s.show(L("Schaubild", "Diagram"), of({sheet(Template::Dots, "schema"), blankPage(Template::Dots)}), 118);
        s.t()->setTool(Tool::Select);
        for (const ItemPtr &it : s.d()->page(0).items)
            if (it->text == L("Citratzyklus", "Citric acid cycle"))
                s.c()->select(0, {it});
        s.save("formen-und-schrift");
    }
    { // Seiten einer PDF aussuchen
        Shot s;
        s.show(L("Statistik Vorlesung", "Statistics lecture"), statistics(), 112);
        PagePicker *p = PagePicker::choose(s.w.get(), L("Welche Seiten?", "Which pages?"), pdf("folien.pdf"), true, [](const QVector<int> &, int) {});
        QTest::qWait(500);
        auto *range = p->findChild<QLineEdit *>();
        range->clear();
        QTest::keyClicks(range, "1-3, 5");
        QTest::qWait(300);
        p->list()->verticalScrollBar()->setValue(0);
        s.save("seiten-waehlen");
    }
    { // Startseite
        Shot s(false, {1360, 765});
        int age = 0;
        for (const auto &[n, st] : QVector<QPair<QString, DocState>>{{L("Vorlage Cornell", "Cornell template"), of({blankPage(Template::Cornell)})},
                                                                    {L("Diagramme", "Charts"), of({statistics().pages[1]})},
                                                                    {L("Packliste", "Checklist"), of({sheet(Template::Lined, "liste")})},
                                                                    {L("Aufgaben", "Exercises"), of({biology().pages[2]})},
                                                                    {L("Atmungskette", "Transport chain"), of({biology().pages[1]})},
                                                                    {L("Gartenplan", "Garden plan"), of({sheet(Template::Blank, "garten")})},
                                                                    {L("Schaubild", "Diagram"), of({sheet(Template::Dots, "schema")})},
                                                                    {L("Statistik", "Statistics"), statistics()},
                                                                    {L("Mathe Mitschrift", "Math notes"), of({sheet(Template::Grid, "mathe")})},
                                                                    {L("Zellatmung", "Cell respiration"), biology()}})
        {
            // Zuletzt geändert: die vorderen heute, die übrigen an den Tagen davor
            static const int hours[] = {170, 146, 122, 99, 75, 51, 29, 27, 4, 1};
            QFile f(s.put(n, st));
            if (f.open(QIODevice::ReadWrite))
                f.setFileTime(QDateTime(QDate::currentDate(), QTime(18, 42)).addSecs(-60 * (60 * hours[std::min(age, 9)] + 7 * age)), QFileDevice::FileModificationTime);
            f.close();
            ++age;
            StartPage::addRecent(f.fileName());
        }
        s.w->showStart();
        s.save("startseite");
    }
    { // Alle Seiten auf einen Blick
        Shot s(false, {1360, 765});
        DocState st = biology();
        st.pages << sheet(Template::Dots, "schema") << statistics().pages << sheet(Template::Grid, "mathe") << sheet(Template::Blank, "garten") << sheet(Template::Lined, "liste") << blankPage(Template::Cornell);
        s.show(L("Semesterordner", "Semester binder"), st);
        s.w->trigger("overview");
        s.save("alle-seiten");
    }
    { // Dunkel (Nummer 8)
        Shot s(true);
        s.show(L("Gartenplan", "Garden plan"), of({sheet(Template::Blank, "garten"), blankPage(Template::Blank)}), 118);
        s.save("dunkel");
    }
    { // Inhaltsverzeichnis und Lesezeichen. Kleines Fenster: die Leiste soll groß zu sehen sein
        Shot s(false, {1120, 680});
        s.show(L("Zellatmung", "Cell respiration"), biology(), 100);
        s.d()->setMark(1, true, L("Für die Klausur", "For the exam"));
        s.d()->setMark(2, true);
        auto *side = s.w->findChild<Sidebar *>();
        side->showContents();
        if (!QTest::qWaitFor([&] { return !s.w->findChild<Contents *>()->toc().isEmpty(); }, 8000))
            qFatal("kein Verzeichnis");
        s.d()->saveNow();
        s.save("inhalt");
    }
    { // Suche in allen Dateien
        Shot s(false, {1120, 630});
        paths::setLibrary(home.path() + "/Motiz"); // schöner Pfad im Bild
        s.put(L("Biologie/Zellatmung", "Biology/Cell respiration"), biology());
        s.put(L("Biologie/Schaubild", "Biology/Diagram"), of({sheet(Template::Dots, "schema")}));
        s.put(L("Statistik", "Statistics"), statistics());
        s.w->showStart();
        auto *p = s.w->findChild<StartPage *>();
        QTest::mouseClick(p->searchField(), Qt::LeftButton);
        QTest::keyClicks(p->searchField(), L("Atmungskette", "transport chain"));
        if (!QTest::qWaitFor([&] { return !p->results()->running() && p->results()->rows().size() > 3; }, 8000))
            qFatal("nichts gefunden");
        for (const QString &r : p->results()->rows())
            qInfo("%s", qPrintable(r));
        s.save("suche");
    }
    return 0;
}
