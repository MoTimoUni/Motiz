// Bildschirmfotos für den Microsoft Store: die echte App mit Beispielinhalten aus szenen.py.
// Aufruf: store_bilder <Ordner von szenen.py> <Zielordner> <de|en> [Name der App] [plakat [Bilder …]]     Größe über QT_SCALE_FACTOR
// Ohne plakat entstehen ganze Fenster (für die Website), mit plakat die Aufnahmen, die plakate.py mit Überschriften versieht.
#include "uihelpers.h"

#include "core/Language.h"
#include "pdf/Handout.h"
#include "ui/Contents.h"
#include "ui/FileSearch.h"
#include "ui/Files.h"
#include "ui/Stretcher.h"

#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

static QJsonObject g_pages;
static QString g_in, g_out, g_name;
static int g_shots = 0;
static bool g_numbers = true;
static QJsonObject g_spots;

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
// Skript ohne Rand: rechts ist die Seite schon ein Stück breiter und beschrieben
static DocState memory(double space)
{
    DocState st = PdfSource::stateFor(pdf("voll.pdf"));
    for (PagePtr &p : st.pages) {
        PageState n = *p;
        n.ext.r = n.size.width() * space;
        n.ext.tpl = Template{Template::Grid};
        p = std::make_shared<const PageState>(std::move(n));
    }
    st.pages[0] = withItems(st.pages[0], load("voll"));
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
        const QString f = g_out + "/" + (g_numbers ? QString::number(++g_shots) + "-" : QString()) + name + ".png";
        if (!i.save(f))
            qFatal("%s lässt sich nicht schreiben", qPrintable(f));
        qInfo("%s %dx%d", qPrintable(f), i.width(), i.height());
        if (QFile j(f.chopped(3) + "json"); !g_spots.isEmpty() && (!j.open(QIODevice::WriteOnly) || j.write(QJsonDocument(g_spots).toJson()) < 3))
            qFatal("%s lässt sich nicht schreiben", qPrintable(j.fileName()));
        g_spots = {};
    }
};

// ---------------------------------------------------------------- Aufnahmen für die Bilder mit Überschrift
// Stelle im nächsten Bild, an der plakate.py etwas anlegt: Anteile an Breite und Höhe, gespeichert neben dem Bild
static void spot(const Shot &s, const QString &name, const QPointF &onCanvas)
{
    const QPointF p = s.c()->mapTo(s.w.get(), onCanvas);
    g_spots[name] = QJsonArray{p.x() / s.w->width(), p.y() / s.w->height()};
}

// Hinter dem letzten Buchstaben der Handschrift in diesem Bereich der ersten Seite
static QPointF afterInk(const Shot &s, const QRectF &area)
{
    QRectF all;
    for (const ItemPtr &it : s.d()->page(0).items)
        if (it->type == ItemType::Stroke && area.contains(it->bounds.center()))
            all |= it->bounds;
    if (all.isEmpty())
        qFatal("keine Handschrift gefunden");
    return s.c()->mapFromPage(0, all.bottomRight() + QPointF(5, -2));
}

