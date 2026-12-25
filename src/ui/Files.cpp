#include "Files.h"
#ifdef Q_OS_WASM
#include "web/Web.h"
#endif

#include "Theme.h"
#include "Tiles.h"
#include "core/Document.h"
#include "core/Language.h"
#include "core/Platform.h"
#include "core/Sync.h"
#include "core/TextIndex.h"

#include <QContextMenuEvent>
#include <QCryptographicHash>
#include <QDir>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStorageInfo>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#include <QRegularExpression>
#include <QStyledItemDelegate>

using theme::colors;

enum { PathRole = Qt::UserRole + 1, DirRole, SubRole };

// ================================================================ Vorschaubilder

Thumbs *Thumbs::get()
{
    static QPointer<Thumbs> t;
    if (!t)
        t = new Thumbs(qApp);
    return t;
}

Thumbs::~Thumbs()
{
    m_pool.clear();
    m_pool.waitForDone();
}

QPixmap Thumbs::of(const QFileInfo &f)
{
    const QString path = f.absoluteFilePath(), key = path + "|" + QString::number(f.lastModified().toMSecsSinceEpoch());
    if (const auto it = m_map.constFind(key); it != m_map.cend())
        return *it;
    // pCloud lädt Dateien erst beim Lesen; große Dateien dort nicht nur für ein Bildchen holen
    if (m_asked.contains(key) || (inCloud(path) && f.size() > 8 << 20))
        return {};
    m_asked << key;
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/seiten2/" +
                          QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex()) + ".png";
    QPointer<Thumbs> self(this);
    m_pool.start([=] {
        QImage img(cache);
        if (img.isNull()) {
            if (path.endsWith(".pdf", Qt::CaseInsensitive)) {
                QFile file(path);
                if (!file.open(QIODevice::ReadOnly))
                    return;
                const auto src = PdfSource::open(file.readAll());
                if (!src)
                    return;
                const PagePtr p = PdfSource::stateFor(src).pages.first();
                const QRectF r = p->rect();
                img = TileRenderer::renderPage(*p, std::min(520 / r.width(), 1400 / r.height()));
            } else {
                QImageReader rd(path);
                rd.setAutoTransform(true);
                const QSize s = rd.size();
                if (s.isValid() && s.width() > 520)
                    rd.setScaledSize(s.scaled(520, 1400, Qt::KeepAspectRatio));
                img = rd.read();
            }
            if (img.isNull())
                return;
            QDir().mkpath(QFileInfo(cache).path());
            img.save(cache);
        }
        QMetaObject::invokeMethod(qApp, [=] {
            if (!self)
                return;
            self->m_map.insert(key, QPixmap::fromImage(img));
            emit self->ready(path);
        });
    });
    return {};
}

// ================================================================ Karten

QString friendlyTime(const QDateTime &t)
{
    const qint64 d = t.date().daysTo(QDate::currentDate());
    if (d == 0)
        return FileGrid::tr("Heute, %1").arg(lang::time(t.time()));
    if (d == 1)
        return FileGrid::tr("Gestern, %1").arg(lang::time(t.time()));
    if (d > 1 && d < 7)
        return QLocale().dayName(t.date().dayOfWeek()) + ", " + lang::time(t.time());
    return QLocale().toString(t.date(), FileGrid::tr("dd.MM.yyyy"));
}

