#include "Sidebar.h"

#include "Theme.h"
#include "pdf/PdfSource.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QScroller>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QThreadPool>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

// ================================================================ Seitenliste

PageModel::PageModel(Canvas *c, QObject *parent) : QAbstractListModel(parent), m_c(c) {}
int PageModel::rowCount(const QModelIndex &p) const { return p.isValid() || !m_c->document() ? 0 : m_c->document()->pageCount(); }
QVariant PageModel::data(const QModelIndex &i, int role) const
{
    if (role == Qt::DecorationRole)
        return m_c->tiles().preview(m_c->document()->state().pages[i.row()]);
    if (role == Qt::UserRole)
        return m_c->document()->page(i.row()).rect().size();
    if (role == Qt::UserRole + 1)
        return i.row() == current;
    return {};
}
Qt::ItemFlags PageModel::flags(const QModelIndex &i) const
{
    return i.isValid() ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled : Qt::ItemIsDropEnabled;
}
QMimeData *PageModel::mimeData(const QModelIndexList &l) const
{
    QByteArray b;
    for (const QModelIndex &i : l)
        b += QByteArray::number(i.row()) + ' ';
    auto *m = new QMimeData;
    m->setData(mimeTypes().first(), b);
    return m;
}
bool PageModel::dropMimeData(const QMimeData *d, Qt::DropAction, int row, int, const QModelIndex &parent)
{
    QVector<int> idx;
    for (const QByteArray &b : d->data(mimeTypes().first()).split(' '))
        if (!b.isEmpty())
            idx << b.toInt();
    if (row < 0)
        row = parent.isValid() ? parent.row() : rowCount();
    // erst nach dem Ziehen umbauen, die Ansicht hält noch Indizes
    QTimer::singleShot(0, this, [this, idx, row] {
        if (m_c->document())
            m_c->document()->movePages(idx, row);
    });
    return false;
}
void PageModel::reset()
{
    beginResetModel();
    endResetModel();
}
void PageModel::touch(quint64 page)
{
    const int i = m_c->document() ? m_c->document()->indexOf(page) : -1;
    if (i >= 0)
        emit dataChanged(index(i), index(i));
}

namespace {
constexpr int kThumbW = 148;
class ThumbDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    static QSize thumb(const QModelIndex &i)
    {
        const QSizeF s = i.data(Qt::UserRole).toSizeF();
        const double k = std::min(kThumbW / s.width(), 210 / s.height());
        return QSize(std::max(20, qRound(s.width() * k)), std::max(20, qRound(s.height() * k)));
    }
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &i) const override { return {kThumbW + 24, thumb(i).height() + 34}; }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        const theme::Colors &c = theme::colors();
        const bool cur = i.data(Qt::UserRole + 1).toBool(), sel = o.state & QStyle::State_Selected;
        const QSize t = thumb(i);
        const QRect r(o.rect.x() + (o.rect.width() - t.width()) / 2, o.rect.y() + 8, t.width(), t.height());
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        if (sel) {
            p->setPen(Qt::NoPen);
            p->setBrush(c.checked);
            p->drawRoundedRect(o.rect.adjusted(4, 1, -4, -1), 8, 8);
        }
        const QImage img = i.data(Qt::DecorationRole).value<QImage>();
        p->fillRect(r, Qt::white);
        if (!img.isNull()) {
            // sauber verkleinern statt pixelig
            const double k = p->device()->devicePixelRatioF();
            p->drawImage(r, img.scaled(t * k, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        }
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(cur ? c.accent : c.barBorder, cur ? 2.5 : 1));
        p->drawRect(QRectF(r).adjusted(-0.5, -0.5, 0.5, 0.5));
        p->setPen(cur ? c.accent : c.dim);
        QFont f = o.font;
        f.setPixelSize(12);
        f.setBold(cur);
        p->setFont(f);
        p->drawText(QRect(o.rect.x(), r.bottom() + 3, o.rect.width(), 18), Qt::AlignCenter, QString::number(i.row() + 1));
        p->restore();
    }
};
} // namespace

// ================================================================ Leiste