static void posters(const QStringList &only) // only: nur diese, sonst alle
{
    const auto wanted = [&](const char *name) { return only.isEmpty() || only.contains(name); };
    const QSize size(1180, 760);
    const auto sideOff = [](Shot &s) { QTest::mouseClick(s.w->findChild<QWidget *>("btn-sidebar"), Qt::LeftButton); };
    if (wanted("breiter")) { // Seite breiter ziehen: der Griff ist gerade gefasst
        Shot s(false, size);
        s.show(L("Gedächtnis", "Memory"), memory(0.955));
        sideOff(s);
        QTest::qWait(400);
        emit s.w->findChild<ExtendPanel *>()->stretch(0, Template{Template::Grid}, ExtendPanel::AllPages);
        QTest::qWait(700);
        auto *st = s.w->findChild<Stretcher *>();
        const double scale = (s.c()->width() - 62) / (595 * 2.0);
        s.c()->showAt(0, {0, 16}, {16, double(s.c()->insets().top())}, scale, false);
        QTest::qWait(300);
        const QPoint from = st->grip().toPoint(), to(qRound(16 + 595 * 2 * scale), from.y());
        QTest::mousePress(st, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(st, from + (to - from) * i / 10);
        spot(s, "griff", st->grip());
        spot(s, "links", s.c()->mapFromPage(0, {0, 0}));
        spot(s, "kante", s.c()->mapFromPage(0, {595, 0}));
        s.save("breiter");
        QTest::mouseRelease(st, Qt::LeftButton, {}, to);
    }
    if (wanted("schreiben")) { // In die PDF schreiben
        Shot s(false, size);
        s.show(L("Zellatmung", "Cell respiration"), biology());
        s.c()->showAt(0, {28, 64}, {10, double(s.c()->insets().top())}, (s.c()->width() - 20) / 556.0, false);
        spot(s, "stift", afterInk(s, {410, 214, 185, 24}));
        s.save("schreiben");
    }
    if (wanted("folien")) { // Folien
        Shot s(false, size);
        s.show(L("Statistik Vorlesung", "Statistics lecture"), statistics());
        s.c()->showAt(0, {0, 26}, {double(s.c()->width() - 595 * 1.34) / 2, double(s.c()->insets().top())}, 1.34, false);
        spot(s, "stift", afterInk(s, {330, 146, 260, 24}));
        s.save("folien");
    }
    if (wanted("stifte")) { // Schnellkreis
        Shot s(false, size);
        s.show(L("Mathe Mitschrift", "Math notes"), of({sheet(Template::Grid, "mathe"), blankPage(Template::Grid)}));
        sideOff(s);
        QTest::qWait(400);
        s.c()->showAt(0, {36, 26}, {24, double(s.c()->insets().top())}, 1.5, false);
        QuickWheel *wheel = s.w->wheel();
        wheel->hide();
        s.save("stifte");
        // Der Kreis kommt für sich ins Bild, plakate.py legt ihn vergrößert daneben
        wheel->show();
        wheel->setExpanded(true);
        QTest::qWait(500);
        QImage alone(wheel->size() * s.w->devicePixelRatio(), QImage::Format_ARGB32_Premultiplied);
        alone.setDevicePixelRatio(s.w->devicePixelRatio());
        alone.fill(Qt::transparent);
        wheel->render(&alone, {}, {}, QWidget::DrawChildren);
        if (!alone.save(g_out + "/kreis.png"))
            qFatal("kreis.png lässt sich nicht schreiben");
    }
    if (wanted("formen")) { // Aus groben Strichen werden Formen, erkannt von Motiz selbst
        Shot s(false, size);
        ItemList all = load("skizze");
        const QColor line[] = {"#1E8E5A", "#2F6FDE", "#B7791F", "#7A4BD0"}, fill[] = {"#D6F5E4", "#DCE9FF", "#FCE7B2", "#EBE1FF"}, ink[] = {"#0E5434", "#173E8C", "#6B4500", "#43218A"};
        const QString text[] = {L("Start", "Start"), L("Lernen", "Study"), L("Müde?", "Tired?"), L("Pause", "Break")};
        QVector<QRectF> boxes;
        for (int i = 0; i < 4; ++i) {
            const ItemList rough = load(QStringLiteral("grob%1").arg(i));
            all << rough;
            const ItemPtr clean = recognizeShape(*rough.first());
            if (!clean || clean->type != ItemType::Shape)
                qFatal("Form %d nicht erkannt", i);
            Item it = *clean;
            it.rect.translate(0, 150);
            it.color = line[i];
            it.fill = fill[i];
            it.textColor = ink[i];
            it.width = 2.2;
            it.text = text[i];
            it.fontSize = 19;
            it.bold = true;
            if (it.shape == ShapeKind::Triangle || it.shape == ShapeKind::Diamond)
                it.fontSize = 16;
            boxes << it.rect;
            all << finalize(it);
        }
        for (int i = 0; i < 3; ++i) {
            Item a;
            a.type = ItemType::Shape;
            a.shape = ShapeKind::Arrow;
            a.color = QColor("#222A3A");
            a.width = 2.2;
            const float y = float(boxes[1].center().y()), x0 = float(boxes[i].right() + 6), x1 = float(boxes[i + 1].left() + (i == 2 ? 12 : -6));
            a.pts = {{x0, y, 0.5f}, {x1, y, 0.5f}};
            all << finalize(a);
        }
        s.show(L("Lernplan", "Study plan"), of({withItems(blankPage(Template::Dots), all), blankPage(Template::Dots)}));
        sideOff(s);
        QTest::qWait(400);
        s.c()->showAt(0, {10, 8}, {double(s.c()->width() - 590 * 1.5) / 2, double(s.c()->insets().top())}, 1.5, false);
        spot(s, "stift", s.c()->mapFromPage(0, {526, 54}));
        s.save("formen");
    }
    if (wanted("infinity")) { // Infinity: überblicken und in die Erde hinein
        Shot s(true, size);
        auto w = std::make_shared<inf::World>();
        w->paper = Template{Template::Dots, 0, QColor(0x33, 0x3E, 0x78), QColor(0x12, 0x18, 0x3C)};
        const auto main = std::make_shared<const inf::Frame>();
        const QJsonArray home = g_pages["erde-ort"].toArray()[0].toObject()["at"].toArray();
        const QPointF at(home[0].toDouble(), home[1].toDouble());
        const auto deep = std::make_shared<const inf::Frame>(main->at(at).scaled(home[2].toDouble() / 300));
        QVector<inf::Thing> things;
        for (const ItemPtr &it : load("weltall"))
            things << inf::thing(it, main);
        for (const ItemPtr &it : load("erde"))
            things << inf::thing(it, deep);
        *w = w->appended(things);
        DocState st;
        st.world = w;
        st.view = main;
        st.pages << inf::overviewPage(*w);
        s.show(L("Sonnensystem", "Solar system"), st);
        const auto look = [&](const inf::Frame &f, const QRectF &box) {
            s.c()->flyTo(s.c()->framed(f, box), false);
            QTest::qWait(900);
        };
        look(*main, {-700, -345, 1560, 830});
        const inf::Sight there = inf::sight(*deep, *s.d()->sheet().frame());
        spot(s, "erde", s.c()->mapFromPage(0, there.map(QPointF(0, 0))));
        spot(s, "rand", s.c()->mapFromPage(0, there.map(QPointF(300, 0))));
        s.save("infinity");
        look(*deep, {-330, -330, 660, 660});
        s.save("infinity-nah");
    }
    if (wanted("startseite")) { // Startseite
        Shot s(false, {1274, 820});
        int age = 0;
        for (const auto &[n, st] : QVector<QPair<QString, DocState>>{{L("Packliste", "Checklist"), of({sheet(Template::Lined, "liste")})},
                                                                    {L("Atmungskette", "Transport chain"), of({biology().pages[1]})},
                                                                    {L("Schaubild", "Diagram"), of({sheet(Template::Dots, "schema")})},
                                                                    {L("Gartenplan", "Garden plan"), of({sheet(Template::Blank, "garten")})},
                                                                    {L("Statistik", "Statistics"), statistics()},
                                                                    {L("Gedächtnis", "Memory"), memory(1)},
                                                                    {L("Mathe Mitschrift", "Math notes"), of({sheet(Template::Grid, "mathe")})},
                                                                    {L("Zellatmung", "Cell respiration"), biology()}})
        {
            static const int hours[] = {99, 75, 51, 29, 27, 6, 4, 1};
            QFile f(s.put(n, st));
            if (f.open(QIODevice::ReadWrite))
                f.setFileTime(QDateTime(QDate::currentDate(), QTime(18, 42)).addSecs(-60 * (60 * hours[std::min(age, 7)] + 7 * age)), QFileDevice::FileModificationTime);
            f.close();
            ++age;
            StartPage::addRecent(f.fileName());
        }
        s.w->showStart();
        const QWidget *paper = s.w->findChild<QWidget *>("paper-infinity")->parentWidget()->childAt(s.w->findChild<QWidget *>("paper-infinity")->geometry().center() - QPoint(2 * s.w->findChild<QWidget *>("paper-infinity")->width(), 0));
        const QPointF tip = paper->mapTo(s.w.get(), QPointF(paper->width() * 0.6, paper->height() * 0.52));
        g_spots["stift"] = QJsonArray{tip.x() / s.w->width(), tip.y() / s.w->height()};
        s.save("startseite");
    }
    if (wanted("suche")) { // Suche in allen Dateien
        Shot s(false, {1060, 690});
        paths::setLibrary(sys::home() + "/Motiz"); // schöner Pfad im Bild
        s.put(L("Biologie/Zellatmung", "Biology/Cell respiration"), biology());
        s.put(L("Biologie/Schaubild", "Biology/Diagram"), of({sheet(Template::Dots, "schema")}));
        s.put(L("Statistik", "Statistics"), statistics());
        s.w->showStart();
        auto *p = s.w->findChild<StartPage *>();
        QTest::mouseClick(p->searchField(), Qt::LeftButton);
        QTest::keyClicks(p->searchField(), L("Atmungskette", "transport chain"));
        if (!QTest::qWaitFor([&] { return !p->results()->running() && p->results()->rows().size() > 3; }, 8000))
            qFatal("nichts gefunden");
        s.save("suche");
    }
}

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
    if (app.arguments().value(5) == "plakat") {
        g_numbers = false;
        posters(app.arguments().mid(6));
        return 0;
    }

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
