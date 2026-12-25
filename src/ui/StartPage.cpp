#include "StartPage.h"
#ifdef Q_OS_WASM
#include "web/Web.h"
#endif

#include "FileSearch.h"
#include "Keyboard.h"
#include "Panels.h"
#include "Theme.h"
#include "core/Document.h"
#include "core/Platform.h"
#include "core/Sync.h"

#include <QBoxLayout>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <cmath>

// Blatt, das zu den Rändern hin ausläuft und dessen Punkte nach innen immer kleiner werden
static void paintEndless(QPainter &p, const QRectF &q)
{
    const theme::Colors &c = theme::colors();
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath edge;
    edge.addRoundedRect(q, 8, 8);
    p.setPen(QPen(c.border, 1.2));
    p.setBrush(Qt::white);
    p.drawPath(edge);
    p.setClipPath(edge);
    p.setPen(Qt::NoPen);
    for (int ring = 0; ring < 6; ++ring) {
        const double r = 62 * std::pow(0.66, ring), dot = 2.6 * std::pow(0.74, ring);
        p.setBrush(QColor(0xA9, 0xB9, 0xCC));
        for (int i = 0; i < 14; ++i) {
            const double a = (i + ring * 0.5) * 2 * M_PI / 14;
            p.drawEllipse(q.center() + QPointF(std::cos(a) * r, std::sin(a) * r), dot, dot);
        }
    }
    p.setBrush(QColor(255, 255, 255, 215));
    p.drawEllipse(q.center(), 24, 24);
    theme::icon(p, "infinity", q.center(), 38, theme::accents()[theme::accent()].light);
    p.restore();
}

