#include "StartPage.h"

#include "Theme.h"
#include "Tiles.h"
#include "core/Document.h"
#include "core/Sync.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QScroller>
#include <QSettings>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

enum { PathRole = Qt::UserRole + 1, DirRole, ThumbRole };
constexpr int kCardW = 176, kCardH = 226, kThumbH = 150;

namespace {
class CardDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {kCardW, kCardH}; }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        const theme::Colors &c = theme::colors();
        const QRect r = o.rect.adjusted(6, 6, -6, -6);
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const bool hot = o.state & (QStyle::State_MouseOver | QStyle::State_Selected);
        p->setPen(QPen(hot ? c.accent : c.barBorder, 1));
        p->setBrush(c.panel);
        p->drawRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5), 12, 12);
        const QRect top(r.x() + 10, r.y() + 10, r.width() - 20, kThumbH - 6);
        const QPixmap pm = i.data(ThumbRole).value<QPixmap>();
        if (i.data(DirRole).toBool()) {
            const QPixmap f = theme::pixmap("folder", 64, c.accent, p->device()->devicePixelRatioF());
            p->drawPixmap(top.center() - QPoint(32, 32), f);
        } else if (!pm.isNull()) {
            QSize s = pm.size().scaled(top.size(), Qt::KeepAspectRatio);
            const QRect t(top.center() - QPoint(s.width() / 2, s.height() / 2), s);
            const double k = p->device()->devicePixelRatioF();
            p->drawPixmap(t, pm.scaled(s * k, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
            p->setBrush(Qt::NoBrush);
            p->setPen(c.barBorder);
            p->drawRect(t);
        } else {
            const QPixmap f = theme::pixmap("pdf", 48, c.dim, p->device()->devicePixelRatioF());
            p->drawPixmap(top.center() - QPoint(24, 24), f);
        }
        QFont f = o.font;
        f.setPixelSize(13);
        f.setBold(true);
        p->setFont(f);
        p->setPen(c.text);
        const QRect t(r.x() + 10, r.y() + kThumbH + 12, r.width() - 20, 20);
        p->drawText(t, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f).elidedText(i.data(Qt::DisplayRole).toString(), Qt::ElideMiddle, t.width()));
        f.setBold(false);
        f.setPixelSize(12);
        p->setFont(f);
        p->setPen(c.dim);
        p->drawText(t.translated(0, 19), Qt::AlignLeft | Qt::AlignVCenter, i.data(Qt::UserRole).toString());
        p->restore();
    }
};

QString friendlyTime(const QDateTime &t)
{
    const qint64 d = t.date().daysTo(QDate::currentDate());
    if (d == 0)
        return QObject::tr("Heute, %1").arg(t.toString("HH:mm"));
    if (d == 1)
        return QObject::tr("Gestern, %1").arg(t.toString("HH:mm"));
    return t.toString("dd.MM.yyyy");
}
} // namespace