namespace {
QRect moreRect(const QRect &cell, bool list)
{
    return list ? QRect(cell.right() - 58, cell.center().y() - 23, 48, 48) : QRect(cell.right() - 53, cell.bottom() - 57, 48, 48);
}
constexpr int kRow = 64; // hoch genug für den Finger

class CardDelegate : public QStyledItemDelegate {
public:
    bool menu;
    CardDelegate(bool m, QObject *p) : QStyledItemDelegate(p), menu(m) {}
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return static_cast<QListView *>(parent())->gridSize(); }
    void paintRow(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const
    {
        const theme::Colors &c = colors();
        const QRectF r = QRectF(o.rect).adjusted(8, 3, -8, -3);
        const bool dir = i.data(DirRole).toBool();
        const QString path = i.data(PathRole).toString();
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p->setPen(Qt::NoPen);
        p->setBrush(c.panel);
        p->drawRoundedRect(r, 13, 13);
        const QRectF t(r.x() + 9, r.y() + 7, 44, r.height() - 14);
        QPainterPath clip;
        clip.addRoundedRect(t, 8, 8);
        p->fillPath(clip, dir ? c.soft : c.field);
        const QPixmap pm = dir ? QPixmap() : Thumbs::get()->of(QFileInfo(path));
        if (!pm.isNull()) {
            // Anfang der Seite, quer liegende in der Mitte
            const double k = p->device()->devicePixelRatioF();
            QRectF full(t.topLeft(), QSizeF(pm.size()).scaled(t.size(), Qt::KeepAspectRatioByExpanding));
            if (full.width() > t.width())
                full.moveLeft(t.center().x() - full.width() / 2);
            p->setClipPath(clip);
            p->drawPixmap(full, pm.scaled((full.size() * k).toSize(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation), QRectF());
            p->setClipping(false);
            p->setPen(QPen(c.border, 1));
            p->setBrush(Qt::NoBrush);
            p->drawPath(clip);
        } else {
            theme::icon(*p, dir ? "folder" : path.endsWith(".pdf", Qt::CaseInsensitive) ? "pdf" : "image", t.center(), 24, dir ? c.accent : c.dim);
        }
        const QFont f = theme::font(15, 600), f2 = theme::font(13, 450);
        QRectF text(t.right() + 14, r.y(), 0, r.height());
        text.setRight(r.right() - (menu ? 58 : 16));
        const QString sub = i.data(SubRole).toString();
        QRectF name = text;
        p->setFont(f2);
        p->setPen(c.dim);
        if (text.width() > 420) { // Zeiten stehen untereinander, so findet man die neueste Datei schnell
            const QRectF when(text.right() - 170, text.y(), 170, text.height());
            p->drawText(when, Qt::AlignRight | Qt::AlignVCenter, QFontMetrics(f2).elidedText(sub, Qt::ElideRight, 170));
            name.setRight(when.left() - 12);
        } else {
            p->drawText(text.adjusted(0, 30, 0, -8), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f2).elidedText(sub, Qt::ElideRight, int(text.width())));
            name.adjust(0, 7, 0, -26);
        }
        p->setFont(f);
        p->setPen(c.text);
        p->drawText(name, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f).elidedText(i.data(Qt::DisplayRole).toString(), Qt::ElideMiddle, int(name.width())));
        if (menu)
            theme::icon(*p, "more", QRectF(moreRect(o.rect, true)).center(), 22, c.dim);
        p->restore();
    }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        if (static_cast<FileGrid *>(parent())->isList())
            return paintRow(p, o, i);
        const theme::Colors &c = colors();
        const QRectF r = QRectF(o.rect).adjusted(8, 8, -8, -8);
        const bool dir = i.data(DirRole).toBool();
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        theme::shadow(*p, r, 18, 1);
        p->setPen(Qt::NoPen);
        p->setBrush(c.panel);
        p->drawRoundedRect(r, 18, 18);
        const QRectF top(r.x(), r.y(), r.width(), r.height() - 62);
        QPainterPath clip;
        clip.addRoundedRect(r, 18, 18);
        p->setClipPath(clip);
        p->fillRect(top, dir ? c.soft : c.field);
        const QPixmap pm = dir ? QPixmap() : Thumbs::get()->of(QFileInfo(i.data(PathRole).toString()));
        if (!pm.isNull()) {
            // Blatt liegt mit etwas Rand in der Karte und läuft unten hinaus: so ist der Anfang der Seite lesbar
            const bool wide = pm.width() > pm.height() * 1.15;
            QRectF t(top.x() + 14, top.y() + 14, top.width() - 28, 0);
            t.setHeight(t.width() * pm.height() / pm.width());
            if (wide)
                t.moveCenter(top.center());
            p->setClipPath(clip & [&] { QPainterPath q; q.addRect(top); return q; }());
            theme::shadow(*p, t, 3, 1);
            const double k = p->device()->devicePixelRatioF();
            const QSize px = (t.size() * k).toSize();
            p->drawPixmap(t, px.width() < pm.width() * 0.75 ? pm.scaled(px, Qt::IgnoreAspectRatio, Qt::SmoothTransformation) : pm, QRectF());
        } else {
            theme::icon(*p, dir ? "folder" : i.data(PathRole).toString().endsWith(".pdf", Qt::CaseInsensitive) ? "pdf" : "image", top.center(), dir ? 60 : 42,
                        dir ? c.accent : c.dim);
        }
        p->setClipPath(clip);
        const QRectF t(r.x() + 14, top.bottom() + 11, r.width() - 28 - (menu ? 34 : 0), 20);
        const QFont f = theme::font(14, 650);
        p->setFont(f);
        p->setPen(c.text);
        p->drawText(t, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f).elidedText(i.data(Qt::DisplayRole).toString(), Qt::ElideRight, int(t.width())));
        const QFont f2 = theme::font(12, 450);
        p->setFont(f2);
        p->setPen(c.dim);
        p->drawText(t.translated(0, 20), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f2).elidedText(i.data(SubRole).toString(), Qt::ElideRight, int(t.width())));
        if (menu)
            theme::icon(*p, "more", QRectF(moreRect(o.rect, false)).center(), 22, c.dim);
        p->restore();
    }
};
} // namespace