Sidebar::Sidebar(Canvas *canvas, QWidget *parent) : QWidget(parent), m_c(canvas)
{
    setObjectName("sidebar");
    setAttribute(Qt::WA_StyledBackground);
    setFixedWidth(200);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(4, 6, 4, 4);
    v->setSpacing(4);
    m_tabs = new QTabBar;
    m_tabs->setObjectName("mini");
    m_tabs->setDrawBase(false);
    m_tabs->setExpanding(true);
    for (const QString &s : {tr("Seiten"), tr("Inhalt"), tr("Suche")})
        m_tabs->addTab(s);
    v->addWidget(m_tabs);
    m_stack = new QStackedWidget;
    v->addWidget(m_stack, 1);
    connect(m_tabs, &QTabBar::currentChanged, m_stack, &QStackedWidget::setCurrentIndex);

    // Seiten
    auto *pw = new QWidget;
    auto *pl = new QVBoxLayout(pw);
    pl->setContentsMargins(0, 0, 0, 0);
    m_pages = new QListView;
    m_model = new PageModel(canvas, this);
    m_pages->setModel(m_model);
    m_pages->setItemDelegate(new ThumbDelegate(m_pages));
    m_pages->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_pages->setDragDropMode(QAbstractItemView::InternalMove);
    m_pages->setDragDropOverwriteMode(false);
    m_pages->setDropIndicatorShown(true);
    m_pages->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_pages->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_pages->setContextMenuPolicy(Qt::CustomContextMenu);
    m_pages->setResizeMode(QListView::Adjust);
    QScroller::grabGesture(m_pages->viewport(), QScroller::TouchGesture);
    pl->addWidget(m_pages, 1);
    auto *row = new QHBoxLayout;
    row->setSpacing(0);
    const auto btn = [&](const QString &ic, const QString &tip, const std::function<void(QToolButton *)> &f) {
        auto *b = new QToolButton;
        b->setIcon(theme::icon(ic));
        b->setIconSize({20, 20});
        b->setFixedSize(36, 34);
        b->setToolTip(tip);
        connect(b, &QToolButton::clicked, this, [=] { f(b); });
        row->addWidget(b);
    };
    const auto pages = [this] {
        QVector<int> s = selectedPages();
        return s.isEmpty() ? QVector<int>{m_c->currentPage()} : s;
    };
    btn("addpage", tr("Seite hinzufügen"), [this](QToolButton *b) { emit addPage(b); });
    btn("duplicate", tr("Duplizieren"), [=, this](QToolButton *) { if (m_c->document()) m_c->document()->duplicatePages(pages()); });
    btn("rotate", tr("Drehen"), [=, this](QToolButton *) { if (m_c->document()) m_c->document()->rotatePages(pages(), 90); });
    btn("trash", tr("Seite löschen"), [=, this](QToolButton *) {
        if (!m_c->document())
            return;
        const auto p = pages();
        if (p.size() >= m_c->document()->pageCount())
            emit m_c->message(tr("Mindestens eine Seite muss bleiben."));
        else
            m_c->document()->removePages(p);
    });
    btn("more", tr("Mehr"), [this](QToolButton *b) { emit pageMenu(b->mapToGlobal(QPoint(0, 0))); });
    pl->addLayout(row);
    m_stack->addWidget(pw);
    connect(m_pages, &QListView::clicked, this, [this](const QModelIndex &i) {
        if (!(QApplication::keyboardModifiers() & (Qt::ControlModifier | Qt::ShiftModifier)))
            m_c->goToPage(i.row());
    });
    connect(m_pages, &QWidget::customContextMenuRequested, this, [this](const QPoint &p) { emit pageMenu(m_pages->viewport()->mapToGlobal(p)); });

    // Inhaltsverzeichnis
    m_outline = new QTreeWidget;
    m_outline->setHeaderHidden(true);
    m_outline->setIndentation(12);
    m_outline->setWordWrap(true);
    QScroller::grabGesture(m_outline->viewport(), QScroller::TouchGesture);
    m_stack->addWidget(m_outline);
    connect(m_outline, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *it) {
        Document *d = m_c->document();
        for (int i = 0; d && i < d->pageCount(); ++i)
            if (d->page(i).src == d->state().primary && d->page(i).srcPage == it->data(0, Qt::UserRole).toInt())
                return m_c->goToPage(i, it->data(0, Qt::UserRole + 1).toDouble());
    });

    // Suche
    auto *sw = new QWidget;
    auto *sl = new QVBoxLayout(sw);
    sl->setContentsMargins(4, 2, 4, 0);
    m_edit = new QLineEdit;
    m_edit->setPlaceholderText(tr("Im Dokument suchen"));
    m_edit->setClearButtonEnabled(true);
    sl->addWidget(m_edit);
    m_info = new QLabel;
    m_info->setObjectName("dim");
    m_info->setWordWrap(true);
    sl->addWidget(m_info);
    m_results = new QListWidget;
    m_results->setWordWrap(true);
    m_results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QScroller::grabGesture(m_results->viewport(), QScroller::TouchGesture);
    sl->addWidget(m_results, 1);
    m_stack->addWidget(sw);
    m_delay.setSingleShot(true);
    m_delay.setInterval(220);
    connect(m_edit, &QLineEdit::textChanged, &m_delay, qOverload<>(&QTimer::start));
    connect(&m_delay, &QTimer::timeout, this, [this] { startSearch(m_edit->text()); });
    connect(m_edit, &QLineEdit::returnPressed, this, [this] {
        if (m_hits.isEmpty())
            return;
        const int step = QApplication::keyboardModifiers() & Qt::ShiftModifier ? -1 : 1;
        m_results->setCurrentRow((m_results->currentRow() + step + m_results->count()) % m_results->count());
    });
    connect(m_results, &QListWidget::currentRowChanged, this, &Sidebar::goToHit);
    connect(m_results, &QListWidget::itemClicked, this, [this] { goToHit(m_results->currentRow()); });

    connect(canvas, &Canvas::currentPageChanged, this, [this](int p) {
        const int old = m_model->current;
        m_model->current = p;
        emit m_model->dataChanged(m_model->index(old), m_model->index(old));
        emit m_model->dataChanged(m_model->index(p), m_model->index(p));
        if (isVisible())
            m_pages->scrollTo(m_model->index(p));
    });
    connect(&canvas->tiles(), &TileRenderer::previewReady, m_model, &PageModel::touch);
}