StartPage::StartPage(QWidget *parent) : QWidget(parent)
{
    setObjectName("start");
    setAttribute(Qt::WA_StyledBackground);
    m_pool.setMaxThreadCount(2);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(28, 22, 28, 0);
    v->setSpacing(14);
    auto *t = new QLabel(tr("Notizblatt"));
    t->setObjectName("title");
    v->addWidget(t);

    auto *cards = new QHBoxLayout;
    cards->setSpacing(12);
    auto *n = card("plus", tr("Neue Notiz"));
    n->setObjectName("card");
    connect(n, &QToolButton::clicked, this, &StartPage::newNote);
    auto *nt = card("addpage", tr("Mit Vorlage …"));
    connect(nt, &QToolButton::clicked, this, [=, this] { emit newNoteWithTemplate(nt); });
    auto *op = card("pdf", tr("PDF öffnen"));
    connect(op, &QToolButton::clicked, this, &StartPage::openPdf);
    auto *cl = card("cloud", tr("pCloud"));
    connect(cl, &QToolButton::clicked, this, [this] {
        if (findPCloudDrive().isEmpty() && SyncConfig::load().mode != SyncConfig::Folder)
            emit openSettings();
        else
            m_tabs->setCurrentIndex(2);
    });
    auto *se = card("settings", tr("Einstellungen"));
    connect(se, &QToolButton::clicked, this, &StartPage::openSettings);
    for (auto *b : {n, nt, op, cl, se})
        cards->addWidget(b);
    cards->addStretch();
    v->addLayout(cards);

    auto *row = new QHBoxLayout;
    m_tabs = new QTabBar;
    m_tabs->setObjectName("mini");
    m_tabs->setDrawBase(false);
    m_tabs->setExpanding(false);
    m_tabs->addTab(tr("Zuletzt"));
    m_tabs->addTab(tr("Meine Notizen"));
    m_tabs->addTab(tr("pCloud"));
    row->addWidget(m_tabs);
    m_up = new QToolButton;
    m_up->setIcon(theme::icon("up"));
    m_up->setToolTip(tr("Übergeordneter Ordner"));
    m_up->setFixedSize(36, 34);
    row->addWidget(m_up);
    m_crumb = new QLabel;
    m_crumb->setObjectName("dim");
    row->addWidget(m_crumb, 1);
    m_newFolder = new QToolButton;
    m_newFolder->setIcon(theme::icon("folder"));
    m_newFolder->setText(tr("Neuer Ordner"));
    m_newFolder->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_newFolder->setObjectName("wide");
    m_newFolder->setFixedHeight(34);
    row->addWidget(m_newFolder);
    m_filter = new QLineEdit;
    m_filter->setPlaceholderText(tr("Filtern"));
    m_filter->setClearButtonEnabled(true);
    m_filter->setFixedWidth(200);
    row->addWidget(m_filter);
    v->addLayout(row);

    m_list = new QListView;
    m_model = new QStandardItemModel(this);
    m_list->setModel(m_model);
    m_list->setItemDelegate(new CardDelegate(m_list));
    m_list->setViewMode(QListView::IconMode);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setUniformItemSizes(true);
    m_list->setMouseTracking(true);
    m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    QScroller::grabGesture(m_list->viewport(), QScroller::TouchGesture);
    v->addWidget(m_list, 1);
    m_empty = new QLabel;
    m_empty->setObjectName("dim");
    m_empty->setAlignment(Qt::AlignCenter);
    v->addWidget(m_empty, 1);

    connect(m_tabs, &QTabBar::currentChanged, this, [this](int i) {
        QSettings().setValue("start/tab", i);
        fill();
    });
    connect(m_filter, &QLineEdit::textChanged, this, &StartPage::fill);
    connect(m_up, &QToolButton::clicked, this, [this] {
        const int t = m_tabs->currentIndex();
        m_dir[t] = QFileInfo(m_dir[t]).path();
        fill();
    });
    connect(m_newFolder, &QToolButton::clicked, this, [this] {
        const QString n = QInputDialog::getText(window(), tr("Neuer Ordner"), tr("Name:")).trimmed();
        if (!n.isEmpty() && !QDir(m_dir[m_tabs->currentIndex()]).mkdir(QString(n).replace('/', '-')))
            emit message(tr("Der Ordner konnte nicht angelegt werden."));
        fill();
    });
    connect(m_list, &QListView::clicked, this, [this](const QModelIndex &i) {
        const QString p = i.data(PathRole).toString();
        if (i.data(DirRole).toBool()) {
            m_dir[m_tabs->currentIndex()] = p;
            fill();
        } else {
            emit openFile(p);
        }
    });
    connect(m_list, &QWidget::customContextMenuRequested, this, &StartPage::menu);
    m_tabs->setCurrentIndex(std::clamp(QSettings().value("start/tab").toInt(), 0, 2));
    refresh();
}

StartPage::~StartPage()
{
    m_pool.clear();
    m_pool.waitForDone();
}

QToolButton *StartPage::card(const QString &icon, const QString &text)
{
    auto *b = new QToolButton;
    b->setObjectName("card");
    b->setIcon(theme::icon(icon, theme::colors().accent));
    b->setIconSize({26, 26});
    b->setText("  " + text);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setMinimumHeight(58);
    return b;
}