FileGrid::FileGrid(bool menu, QWidget *parent) : QListView(parent), m_menu(menu), m_model(new QStandardItemModel(this))
{
    setModel(m_model);
    setItemDelegate(new CardDelegate(menu, this));
    setViewMode(IconMode);
    setResizeMode(Adjust);
    setMovement(Static);
    setSelectionMode(NoSelection);
    setEditTriggers(NoEditTriggers);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAutoFillBackground(false);
    Flick::on(this)->held = [this](const QPoint &p) {
        if (const QModelIndex i = indexAt(p); i.isValid() && m_menu)
            emit menuRequested(path(i.row()), menuRect(i.row()));
    };
    connect(Thumbs::get(), &Thumbs::ready, viewport(), qOverload<>(&QWidget::update));
}

void FileGrid::setFiles(const QVector<QFileInfo> &files)
{
    m_model->clear();
    for (const QFileInfo &f : files) {
        const bool pdf = f.suffix().compare("pdf", Qt::CaseInsensitive) == 0;
        auto *it = new QStandardItem(pdf && !f.isDir() ? f.completeBaseName() : f.fileName());
        it->setData(f.absoluteFilePath(), PathRole);
        it->setData(f.isDir(), DirRole);
        it->setData(f.isDir() ? tr("Ordner") : friendlyTime(f.lastModified()), SubRole);
        m_model->appendRow(it);
    }
}

int FileGrid::count() const { return m_model->rowCount(); }
QString FileGrid::path(int r) const { return m_model->index(r, 0).data(PathRole).toString(); }
QRect FileGrid::cardRect(int r) const { return visualRect(m_model->index(r, 0)).translated(viewport()->pos()); }
QRect FileGrid::menuRect(int r) const { return moreRect(cardRect(r), m_list); }

bool FileGrid::wantsList() { return QSettings().value("files/list", false).toBool(); }

void FileGrid::setList(bool on)
{
    if (m_button) {
        m_button->setIconName(on ? "grid" : "list");
        m_button->setName(on ? tr("Als Kacheln") : tr("Als Liste"));
    }
    if (on == m_list)
        return;
    // Was oben stand, bleibt zu sehen
    const QModelIndex top = verticalScrollBar()->value() > 0 ? indexAt(QPoint(width() / 4, 30)) : QModelIndex();
    m_list = on;
    fit();
    doItemsLayout();
    if (top.isValid())
        scrollTo(top, PositionAtTop);
    viewport()->update();
}

IconButton *FileGrid::viewButton()
{
    m_button = new IconButton("list", tr("Als Liste"));
    m_button->setObjectName("files-view");
    connect(m_button, &QAbstractButton::clicked, this, [this] {
        QSettings().setValue("files/list", !m_list);
        setList(!m_list);
    });
    setList(m_list);
    return m_button;
}

void FileGrid::fit()
{
    // Karten füllen die Breite gleichmäßig
    // Qt hält beim Umbrechen Platz für die Bildlaufleiste frei, auch wenn keine da ist
    const int w = width() - 2 * frameWidth() - style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, verticalScrollBar()) - 4, cols = std::max(2, w / 196), cell = w / cols;
    setGridSize(m_list ? QSize(w, kRow) : QSize(cell, std::clamp(int(cell * 1.18), 190, 262)));
}

void FileGrid::resizeEvent(QResizeEvent *e)
{
    fit();
    QListView::resizeEvent(e);
}

void FileGrid::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    const QModelIndex i = indexAt(e->pos());
    if (!i.isValid() || e->pos().x() < 0)
        return;
    const QString p = path(i.row());
    if (m_menu && moreRect(visualRect(i), m_list).adjusted(-4, -4, 8, 8).contains(e->pos()))
        emit menuRequested(p, menuRect(i.row()));
    else
        emit picked(p, i.data(DirRole).toBool());
}

void FileGrid::contextMenuEvent(QContextMenuEvent *e)
{
    if (const QModelIndex i = indexAt(e->pos()); i.isValid() && m_menu)
        emit menuRequested(path(i.row()), menuRect(i.row()));
}

// ================================================================ Orte