StartPage::StartPage(QWidget *parent) : QWidget(parent)
{
    setObjectName("start");
    m_main = new QBoxLayout(QBoxLayout::LeftToRight, this);
    m_main->setContentsMargins(0, 0, 0, 0);
    m_main->setSpacing(0);

    // Navigation links, im Hochformat oben
    m_rail = new QWidget;
    m_railBox = new QBoxLayout(QBoxLayout::TopToBottom, m_rail);
    m_railBox->setSpacing(4);
    m_brand = new QLabel("Motiz");
    m_brand->setObjectName("sheetTitle");
    m_railBox->addWidget(m_brand);
    const QPair<const char *, QString> nav[] = {{"clock", tr("Zuletzt")}, {"notebook", tr("Meine Notizen")}, {"cloud", tr("pCloud")}};
    for (int i = 0; i < 3; ++i) {
        auto *b = new TextButton(nav[i].second, TextButton::Plain, nav[i].first);
        b->setLeft(true);
        b->setHeightPx(50);
        b->setObjectName(QStringLiteral("nav-%1").arg(i));
        b->setToolTip(nav[i].second);
        b->setAccessibleName(nav[i].second);
        connect(b, &QAbstractButton::clicked, this, [this, i] { setTab(i); });
        m_railBox->addWidget(b);
        m_nav << b;
    }
#ifdef Q_OS_WASM
    m_nav[2]->hide(); // pCloud gibt es im Browser noch nicht
#endif
    m_railBox->addStretch(1);
    m_coffee = coffeeButton();
    m_coffee->setLeft(true);
    m_railBox->addWidget(m_coffee);
    m_settings = new TextButton(tr("Einstellungen"), TextButton::Plain, "settings");
    m_settings->setLeft(true);
    m_settings->setHeightPx(50);
    m_settings->setObjectName("nav-settings");
    connect(m_settings, &QAbstractButton::clicked, this, [this] { emit openSettings(false); });
    m_railBox->addWidget(m_settings);
    m_main->addWidget(m_rail);

    auto *content = new QWidget;
    m_content = new QVBoxLayout(content);
    m_content->setContentsMargins(20, 18, 14, 0);
    m_content->setSpacing(10);
    m_main->addWidget(content, 1);

    // Neue Notiz: Papier antippen genügt. Beim Suchen macht das Platz für die Ergebnisse
    m_new = new QWidget;
    auto *v = new QVBoxLayout(m_new);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    m_content->addWidget(m_new);
    auto *head = new QHBoxLayout;
    head->setContentsMargins(8, 0, 8, 0);
    auto *nl = new QLabel(tr("Neue Notiz"));
    nl->setObjectName("section");
    head->addWidget(nl, 1);
    auto *open = new TextButton(tr("PDF öffnen"), TextButton::Primary, "folder");
    open->setObjectName("open-pdf");
    connect(open, &QAbstractButton::clicked, this, &StartPage::openPdf);
    head->addWidget(open);
    v->addLayout(head);
    m_papers = new QWidget;
    m_papers->setObjectName("clear");
    auto *row = new QHBoxLayout(m_papers);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);
    for (const Template::Kind k : {Template::Grid, Template::Lined, Template::Dots, Template::Blank, Template::Cornell, Template::LinedMargin, Template::Music}) {
        auto *t = new Tile(templateShort(k), {108, 152}, [k](QPainter &p, const QRectF &r, bool) {
            QRectF q(0, 0, 80, 108);
            q.moveCenter(r.center() + QPointF(0, 1));
            Template x;
            x.kind = k;
            paintPaper(p, q, x, k == Template::Music ? 5 : 11);
        });
        t->setObjectName("paper-" + QString::number(int(k)));
        connect(t, &QAbstractButton::clicked, this, [this, k] { emit newNote(int(k)); });
        row->addWidget(t);
        if (k == Template::Blank) { // gleich hinter den gewöhnlichen Papieren, dort sieht man es immer
            auto *e = new Tile("Infinity", {108, 152}, [](QPainter &p, const QRectF &r, bool) {
                QRectF q(0, 0, 80, 108);
                q.moveCenter(r.center() + QPointF(0, 1));
                paintEndless(p, q);
            });
            e->setObjectName("paper-infinity");
            e->setToolTip(tr("Endlose Fläche ohne Seiten: so weit hinein und hinaus zoomen, wie du willst"));
            connect(e, &QAbstractButton::clicked, this, &StartPage::newEndless);
            row->addWidget(e);
        }
    }
    auto *more = new Tile(tr("Anpassen"), {108, 152}, [](QPainter &p, const QRectF &r, bool) {
        QRectF q(0, 0, 80, 108);
        q.moveCenter(r.center() + QPointF(0, 1));
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(theme::colors().dim, 1.6, Qt::DashLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(q, 8, 8);
        theme::icon(p, "settings", q.center(), 28, theme::colors().dim);
    });
    more->setObjectName("paper-more");
    connect(more, &QAbstractButton::clicked, this, [this, more] { emit newNoteWithTemplate(more); });
    row->addWidget(more);
    row->addStretch(1);
    auto *area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->viewport()->setAutoFillBackground(false);
    area->setWidget(m_papers);
    m_papers->setAutoFillBackground(false);
    area->setFixedHeight(156);
    Flick::on(area);
    v->addWidget(area);
    v = m_content;

    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(8, 6, 8, 0);
    bar->setSpacing(6);
    m_up = new IconButton("left", tr("Zurück"));
    connect(m_up, &QAbstractButton::clicked, this, [this] {
        m_dir[m_tab] = QFileInfo(m_dir[m_tab]).path();
        fill();
    });
    bar->addWidget(m_up);
    m_title = new QLabel;
    m_title->setObjectName("section");
    bar->addWidget(m_title, 1);
    m_newFolder = new IconButton("newfolder", tr("Neuer Ordner"));
    connect(m_newFolder, &QAbstractButton::clicked, this, [this] {
        Sheet::ask(this, tr("Neuer Ordner"), {}, {}, tr("Anlegen"), [this](const QString &t) {
            const QString n = sys::safeName(t);
            if (!n.isEmpty() && !QDir(m_dir[m_tab]).mkdir(n))
                emit message(tr("Der Ordner konnte nicht angelegt werden."));
            fill();
        });
    });
    m_grid = new FileGrid(true);
    bar->addWidget(m_view = m_grid->viewButton());
    bar->addWidget(m_newFolder);
    m_filter = new QLineEdit;
    m_filter->setObjectName("search-files");
    connect(m_filter, &QLineEdit::textChanged, this, &StartPage::fill);
    connect(m_filter, &QLineEdit::returnPressed, this, &StartPage::startSearch);
    bar->addWidget(m_filter);
    m_clear = new IconButton("close", tr("Suche beenden"));
    m_clear->setObjectName("search-end");
    connect(m_clear, &QAbstractButton::clicked, this, &StartPage::endSearch);
    bar->addWidget(m_clear);
    m_delay.setSingleShot(true);
    m_delay.setInterval(250);
    connect(&m_delay, &QTimer::timeout, this, &StartPage::startSearch);
    v->addLayout(bar);

    v->addWidget(m_grid, 1);
    m_empty = dimLabel({});
    m_empty->setAlignment(Qt::AlignCenter);
    v->addWidget(m_empty, 1);
    m_find = new FileSearch;
    m_find->hide();
    v->addWidget(m_find, 1);
    connect(m_find, &FileSearch::openFile, this, &StartPage::openFile);
    connect(m_find, &FileSearch::openHit, this, &StartPage::openHit);
    connect(m_find, &FileSearch::openFolder, this, &StartPage::showFolder);
    connect(m_find, &FileSearch::menuRequested, this, &StartPage::menu);
    connect(m_grid, &FileGrid::picked, this, [this](const QString &p, bool dir) {
        if (!dir)
            return emit openFile(p);
        m_dir[m_tab] = p;
        fill();
        m_grid->verticalScrollBar()->setValue(0);
    });
    connect(m_grid, &FileGrid::menuRequested, this, &StartPage::menu);
    m_tab = std::clamp(QSettings().value("start/tab").toInt(), 0, 2);
    m_open = QSettings().value("start/rail", true).toBool();
    arrange();
    refresh();
}

