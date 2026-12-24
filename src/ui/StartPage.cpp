#include "StartPage.h"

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
        connect(b, &QAbstractButton::clicked, this, [this, i] { setTab(i); });
        m_railBox->addWidget(b);
        m_nav << b;
    }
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
    auto *v = new QVBoxLayout(content);
    v->setContentsMargins(20, 18, 14, 0);
    v->setSpacing(10);
    m_main->addWidget(content, 1);

    // Neue Notiz: Papier antippen genügt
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
    bar->addWidget(m_newFolder);
    m_filter = new QLineEdit;
    m_filter->setPlaceholderText(tr("Suchen"));
    m_filter->setFixedWidth(210);
    connect(m_filter, &QLineEdit::textChanged, this, &StartPage::fill);
    bar->addWidget(m_filter);
    v->addLayout(bar);

    m_grid = new FileGrid(true);
    v->addWidget(m_grid, 1);
    m_empty = dimLabel({});
    m_empty->setAlignment(Qt::AlignCenter);
    v->addWidget(m_empty, 1);
    connect(m_grid, &FileGrid::picked, this, [this](const QString &p, bool dir) {
        if (!dir)
            return emit openFile(p);
        m_dir[m_tab] = p;
        fill();
        m_grid->verticalScrollBar()->setValue(0);
    });
    connect(m_grid, &FileGrid::menuRequested, this, &StartPage::menu);
    m_tab = std::clamp(QSettings().value("start/tab").toInt(), 0, 2);
    arrange();
    refresh();
}

void StartPage::arrange()
{
    // Schmales Fenster: Navigation als Zeile oben, ohne Schriftzug
    m_main->setDirection(m_narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_railBox->setDirection(m_narrow ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    m_railBox->setContentsMargins(m_narrow ? QMargins(12, 8, 12, 0) : QMargins(14, 18, 14, 14));
    m_rail->setMinimumWidth(m_narrow ? 0 : 216);
    m_rail->setMaximumWidth(m_narrow ? QWIDGETSIZE_MAX : 216);
    m_brand->setVisible(!m_narrow);
    m_brand->setContentsMargins(10, 0, 0, 14);
    m_settings->setText(m_narrow ? QString() : tr("Einstellungen"));
    m_coffee->setText(m_narrow ? QString() : "Gift me a coffee");
    m_filter->setFixedWidth(m_narrow ? 150 : 210);
}

void StartPage::resizeEvent(QResizeEvent *)
{
    if (const bool n = width() < 900; n != m_narrow) {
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
    // Nur bis zur obersten Ebene von pCloud geblättert heißt: kein Ordner gewählt. Dort soll nichts lose herumliegen.
    if (const QString drive = findPCloudDrive(); m_tab == 2 && !drive.isEmpty() && QDir::cleanPath(m_dir[2]) == QDir::cleanPath(drive)) {
        if (SyncConfig::load().mode != SyncConfig::Off)
            return paths::library(); // der Abgleich bringt sie an den richtigen Ort
        const QString d = SyncConfig::folderFor({}, drive);
        return QDir().mkpath(d) ? d : paths::library();
    }
    // Gelöschter oder schreibgeschützter Ordner: dort ließe sich die Notiz nie speichern
    const QFileInfo dir(m_dir[m_tab]);
    return dir.isDir() && dir.isWritable() ? m_dir[m_tab] : paths::library();
}

void StartPage::setTab(int t)
{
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
    m_tab = dir.startsWith(lib) ? 1 : 2;
    m_dir[m_tab] = dir;
    fill();
}

void StartPage::refresh()
{
    if (m_dir[1].isEmpty() || !QFileInfo(m_dir[1]).isDir())
        m_dir[1] = paths::library();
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
    const QString filter = m_filter->text().trimmed(), dir = m_dir[m_tab];
    QVector<QFileInfo> files;
    if (m_tab == 0) {
        for (const QString &p : recentFiles())
            files << QFileInfo(p);
    } else if (!dir.isEmpty()) {
        files = listFolder(dir, {"*.pdf"});
    }
    if (!filter.isEmpty())
        files.removeIf([&](const QFileInfo &f) { return !f.fileName().contains(filter, Qt::CaseInsensitive); });
    const SyncConfig s = SyncConfig::load();
    const bool root = m_tab == 0 || dir.isEmpty() || dir == paths::library() || dir == findPCloudDrive() || (m_tab == 2 && dir == s.folder);
    m_up->setVisible(!root);
    m_newFolder->setVisible(m_tab != 0 && !dir.isEmpty());
    m_title->setText(!root ? QFileInfo(dir).fileName() : m_tab == 0 ? tr("Zuletzt benutzt") : m_tab == 1 ? tr("Meine Notizen") : tr("pCloud"));
    m_grid->setFiles(files);
    m_grid->setVisible(!files.isEmpty());
    m_empty->setVisible(files.isEmpty());
    m_empty->setText(m_tab == 2 && dir.isEmpty() && s.mode == SyncConfig::Rclone
                         ? tr("Deine Notizen werden direkt mit pCloud abgeglichen und stehen unter „Meine Notizen“.")
                     : m_tab == 2 && dir.isEmpty() ? tr("pCloud Drive ist hier nicht eingehängt.\nIn den Einstellungen kannst du pCloud verbinden.")
                     : !filter.isEmpty()         ? tr("Nichts gefunden.")
                                                 : tr("Noch nichts hier. Tippe oben ein Papier an oder öffne eine PDF."));
}

void StartPage::menu(const QString &path, const QRect &part)
{
    const QFileInfo f(path);
    const bool dir = f.isDir();
    QVector<MenuItem> l;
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
            fill();
        });
    }};
    if (!dir)
        l << MenuItem{"duplicate", tr("Kopie anlegen"), [=, this] {
            if (!QFile::copy(path, paths::freeName(f.path() + "/" + f.completeBaseName() + tr(" (Kopie)") + ".pdf")))
                emit message(tr("Die Kopie konnte nicht angelegt werden."));
            fill();
        }};
    if (m_tab == 0) {
        l << MenuItem{"folder", tr("Im Ordner zeigen"), [=, this] { reveal(path); }};
        l << MenuItem{"close", tr("Aus der Liste nehmen"), [=, this] {
            QSettings s;
            QStringList r = s.value("recent").toStringList();
            r.removeAll(path);
            s.setValue("recent", r);
            fill();
        }};
    }
    MenuItem del{"trash", tr("In den Papierkorb"), [=, this] {
        if (!QFile::moveToTrash(path))
            emit message(tr("Konnte nicht in den Papierkorb verschoben werden."));
        fill();
    }};
    del.danger = true;
    l << MenuItem{} << del;
    Menu::open(m_grid, l, dir ? f.fileName() : f.completeBaseName(), 1, part);
}