void Sidebar::setDocument(Document *doc)
{
    ++*m_gen;
    m_hits.clear();
    m_results->clear();
    m_info->clear();
    m_model->current = 0;
    m_model->reset();
    m_outline->clear();
    if (!doc)
        return;
    connect(doc, &Document::structureChanged, this, [this, doc] {
        if (m_c->document() != doc)
            return;
        const int y = m_pages->verticalScrollBar()->value();
        m_model->current = m_c->currentPage();
        m_model->reset();
        m_pages->verticalScrollBar()->setValue(y);
    });
    if (doc->state().primary) {
        QVector<QTreeWidgetItem *> stack;
        for (const OutlineEntry &e : doc->state().primary->outline()) {
            stack.resize(std::min<int>(e.level, stack.size()));
            auto *it = stack.isEmpty() ? new QTreeWidgetItem(m_outline) : new QTreeWidgetItem(stack.last());
            it->setText(0, e.title);
            it->setToolTip(0, e.title);
            it->setData(0, Qt::UserRole, e.page);
            it->setData(0, Qt::UserRole + 1, e.y);
            stack << it;
        }
        m_outline->expandToDepth(0);
    }
    m_tabs->setTabEnabled(1, m_outline->topLevelItemCount() > 0);
    if (m_tabs->currentIndex() == 1 && !m_tabs->isTabEnabled(1))
        m_tabs->setCurrentIndex(0);
    if (!m_edit->text().isEmpty())
        m_delay.start();
}

QVector<int> Sidebar::selectedPages() const
{
    QVector<int> r;
    if (m_tabs->currentIndex() == 0 && isVisible())
        for (const QModelIndex &i : m_pages->selectionModel()->selectedIndexes())
            r << i.row();
    std::sort(r.begin(), r.end());
    return r;
}

void Sidebar::showSearch()
{
    m_tabs->setCurrentIndex(2);
    m_edit->setFocus();
    m_edit->selectAll();
}

// ================================================================ Suche

void Sidebar::startSearch(const QString &needle)
{
    const int gen = ++*m_gen;
    m_hits.clear();
    m_results->clear();
    m_c->setSearchHits({});
    Document *doc = m_c->document();
    if (!doc || needle.trimmed().size() < 2) {
        m_info->setText(needle.isEmpty() ? QString() : tr("Mindestens zwei Zeichen"));
        return;
    }
    m_info->setText(tr("Suche …"));
    struct Found {
        quint64 page;
        int number;
        QVector<QRectF> rects;
        QString context;
    };
    const DocState st = doc->state();
    auto g = m_gen;
    QPointer<Sidebar> self(this);
    QThreadPool::globalInstance()->start([=] {
        QVector<Found> all;
        for (int i = 0; i < st.pages.size() && *g == gen && all.size() < 2000; ++i) {
            const PageState &p = *st.pages[i];
            if (p.src && !p.blank) {
                const auto t = p.src->text(p.srcPage, p.rot);
                for (const auto &h : t->find(needle)) {
                    const int a = std::max(0, h.first - 28), b = std::min<int>(t->text.size(), h.second + 40);
                    all << Found{p.id, i, t->quads(h.first, h.second), t->text.mid(a, b - a).simplified()};
                }
            }
            for (const ItemPtr &it : p.items) {
                const QString s = it->type == ItemType::Text ? it->text : it->type == ItemType::Table ? it->cells.join(' ') : QString();
                const int at = s.indexOf(needle.trimmed(), 0, Qt::CaseInsensitive);
                if (at >= 0)
                    all << Found{p.id, i, {it->bounds}, s.mid(std::max(0, at - 28), 80).simplified()};
            }
        }
        QMetaObject::invokeMethod(qApp, [=] {
            if (!self || *g != gen)
                return;
            QHash<quint64, QVector<QRectF>> marks;
            for (const Found &f : all) {
                self->m_hits << Hit{f.page, f.rects};
                marks[f.page] += f.rects;
                self->m_results->addItem(tr("Seite %1\n… %2 …").arg(f.number + 1).arg(f.context));
            }
            self->m_info->setText(all.isEmpty() ? tr("Nichts gefunden") : tr("%n Treffer", nullptr, int(all.size())));
            self->m_c->setSearchHits(marks);
            // Zum ersten Treffer ab der aktuellen Seite springen
            for (int i = 0; i < all.size(); ++i)
                if (all[i].number >= self->m_c->currentPage()) {
                    self->m_results->setCurrentRow(i);
                    return;
                }
            if (!all.isEmpty())
                self->m_results->setCurrentRow(0);
        });
    });
}

void Sidebar::goToHit(int i)
{
    if (i >= 0 && i < m_hits.size())
        m_c->setActiveHit(m_hits[i].page, m_hits[i].rects);
}