void StartPage::arrange()
{
    // Schmales Fenster: Navigation als Zeile oben, ohne Schriftzug
    m_main->setDirection(m_narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_railBox->setDirection(m_narrow ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    m_railBox->setContentsMargins(m_narrow ? QMargins(12, 8, 12, 0) : QMargins(14, 18, 14, 14));
    const bool slim = !m_narrow && !m_open; // eingeklappt: nur die Symbole, an derselben Stelle
    const int w = slim ? 78 : 216;
    m_rail->setMinimumWidth(m_narrow ? 0 : w);
    m_rail->setMaximumWidth(m_narrow ? QWIDGETSIZE_MAX : w);
    m_brand->setVisible(!m_narrow);
    m_brand->setText(slim ? " " : "Motiz");
    for (TextButton *b : std::as_const(m_nav))
        b->setText(slim ? QString() : b->accessibleName());
    m_brand->setContentsMargins(10, 0, 0, 14);
    m_settings->setText(m_narrow || slim ? QString() : tr("Einstellungen"));
    m_coffee->setText(m_narrow || slim ? QString() : "Gift me a coffee");
    m_filter->setFixedWidth(m_narrow ? 190 : 270);
    m_filter->setPlaceholderText(m_narrow ? tr("Suchen") : tr("In allen Dateien suchen"));
}

void StartPage::setRailOpen(bool on)
{
    m_open = on;
    QSettings().setValue("start/rail", on);
    arrange();
}

void StartPage::resizeEvent(QResizeEvent *)
{
    if (const bool n = width() < kNarrow; n != m_narrow) {
        m_narrow = n;
        arrange();
    }
}

void StartPage::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), theme::colors().bar);
}

QString StartPage::targetFolder() const
{
    if (m_tab == 0 || m_dir[m_tab].isEmpty())
        return paths::library();
    // In pCloud keinen Unterordner geöffnet heißt: kein Ordner gewählt. Dann gilt der Ordner, den der Benutzer für seine
    // Notizen bestimmt hat; ist der Abgleich an, kommen sie von dort auch nach pCloud.
    if (m_tab == 2 && topOfCloud())
        return paths::library();
    // Gelöschter oder schreibgeschützter Ordner: dort ließe sich die Notiz nie speichern
    const QFileInfo dir(m_dir[m_tab]);
    return dir.isDir() && dir.isWritable() ? m_dir[m_tab] : paths::library();
}

bool StartPage::topOfCloud() const
{
    const QString dir = QDir::cleanPath(m_dir[2]);
    return dir == QDir::cleanPath(findPCloudDrive()) || dir == QDir::cleanPath(SyncConfig::load().folder);
}

void StartPage::setKeyboard(int h)
{
    m_content->setContentsMargins(20, 18, 14, m_filter->text().trimmed().isEmpty() ? 0 : h);
}