QVector<Place> places()
{
    QVector<Place> l{{"notebook", FileGrid::tr("Meine Notizen"), paths::library()}};
    const SyncConfig s = SyncConfig::load();
    const QString drive = findPCloudDrive();
    if (!drive.isEmpty())
        l << Place{"cloud", "pCloud", drive};
    else if (s.mode == SyncConfig::Folder && QFileInfo(s.folder).isDir())
        l << Place{"cloud", "pCloud", s.folder};
    const QPair<QStandardPaths::StandardLocation, Place> std[] = {{QStandardPaths::DownloadLocation, {"download", FileGrid::tr("Downloads"), {}}},
                                                                  {QStandardPaths::DocumentsLocation, {"docs", FileGrid::tr("Dokumente"), {}}},
                                                                  {QStandardPaths::PicturesLocation, {"pics", FileGrid::tr("Bilder"), {}}},
                                                                  {QStandardPaths::HomeLocation, {"user", FileGrid::tr("Persönlich"), {}}}};
    for (const auto &e : std) {
        Place p = e.second;
        p.path = sys::folder(e.first);
        if (!p.path.isEmpty() && QFileInfo(p.path).isDir() && std::none_of(l.begin(), l.end(), [&](const Place &q) { return q.path == p.path; }))
            l << p;
    }
    if (sys::apart())
        return l;
#ifdef Q_OS_WIN
    // USB-Sticks und weitere Platten. Netzlaufwerke fehlen, weil ein gerade nicht erreichbares alles aufhält.
    const QString system = qEnvironmentVariable("SystemDrive", "C:").toUpper() + "/";
    for (const QFileInfo &f : QDir::drives()) {
        const QString root = f.absoluteFilePath();
        const UINT type = GetDriveTypeW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(root).utf16()));
        if (root == system || root == drive || (type != DRIVE_REMOVABLE && type != DRIVE_FIXED))
            continue;
        if (const QStorageInfo v(root); v.isValid() && v.isReady())
            l << Place{"usb", v.name().isEmpty() ? root.left(2) : QStringLiteral("%1 (%2)").arg(v.name(), root.left(2)), root};
    }
#else
    for (const QStorageInfo &v : QStorageInfo::mountedVolumes())
        if (v.isValid() && v.isReady() && (v.rootPath().startsWith("/media/") || v.rootPath().startsWith("/run/media/")))
            l << Place{"usb", v.displayName(), v.rootPath()};
#endif
    return l;
}

QString shortPath(const QString &path)
{
    const QString h = sys::home();
#ifdef Q_OS_WIN
    // Das Zeichen ~ ist dort unbekannt: im persönlichen Ordner reicht der Teil dahinter
    return QDir::toNativeSeparators(sys::under(path, h) ? path.mid(h.size() + 1) : path);
#else
    return path == h ? QStringLiteral("~") : sys::under(path, h) ? "~" + path.mid(h.size()) : path;
#endif
}

QVector<QFileInfo> listFolder(const QString &dir, const QStringList &patterns)
{
    QVector<QFileInfo> l;
    const QDir d(dir);
    for (const QFileInfo &f : d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name | QDir::LocaleAware))
        if (f.fileName() != "Originale" && f.fileName() != "Originals") // je nach Sprache, siehe Document::store
            l << f;
    if (!patterns.isEmpty())
        l += d.entryInfoList(patterns, QDir::Files | QDir::Readable, QDir::Time);
    return l;
}

QStringList recentFiles()
{
    QStringList r;
    for (const QString &p : QSettings().value("recent").toStringList())
        if (QFileInfo::exists(p))
            r << p;
    return r;
}

// ================================================================ Auswahl

FilePicker *FilePicker::choose(QWidget *w, Mode m, const QString &title, const QString &start, const std::function<void(const QString &)> &done)
{
#ifdef Q_OS_WASM
    // An die Dateien des Geräts kommt nur die Auswahl des Browsers. Ordner gibt es dort nicht zu wählen
    if (m == Pdf || m == Image) {
        web::pick(m == Pdf ? web::Pdf : web::Image, done);
        return nullptr;
    }
#endif
    auto *p = new FilePicker(w, m, title, start, done);
    p->open();
    return p;
}