QString StartPage::targetFolder() const
{
    const int t = m_tabs->currentIndex();
    return t == 0 || m_dir[t].isEmpty() ? paths::library() : m_dir[t];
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
    const int tab = m_tabs->currentIndex();
    const QString filter = m_filter->text().trimmed();
    m_model->clear();
    QVector<QFileInfo> files;
    if (tab == 0) {
        for (const QString &p : QSettings().value("recent").toStringList())
            if (QFileInfo f(p); f.exists())
                files << f;
        m_crumb->clear();
    } else if (!m_dir[tab].isEmpty()) {
        const QDir d(m_dir[tab]);
        for (const QFileInfo &f : d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::LocaleAware))
            if (f.fileName() != "Originale")
                files << f;
        files += d.entryInfoList({"*.pdf"}, QDir::Files, QDir::Time);
        QString shown = m_dir[tab];
        if (shown.startsWith(QDir::homePath()))
            shown.replace(0, QDir::homePath().size(), "~");
        m_crumb->setText(shown);
    }
    const QString root = tab == 1 ? paths::library() : QString();
    m_up->setVisible(tab != 0 && !m_dir[tab].isEmpty() && m_dir[tab] != root && m_dir[tab] != findPCloudDrive());
    m_newFolder->setVisible(tab != 0 && !m_dir[tab].isEmpty());
    for (const QFileInfo &f : std::as_const(files)) {
        if (!filter.isEmpty() && !f.fileName().contains(filter, Qt::CaseInsensitive))
            continue;
        auto *it = new QStandardItem(f.isDir() ? f.fileName() : f.completeBaseName());
        it->setData(f.absoluteFilePath(), PathRole);
        it->setData(f.isDir(), DirRole);
        it->setData(f.isDir() ? tr("Ordner") : friendlyTime(f.lastModified()), Qt::UserRole);
        it->setToolTip(f.absoluteFilePath());
        m_model->appendRow(it);
        if (f.isDir())
            continue;
        const QString key = f.absoluteFilePath() + "|" + QString::number(f.lastModified().toMSecsSinceEpoch());
        if (m_thumbs.contains(key))
            it->setData(m_thumbs[key], ThumbRole);
        else
            thumb(f.absoluteFilePath());
    }
    const bool none = m_model->rowCount() == 0;
    m_list->setVisible(!none);
    m_empty->setVisible(none);
    m_empty->setText(tab == 2 && m_dir[2].isEmpty()
                         ? tr("pCloud Drive ist hier nicht eingehängt.\nIn den Einstellungen kannst du pCloud verbinden.")
                     : !filter.isEmpty() ? tr("Nichts gefunden.")
                                         : tr("Noch nichts hier. Leg mit „Neue Notiz“ los oder öffne eine PDF."));
}

void StartPage::thumb(const QString &path)
{
    const QFileInfo f(path);
    // pCloud lädt Dateien erst beim Lesen; große Dateien dort nicht nur für ein Bildchen holen
    if (path.contains("pcloud", Qt::CaseInsensitive) && f.size() > 8 << 20)
        return;
    const QString key = path + "|" + QString::number(f.lastModified().toMSecsSinceEpoch());
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/seiten/" +
                          QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex()) + ".png";
    QPointer<StartPage> self(this);
    m_pool.start([=] {
        QImage img(cache);
        if (img.isNull()) {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                return;
            const auto src = PdfSource::open(file.readAll());
            if (!src)
                return;
            const PagePtr p = PdfSource::stateFor(src).pages.first();
            const QRectF r = p->rect();
            img = TileRenderer::renderPage(*p, 420 / std::max(r.width(), r.height()));
            QDir().mkpath(QFileInfo(cache).path());
            img.save(cache);
        }
        QMetaObject::invokeMethod(qApp, [=] {
            if (!self)
                return;
            const QPixmap pm = QPixmap::fromImage(img);
            self->m_thumbs.insert(key, pm);
            for (int i = 0; i < self->m_model->rowCount(); ++i)
                if (self->m_model->item(i)->data(PathRole).toString() == path)
                    self->m_model->item(i)->setData(pm, ThumbRole);
        });
    });
}

void StartPage::menu(const QPoint &p)
{
    const QModelIndex i = m_list->indexAt(p);
    if (!i.isValid())
        return;
    const QString path = i.data(PathRole).toString();
    const bool dir = i.data(DirRole).toBool();
    auto *m = new QMenu(window());
    m->setAttribute(Qt::WA_DeleteOnClose);
    if (!dir)
        m->addAction(theme::icon("pdf"), tr("Öffnen"), this, [=, this] { emit openFile(path); });
    m->addAction(theme::icon("edit"), tr("Umbenennen …"), this, [=, this] {
        const QFileInfo f(path);
        bool ok = false;
        const QString n = QInputDialog::getText(window(), tr("Umbenennen"), tr("Neuer Name:"), QLineEdit::Normal, dir ? f.fileName() : f.completeBaseName(), &ok).trimmed().replace('/', '-');
        if (!ok || n.isEmpty())
            return;
        const QString to = f.path() + "/" + n + (dir ? "" : ".pdf");
        if (QFileInfo::exists(to) || !QFile::rename(path, to))
            emit message(tr("Umbenennen nicht möglich. Gibt es den Namen schon?"));
        else
            replaceRecent(path, to);
        fill();
    });
    m->addAction(theme::icon("folder"), tr("Im Dateimanager zeigen"), this, [=] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).path())); });
    if (m_tabs->currentIndex() == 0)
        m->addAction(theme::icon("close"), tr("Aus der Liste nehmen"), this, [=, this] {
            QSettings s;
            QStringList r = s.value("recent").toStringList();
            r.removeAll(path);
            s.setValue("recent", r);
            fill();
        });
    m->addSeparator();
    m->addAction(theme::icon("trash"), tr("In den Papierkorb"), this, [=, this] {
        if (!QFile::moveToTrash(path))
            emit message(tr("Konnte nicht in den Papierkorb verschoben werden."));
        fill();
    });
    m->popup(m_list->viewport()->mapToGlobal(p));
}