void StartPage::endSearch()
{
    m_filter->clear();
}

void StartPage::startSearch()
{
    m_delay.stop();
    const QString needle = m_filter->text().simplified();
    if (needle.isEmpty() || needle == m_searched)
        return;
    m_searched = needle;
    // Der eigene Ordner immer, von pCloud der gerade geöffnete. Ganz pCloud zu lesen hieße, alles herunterzuladen.
    QVector<TextIndex::Place> l{{paths::library()}};
    QString hint;
    if (m_tab == 2 && !m_dir[2].isEmpty()) {
        const bool all = QDir::cleanPath(m_dir[2]) == QDir::cleanPath(findPCloudDrive());
        l << TextIndex::Place{m_dir[2], all};
        if (all)
            hint = tr("In pCloud nur nach Namen. Öffne dort einen Ordner, um auch im Text zu suchen.");
    }
    m_find->search(needle, l, recentFiles(), hint);
}

void StartPage::showFolder(const QString &path)
{
    const QString lib = paths::library();
    m_tab = path == lib || sys::under(path, lib) ? 1 : 2;
    m_dir[m_tab] = path;
    endSearch();
    fill();
}

void StartPage::setTab(int t)
{
    if (!m_filter->text().isEmpty()) {
        const QSignalBlocker b(m_filter);
        m_filter->clear();
    }
    if (t == m_tab) // erneut antippen führt zurück an den Anfang
        m_dir[t].clear();
    m_tab = t;
    QSettings().setValue("start/tab", t);
    refresh();
    if (t == 2 && m_dir[2].isEmpty())
        emit openSettings(true);
}

void StartPage::reveal(const QString &path)
{
    const QString dir = QFileInfo(path).path(), lib = paths::library();
    if (dir != lib && !sys::under(dir, lib) && !(!m_dir[2].isEmpty() && dir.startsWith(m_dir[2])))
        return FilePicker::choose(this, FilePicker::Pdf, tr("PDF öffnen"), dir, [this](const QString &f) { emit openFile(f); }), void();
    showFolder(dir);
}

void StartPage::refresh()
{
    if (const QString lib = paths::library(); m_dir[1] != lib && (!sys::under(m_dir[1], lib) || !QFileInfo(m_dir[1]).isDir()))
        m_dir[1] = lib; // auch, wenn gerade ein anderer Notizordner eingestellt wurde
    const SyncConfig s = SyncConfig::load();
    if (m_dir[2].isEmpty() || !QFileInfo(m_dir[2]).isDir())
        m_dir[2] = s.mode == SyncConfig::Folder && QFileInfo(s.folder).isDir() ? s.folder : findPCloudDrive();
    fill();
}

void StartPage::addRecent(const QString &path)
{
    QSettings s;
    QStringList r = s.value("recent").toStringList();
    r.removeAll(path);
    r.prepend(path);
    s.setValue("recent", QStringList(r.mid(0, 40)));
}

void StartPage::replaceRecent(const QString &from, const QString &to)
{
    QSettings s;
    QStringList r = s.value("recent").toStringList();
    for (QString &p : r)
        if (p == from)
            p = to;
    s.setValue("recent", r);
}