FilePicker::FilePicker(QWidget *w, Mode m, const QString &title, const QString &start, const std::function<void(const QString &)> &done)
    : Sheet(w, title, 1040, 900), m_mode(m), m_f(done)
{
    setObjectName("filepicker");
    const bool narrow = uiRoot(w)->width() < 860;
    auto *main = new QBoxLayout(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    main->setSpacing(narrow ? 10 : 16);
    body()->addLayout(main, 1);

    // Orte: Spalte links, im Hochformat eine Zeile zum Wischen
    auto *pw = new QWidget;
    pw->setObjectName("clear");
    auto *pl = new QBoxLayout(narrow ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom, pw);
    pl->setContentsMargins(0, 0, 0, 0);
    pl->setSpacing(4);
    QVector<Place> l = places();
    if (m == Pdf)
        l.prepend({"clock", tr("Zuletzt"), {}});
    if (m == Image) // Bilder zuerst
        std::stable_partition(l.begin(), l.end(), [](const Place &p) { return p.icon == "pics" || p.icon == "download"; });
    for (const Place &p : std::as_const(l)) {
        auto *b = new TextButton(p.name, TextButton::Plain, p.icon);
        b->setLeft(true);
        connect(b, &QAbstractButton::clicked, this, [this, p] { enter(p.path); });
        pl->addWidget(b);
        m_places << qMakePair(p.path, b);
    }
    pl->addStretch(1);
    auto *area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->viewport()->setAutoFillBackground(false);
    area->setWidget(pw);
    pw->setAutoFillBackground(false);
    narrow ? area->setFixedHeight(50) : area->setFixedWidth(196);
    Flick::on(area);
    main->addWidget(area);

    auto *right = new QVBoxLayout;
    right->setSpacing(8);
    main->addLayout(right, 1);
    auto *row = new QHBoxLayout;
    row->setSpacing(6);
    m_up = new IconButton("up", tr("Ordner darüber"));
    m_up->setObjectName("pick-up");
    connect(m_up, &QAbstractButton::clicked, this, [this] { enter(QFileInfo(m_dir).path()); });
    row->addWidget(m_up);
    m_crumb = new QLabel;
    m_crumb->setObjectName("heading");
    m_crumb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_crumb->installEventFilter(this);
    row->addWidget(m_crumb, 1);
    m_mk = new IconButton("newfolder", tr("Neuer Ordner"));
    connect(m_mk, &QAbstractButton::clicked, this, [this] {
        Sheet::ask(this, tr("Neuer Ordner"), {}, {}, tr("Anlegen"), [this](const QString &n) {
            const QString name = sys::safeName(n);
            if (!name.isEmpty() && QDir(m_dir).mkdir(name))
                enter(m_dir + "/" + name);
        });
    });
    m_grid = new FileGrid(false);
    row->addWidget(m_grid->viewButton());
    row->addWidget(m_mk);
    m_mk->setVisible(m == Folder || m == Save);
#ifdef Q_OS_WIN
    auto *system = new TextButton(tr("Explorer"), TextButton::Tonal, "external");
#else
    auto *system = new TextButton(tr("Dateimanager"), TextButton::Tonal, "external");
#endif
    system->setObjectName("pick-system");
    connect(system, &QAbstractButton::clicked, this, &FilePicker::openSystemDialog);
    row->addWidget(system);
    right->addLayout(row);
    right->addWidget(m_grid, 1);
    m_empty = dimLabel({});
    m_empty->setAlignment(Qt::AlignCenter);
    right->addWidget(m_empty, 1);
    connect(m_grid, &FileGrid::picked, this, [this](const QString &p, bool dir) { dir ? enter(p) : accept(p); });

    QString dir = start;
    if (m == Save) {
        const QFileInfo f(start);
        dir = f.path();
        m_name = new QLineEdit(f.completeBaseName());
        m_name->setObjectName("pick-name");
        right->addWidget(m_name);
        addButton(tr("Hier speichern"), TextButton::Primary, [this] {
            const QString n = sys::safeName(m_name->text());
            if (n.isEmpty())
                return m_name->setFocus();
            accept(QDir(m_dir).filePath(n) + (n.endsWith(".pdf", Qt::CaseInsensitive) ? "" : ".pdf"));
        });
    } else if (m == Folder) {
        addButton(tr("Diesen Ordner nehmen"), TextButton::Primary, [this] { accept(m_dir); });
    }
    if (dir.isEmpty())
        dir = QSettings().value(m == Image ? "pick/image" : m == Folder ? "pick/folder" : "pick/pdf").toString();
    if (m == Pdf && dir.isEmpty() && !recentFiles().isEmpty())
        enter({});
    else
        enter(QFileInfo(dir).isDir() ? dir : l[m == Pdf ? 1 : 0].path);
}

static const QStringList &imagePatterns()
{
    static const QStringList l{"*.png", "*.jpg", "*.jpeg", "*.webp", "*.gif", "*.bmp", "*.svg"};
    return l;
}

void FilePicker::openSystemDialog()
{
    auto *d = new QFileDialog(window());
    d->setAttribute(Qt::WA_DeleteOnClose);
    if (m_mode == Folder)
        d->setFileMode(QFileDialog::Directory);
    else if (m_mode == Save)
        d->setAcceptMode(QFileDialog::AcceptSave);
    else
        d->setFileMode(QFileDialog::ExistingFile);
    if (m_mode == Image)
        d->setNameFilter(tr("Bilder") + " (" + imagePatterns().join(' ') + ")");
    else if (m_mode != Folder)
        d->setNameFilter("PDF (*.pdf)");
    // Unter „Zuletzt“ gibt es keinen Ordner: dann dort, wo zuletzt etwas geholt wurde
    const QString last = m_dir.isEmpty() ? QSettings().value("pick/pdf").toString() : m_dir;
    d->setDirectory(QFileInfo(last).isDir() ? last : sys::folder(QStandardPaths::DocumentsLocation));
    if (m_mode == Save) {
        d->setDefaultSuffix("pdf");
        d->selectFile(sys::safeName(m_name->text()));
    }
    connect(d, &QFileDialog::fileSelected, this, [this](const QString &f) {
        if (f.isEmpty())
            return;
        m_dir = QDir::cleanPath(m_mode == Folder ? f : QFileInfo(f).path());
        accept(QDir::cleanPath(f), true); // Ersetzen hat dort schon nachgefragt
    });
    d->open();
}

// Ist der Pfad zu lang, fällt vorn etwas weg: Wichtig ist der Ordner, in dem man gerade steht
void FilePicker::showPath()
{
    const QString t = m_dir.isEmpty() ? tr("Zuletzt benutzt") : shortPath(m_dir);
    m_crumb->ensurePolished();
    m_crumb->setText(m_crumb->fontMetrics().elidedText(t, Qt::ElideLeft, m_crumb->width()));
}

bool FilePicker::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_crumb && e->type() == QEvent::Resize)
        showPath();
    return Sheet::eventFilter(o, e);
}