void StartPage::fill()
{
    for (int i = 0; i < 3; ++i)
        m_nav[i]->setOn(i == m_tab);
    const QString dir = m_dir[m_tab];
    const bool find = !m_filter->text().trimmed().isEmpty();
    m_new->setVisible(!find);
    m_find->setVisible(find);
    m_clear->setVisible(find);
    if (find) {
        for (QWidget *w : std::initializer_list<QWidget *>{m_up, m_view, m_newFolder, m_grid, m_empty})
            w->hide();
        m_title->setText(tr("Suche"));
        setKeyboard(Keyboard::height()); // sie war schon vor dem ersten Buchstaben da
        if (m_filter->text().simplified() != m_searched)
            m_delay.start();
        return;
    }
    m_delay.stop();
    m_searched.clear();
    m_find->stop();
    setKeyboard(0);
    QVector<QFileInfo> files;
    if (m_tab == 0) {
        for (const QString &p : recentFiles())
            files << QFileInfo(p);
    } else if (!dir.isEmpty()) {
        files = listFolder(dir, {"*.pdf"});
    }
    const SyncConfig s = SyncConfig::load();
    const bool root = m_tab == 0 || dir.isEmpty() || dir == paths::library() || dir == findPCloudDrive() || (m_tab == 2 && dir == s.folder);
    m_up->setVisible(!root);
    m_newFolder->setVisible(m_tab != 0 && !dir.isEmpty());
    m_title->setText(!root ? QFileInfo(dir).fileName() : m_tab == 0 ? tr("Zuletzt benutzt") : m_tab == 1 ? tr("Meine Notizen") : tr("pCloud"));
    m_view->show();
    m_grid->setList(FileGrid::wantsList()); // vielleicht gerade in der Dateiauswahl umgestellt
    m_grid->setFiles(files);
    m_grid->setVisible(!files.isEmpty());
    m_empty->setVisible(files.isEmpty());
    m_empty->setText(m_tab == 2 && dir.isEmpty() && s.mode == SyncConfig::Rclone
                         ? tr("Deine Notizen werden direkt mit pCloud abgeglichen und stehen unter „Meine Notizen“.")
                     : m_tab == 2 && dir.isEmpty() ? tr("pCloud Drive ist hier nicht eingehängt.\nIn den Einstellungen kannst du pCloud verbinden.")
                                                 : tr("Noch nichts hier. Tippe oben ein Papier an oder öffne eine PDF."));
}

void StartPage::menu(const QString &path, const QRect &part)
{
    const QFileInfo f(path);
    const bool dir = f.isDir(), find = m_find->isVisible();
    QVector<MenuItem> l;
    const auto changed = [this] {
        m_searched.clear(); // auch das Ergebnis der Suche ist überholt
        fill();
    };
    if (!dir)
        l << MenuItem{"pen", tr("Öffnen"), [=, this] { emit openFile(path); }};
    l << MenuItem{"rename", tr("Umbenennen"), [=, this] {
        Sheet::ask(this, tr("Umbenennen"), {}, dir ? f.fileName() : f.completeBaseName(), tr("Umbenennen"), [=, this](const QString &t) {
            const QString n = sys::safeName(t), to = f.path() + "/" + n + (dir ? "" : ".pdf");
            if (n.isEmpty() || to == path)
                return;
            if (QFileInfo::exists(to) || !QFile::rename(path, to))
                emit message(tr("Umbenennen nicht möglich. Gibt es den Namen schon?"));
            else
                replaceRecent(path, to);
#ifdef Q_OS_WASM
            if (!dir)
                web::moved(path, to);
#endif
            changed();
        });
    }};
    if (!dir)
        l << MenuItem{"duplicate", tr("Kopie anlegen"), [=, this] {
            if (!QFile::copy(path, paths::freeName(f.path() + "/" + f.completeBaseName() + tr(" (Kopie)") + ".pdf")))
                emit message(tr("Die Kopie konnte nicht angelegt werden."));
            changed();
        }};
    if (m_tab == 0 || find)
        l << MenuItem{"folder", tr("Im Ordner zeigen"), [=, this] { reveal(path); }};
    if (m_tab == 0 && !find) {
        l << MenuItem{"close", tr("Aus der Liste nehmen"), [=, this] {
            QSettings s;
            QStringList r = s.value("recent").toStringList();
            r.removeAll(path);
            s.setValue("recent", r);
            fill();
        }};
    }
#ifdef Q_OS_WASM
    // Ein Papierkorb, in den man nicht hineinschauen kann, nützt nichts
    MenuItem del{"trash", tr("Löschen"), [=, this] {
        if (web::confirm(tr("„%1“ endgültig aus diesem Browser löschen?").arg(dir ? f.fileName() : f.completeBaseName())) &&
            !(dir ? QDir(path).removeRecursively() : QFile::remove(path)))
#else
    MenuItem del{"trash", tr("In den Papierkorb"), [=, this] {
        if (!QFile::moveToTrash(path))
#endif
            emit message(tr("Konnte nicht in den Papierkorb verschoben werden."));
        changed();
    }};
    del.danger = true;
    l << MenuItem{} << del;
    Menu::open(find ? static_cast<QWidget *>(m_find->list()) : m_grid, l, dir ? f.fileName() : f.completeBaseName(), 1, part);
}