void FilePicker::enter(const QString &dir)
{
    m_dir = dir.isEmpty() ? dir : QDir::cleanPath(dir);
    fill();
    m_grid->verticalScrollBar()->setValue(0);
}

void FilePicker::fill()
{
    // Der engste passende Ort wird hervorgehoben
    TextButton *best = nullptr;
    int len = -1;
    for (const auto &p : std::as_const(m_places)) {
        const bool in = p.first == m_dir || sys::under(m_dir, p.first);
        if (in && p.first.size() > len) {
            len = int(p.first.size());
            best = p.second;
        }
    }
    for (const auto &p : std::as_const(m_places))
        p.second->setOn(p.second == best);
    QVector<QFileInfo> l;
    if (m_dir.isEmpty()) {
        for (const QString &p : recentFiles())
            l << QFileInfo(p);
    } else {
        l = listFolder(m_dir, m_mode == Image ? imagePatterns() : m_mode == Folder ? QStringList{} : QStringList{"*.pdf"});
    }
    m_up->setVisible(!m_dir.isEmpty() && !QDir(m_dir).isRoot());
    showPath();
    m_grid->setFiles(l);
    m_grid->setVisible(!l.isEmpty());
    m_empty->setVisible(l.isEmpty());
    m_empty->setText(m_mode == Image ? tr("Hier sind keine Bilder.") : m_mode == Folder ? tr("Hier sind keine weiteren Ordner.") : tr("Hier sind keine PDFs."));
}

void FilePicker::accept(const QString &path, bool replace)
{
    if (m_mode == Save && !replace && QFileInfo::exists(path) &&
        !Sheet::confirm(this, tr("Datei ersetzen?"), tr("„%1“ gibt es hier schon.").arg(QFileInfo(path).fileName()), tr("Ersetzen"), true))
        return;
    if (!m_dir.isEmpty() && m_mode != Save)
        QSettings().setValue(m_mode == Image ? "pick/image" : m_mode == Folder ? "pick/folder" : "pick/pdf", m_dir);
    const auto f = m_f;
    done();
    f(path);
}

// ================================================================ Seiten aussuchen

namespace {
enum { ChosenRole = Qt::UserRole + 10 };

class PageDelegate : public QStyledItemDelegate {
public:
    PageDelegate(const std::shared_ptr<PdfSource> &src, QListView *view) : QStyledItemDelegate(view), m_view(view), m_pages(PdfSource::stateFor(src).pages) {}
    ~PageDelegate() override { *m_stop = true; }
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return m_view->gridSize(); }
    static QRectF card(const QRect &cell) { return QRectF(cell).adjusted(7, 7, -7, -7); }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        const theme::Colors &c = colors();
        const QRectF r = card(o.rect);
        const bool on = i.data(ChosenRole).toBool();
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p->setPen(on ? QPen(c.accent, 2.5) : QPen(Qt::NoPen));
        p->setBrush(on ? c.soft : c.field);
        p->drawRoundedRect(r, 14, 14);
        const QRectF room = r.adjusted(10, 10, -10, -32);
        const PageState &pg = *m_pages[i.row()];
        const QSizeF s = pg.rect().size().scaled(room.size(), Qt::KeepAspectRatio);
        const QRectF t(QPointF(room.center().x() - s.width() / 2, room.center().y() - s.height() / 2), s);
        theme::shadow(*p, t, 3, 1);
        const QPixmap pm = thumb(i.row());
        if (pm.isNull())
            p->fillRect(t, Qt::white);
        else
            p->drawPixmap(t, pm, QRectF());
        p->setFont(theme::font(13, on ? 700 : 550));
        p->setPen(on ? c.accent : c.dim);
        p->drawText(QRectF(r.x(), r.bottom() - 28, r.width(), 24), Qt::AlignCenter, QString::number(i.row() + 1));
        if (on) {
            const QPointF at(r.right() - 17, r.top() + 17);
            p->setPen(Qt::NoPen);
            p->setBrush(c.accent);
            p->drawEllipse(at, 12, 12);
            theme::icon(*p, "check", at, 16, c.onAccent);
        }
        p->restore();
    }

private:
    // Zeichnet nur, was zu sehen ist: höchstens zwei Seiten gleichzeitig, die zuletzt gebrauchte zuerst
    QPixmap thumb(int page) const
    {
        if (const auto it = m_done.constFind(page); it != m_done.cend())
            return *it;
        m_wanted.removeOne(page);
        m_wanted << page;
        start();
        return {};
    }
    void start() const
    {
        while (m_busy < 2 && !m_wanted.isEmpty()) {
            const int page = m_wanted.takeLast();
            if (!m_view->viewport()->rect().adjusted(0, -200, 0, 200).intersects(m_view->visualRect(m_view->model()->index(page, 0))))
                continue; // inzwischen weggerollt
            ++m_busy;
            const PagePtr pg = m_pages[page];
            const double k = 170 * m_view->devicePixelRatioF() / std::max(pg->rect().width(), pg->rect().height() * 0.75);
            QThreadPool::globalInstance()->start([this, page, pg, k, stop = m_stop] {
                const QImage img = *stop ? QImage() : TileRenderer::renderPage(*pg, k);
                QMetaObject::invokeMethod(qApp, [=, this] {
                    if (*stop) // Fenster ist schon zu
                        return;
                    --m_busy;
                    m_done.insert(page, QPixmap::fromImage(img));
                    m_view->viewport()->update();
                    start();
                });
            });
        }
    }
    QListView *m_view;
    QVector<PagePtr> m_pages;
    mutable QHash<int, QPixmap> m_done;
    mutable QVector<int> m_wanted;
    mutable int m_busy = 0;
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
};
} // namespace

PagePicker *PagePicker::choose(QWidget *w, const QString &title, const std::shared_ptr<PdfSource> &src, bool sheets, const Done &done)
{
    auto *p = new PagePicker(w, title, src, sheets, done);
    p->open();
    return p;
}

PagePicker::PagePicker(QWidget *w, const QString &title, const std::shared_ptr<PdfSource> &src, bool sheets, const Done &done)
    : Sheet(w, title, 780, 660)
{
    auto *row = new QHBoxLayout;
    row->setSpacing(10);
    m_edit = new QLineEdit;
    m_edit->setPlaceholderText(tr("Seiten antippen oder eintippen, z. B. 1-3, 8"));
    row->addWidget(m_edit, 1);
    m_all = new TextButton(tr("Alle"), TextButton::Tonal);
    m_all->setObjectName("pages-all");
    row->addWidget(m_all);
    body()->addLayout(row);

    m_list = new QListView;
    m_list->setObjectName("pages-list");
    auto *model = new QStandardItemModel(m_list);
    for (int i = 0; i < src->pageCount(); ++i)
        model->appendRow(new QStandardItem);
    m_list->setModel(model);
    m_list->setItemDelegate(new PageDelegate(src, m_list));
    m_list->setViewMode(QListView::IconMode);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->viewport()->setAutoFillBackground(false);
    m_list->viewport()->installEventFilter(this);
    m_list->installEventFilter(this);
    Flick::on(m_list);
    body()->addWidget(m_list, 1);
    if (sheets) {
        m_sheets = new Segments({tr("Ganze Seiten"), tr("2 pro Blatt"), tr("3 pro Blatt"), tr("4 pro Blatt")});
        m_sheets->setObjectName("pages-sheets");
        m_sheets->setToolTip(tr("Mehrere Folien auf einem Blatt, mit Platz zum Mitschreiben"));
        body()->addWidget(m_sheets);
        connect(m_sheets, &Segments::changed, this, &PagePicker::refresh);
    }

    connect(m_edit, &QLineEdit::textEdited, this, [=, this](const QString &t) { setChosen(parse(t, model->rowCount()), true); });
    connect(m_all, &QAbstractButton::clicked, this, [=, this] {
        QVector<int> l;
        if (chosen().size() < model->rowCount())
            for (int i = 0; i < model->rowCount(); ++i)
                l << i;
        setChosen(l, false);
    });
    addButton(tr("Abbrechen"), TextButton::Tonal, [this] { this->done(); });
    m_ok = addButton(tr("Einfügen"), TextButton::Primary, [this, done] {
        const QVector<int> l = chosen();
        const int per = perSheet();
        this->done();
        if (!l.isEmpty())
            done(l, per);
    });
    setChosen({}, false);
}

QVector<int> PagePicker::chosen() const
{
    QVector<int> l;
    for (int i = 0; i < m_list->model()->rowCount(); ++i)
        if (m_list->model()->index(i, 0).data(ChosenRole).toBool())
            l << i;
    return l;
}

QRect PagePicker::cardRect(int page) const { return PageDelegate::card(m_list->visualRect(m_list->model()->index(page, 0))).toRect(); }

void PagePicker::setChosen(const QVector<int> &pages, bool typed)
{
    QAbstractItemModel *m = m_list->model();
    const QSet<int> on(pages.begin(), pages.end());
    for (int i = 0; i < m->rowCount(); ++i)
        if (m->index(i, 0).data(ChosenRole).toBool() != on.contains(i))
            m->setData(m->index(i, 0), on.contains(i), ChosenRole);
    if (!typed)
        m_edit->setText(text(chosen()));
    else if (!pages.isEmpty())
        m_list->scrollTo(m->index(pages.last(), 0));
    refresh();
}

void PagePicker::refresh()
{
    const int n = int(chosen().size()), per = perSheet(), sheets = (n + per - 1) / per;
    m_all->setText(n == m_list->model()->rowCount() ? tr("Keine") : tr("Alle"));
    m_ok->setText(!n ? tr("Einfügen") : per > 1 ? (sheets == 1 ? tr("Als 1 Blatt einfügen") : tr("Als %1 Blätter einfügen").arg(sheets))
                  : n == 1 ? tr("1 Seite einfügen") : tr("%1 Seiten einfügen").arg(n));
    m_ok->setEnabled(n > 0);
    m_ok->updateGeometry();
    m_all->updateGeometry();
}

bool PagePicker::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_list && e->type() == QEvent::Resize) { // Karten füllen die Breite gleichmäßig
        const int w = m_list->width() - m_list->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, m_list->verticalScrollBar()) - 4, cols = std::max(2, w / 148);
        m_list->setGridSize({w / cols, int(w / cols * 1.32) + 18});
    } else if (o == m_list->viewport() && e->type() == QEvent::MouseButtonRelease) {
        const auto *m = static_cast<QMouseEvent *>(e);
        const QModelIndex i = m_list->indexAt(m->position().toPoint());
        if (m->button() == Qt::LeftButton && i.isValid() && m->position().x() >= 0) { // beim Wischen liegt sie draußen
            QSet<int> on;
            for (int p : chosen())
                on << p;
            const bool set = !on.contains(i.row());
            const int from = m->modifiers() & Qt::ShiftModifier && m_last >= 0 ? m_last : i.row();
            for (int p = std::min(from, i.row()); p <= std::max(from, i.row()); ++p)
                set ? void(on << p) : void(on.remove(p));
            m_last = i.row();
            setChosen(QVector<int>(on.begin(), on.end()), false);
        }
    }
    return Sheet::eventFilter(o, e);
}

QVector<int> PagePicker::parse(const QString &text, int count)
{
    static const QRegularExpression part(QStringLiteral("(\\d+)(\\s*[-\u2013]\\s*(\\d*))?"));
    QSet<int> on;
    for (auto it = part.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        int a = m.captured(1).left(6).toInt(), b = m.captured(3).isEmpty() ? a : m.captured(3).left(6).toInt();
        if (a > b)
            std::swap(a, b);
        for (int p = std::max(a, 1); p <= std::min(b, count); ++p)
            on << p - 1;
    }
    QVector<int> l(on.begin(), on.end());
    std::sort(l.begin(), l.end());
    return l;
}

QString PagePicker::text(const QVector<int> &pages)
{
    QStringList l;
    for (int i = 0; i < pages.size();) {
        int k = i;
        while (k + 1 < pages.size() && pages[k + 1] == pages[k] + 1)
            ++k;
        l << (k == i ? QString::number(pages[i] + 1) : QStringLiteral("%1-%2").arg(pages[i] + 1).arg(pages[k] + 1));
        i = k + 1;
    }
    return l.join(QStringLiteral(", "));
}
