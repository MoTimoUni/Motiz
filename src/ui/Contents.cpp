#include "Contents.h"

#include "Sheets.h"
#include "Theme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QThreadPool>
#include <QVBoxLayout>

using theme::colors;

namespace {
enum Kind { Head, Mark, Entry, Note };
enum { KindRole = Qt::UserRole, PageRole, YRole, CurrentRole, SubRole };

constexpr int kNumber = 34, kArrow = 26; // Spalten rechts: Seitenzahl, auf- und zuklappen

class ContentDelegate : public QStyledItemDelegate {
public:
    explicit ContentDelegate(ContentList *l) : QStyledItemDelegate(l), m_l(l) {}
    QFont font(const QModelIndex &i) const
    {
        const int k = i.data(KindRole).toInt();
        return k == Head ? theme::font(12, 700) : k == Mark ? theme::font(14, 600) : k == Note ? theme::font(13, 450)
                                                                                               : theme::font(13, i.parent().isValid() ? 500 : 620);
    }
    QRect textRect(const QRect &row, const QModelIndex &i) const
    {
        const int k = i.data(KindRole).toInt();
        if (k == Mark)
            return row.adjusted(36, 0, -46, 0);
        if (k != Entry)
            return row.adjusted(8, 0, -8, 0);
        return row.adjusted(8, 0, -kNumber - (i.model()->hasChildren(i) ? kArrow : 4), 0);
    }
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &i) const override
    {
        const int k = i.data(KindRole).toInt();
        if (k == Head)
            return {60, 38};
        if (k == Mark)
            return {60, i.data(SubRole).toString().isEmpty() ? 48 : 54};
        int depth = 0;
        for (QModelIndex p = i.parent(); p.isValid(); p = p.parent())
            ++depth;
        const int w = std::max(60, textRect(QRect(0, 0, m_l->viewport()->width() - depth * m_l->indentation(), 100), i).width());
        const QFontMetrics fm(font(i));
        const int h = fm.boundingRect(QRect(0, 0, w, 1000), Qt::TextWordWrap, i.data(Qt::DisplayRole).toString()).height();
        return {60, std::max(42, std::min(h, 3 * fm.lineSpacing() + 2) + 20)};
    }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        const theme::Colors &c = colors();
        const int k = i.data(KindRole).toInt();
        const bool cur = i.data(CurrentRole).toBool();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRect r = o.rect, t = textRect(r, i);
        if (cur) {
            p->setPen(Qt::NoPen);
            p->setBrush(c.soft);
            p->drawRoundedRect(QRectF(r).adjusted(0, 1, 0, -1), 10, 10);
        }
        const QFont f = font(i);
        p->setFont(f);
        p->setPen(k == Head || k == Note ? c.dim : cur ? c.accent : c.text);
        const QString s = i.data(Qt::DisplayRole).toString();
        if (k == Head) {
            p->drawText(t.adjusted(0, 6, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, s);
        } else if (k == Mark) {
            const QString sub = i.data(SubRole).toString();
            theme::icon(*p, "bookmarked", QPointF(r.left() + 19, r.center().y() + 0.5), 20, c.accent);
            const QString name = QFontMetrics(f).elidedText(s, Qt::ElideRight, t.width());
            if (sub.isEmpty()) {
                p->drawText(t, Qt::AlignLeft | Qt::AlignVCenter, name);
            } else {
                p->drawText(t.adjusted(0, 7, 0, -24), Qt::AlignLeft | Qt::AlignVCenter, name);
                p->setFont(theme::font(12, 450));
                p->setPen(c.dim);
                p->drawText(t.adjusted(0, 28, 0, -6), Qt::AlignLeft | Qt::AlignVCenter, sub);
            }
            theme::icon(*p, "more", QPointF(r.right() - 22, r.center().y() + 0.5), 20, c.dim);
        } else {
            p->setClipRect(r);
            const int lines = 3 * QFontMetrics(f).lineSpacing() + 2;
            QRect box = QFontMetrics(f).boundingRect(QRect(0, 0, t.width(), 1000), Qt::TextWordWrap, s);
            box = QRect(t.left(), 0, t.width(), std::min(box.height(), lines));
            box.moveCenter(QPoint(t.center().x(), r.center().y()));
            p->setClipRect(box.adjusted(0, -2, 2, 2));
            p->drawText(QRect(box.topLeft(), QSize(box.width(), 1000)), Qt::AlignLeft | Qt::TextWordWrap, s);
            p->setClipping(false);
            if (k == Entry) {
                const bool more = i.model()->hasChildren(i);
                p->setFont(theme::font(12, 500));
                p->setPen(cur ? c.accent : c.dim);
                p->drawText(QRect(t.right() + 1, r.top(), kNumber - (more ? 2 : 6), r.height()), Qt::AlignRight | Qt::AlignVCenter, QString::number(i.data(PageRole).toInt() + 1));
                if (more)
                    theme::icon(*p, m_l->isExpanded(i) ? "down" : "right", QPointF(r.right() - kArrow / 2 + 1, r.center().y() + 0.5), 16, c.dim);
            }
        }
        p->restore();
    }

private:
    ContentList *m_l;
};
} // namespace

// ================================================================ Liste

ContentList::ContentList(QWidget *parent) : QTreeWidget(parent)
{
    setObjectName("contents");
    setHeaderHidden(true);
    setIndentation(12);
    setRootIsDecorated(false);
    setExpandsOnDoubleClick(false);
    setSelectionMode(NoSelection);
    setFocusPolicy(Qt::NoFocus);
    setAutoScroll(false);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(ScrollPerPixel);
    setItemDelegate(new ContentDelegate(this));
    Flick::on(this)->held = [this](const QPoint &p) {
        if (QTreeWidgetItem *it = itemAt(p); it && held)
            held(it, p);
    };
}

QRect ContentList::rowRect(QTreeWidgetItem *it) const { return visualItemRect(it).translated(viewport()->pos()); }

void ContentList::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || !viewport()->rect().contains(e->pos()))
        return;
    if (QTreeWidgetItem *it = itemAt(e->pos()); it && tapped)
        tapped(it, e->pos());
}

void ContentList::contextMenuEvent(QContextMenuEvent *e)
{
    if (QTreeWidgetItem *it = itemAt(e->pos()); it && held)
        held(it, e->pos());
}

void ContentList::resizeEvent(QResizeEvent *e)
{
    QTreeWidget::resizeEvent(e);
    scheduleDelayedItemsLayout(); // die Höhe hängt vom Umbruch ab
}

// ================================================================ Reiter

Contents::Contents(Canvas *canvas, QWidget *parent) : QWidget(parent), m_c(canvas)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    m_mark = new TextButton(QString(), TextButton::Tonal, "bookmark");
    m_mark->setObjectName("side-mark");
    connect(m_mark, &QAbstractButton::clicked, this, [this] {
        if (Document *d = m_c->document()) {
            const int i = m_c->currentPage();
            d->setMark(i, !d->page(i).marked);
        }
    });
    v->addWidget(m_mark);
    m_list = new ContentList;
    v->addWidget(m_list, 1);
    const auto head = [this](const QString &t, Kind k) {
        auto *it = new QTreeWidgetItem(m_list, {t});
        it->setData(0, KindRole, k);
        it->setHidden(true);
        return it;
    };
    m_marksHead = head(tr("Lesezeichen"), Head);
    m_tocHead = head(tr("Inhalt"), Head);
    m_note = head({}, Note);
    m_list->tapped = [this](QTreeWidgetItem *it, const QPoint &p) {
        Document *d = m_c->document();
        const int k = it->data(0, KindRole).toInt();
        if (!d)
            return;
        if (k == Mark) {
            if (moreRect(it).adjusted(-4, -4, 8, 4).contains(p + m_list->viewport()->pos()))
                menu(it);
            else
                m_c->goToPage(d->indexOf(it->data(0, PageRole).toULongLong()));
        } else if (k == Entry) {
            const bool more = it->childCount() > 0, arrow = more && p.x() > m_list->viewport()->width() - kArrow - 6;
            if (arrow)
                return it->setExpanded(!it->isExpanded());
            it->setExpanded(true);
            const int page = it->data(0, PageRole).toInt();
            m_c->goToPage(page, it->data(0, YRole).toDouble());
        }
    };
    m_list->held = [this](QTreeWidgetItem *it, const QPoint &) {
        if (it->data(0, KindRole).toInt() == Mark)
            menu(it);
    };
    connect(m_list, &QTreeWidget::itemExpanded, this, &Contents::refreshCurrent);
    connect(m_list, &QTreeWidget::itemCollapsed, this, &Contents::refreshCurrent);
    connect(m_c, &Canvas::pagesChanged, this, &Contents::pagesChanged);
    connect(m_c, &Canvas::marksChanged, this, [this] {
        refreshButton();
        refreshMarks();
    });
    connect(m_c, &Canvas::currentPageChanged, this, [this] {
        refreshButton();
        refreshCurrent();
    });
}

void Contents::showEvent(QShowEvent *)
{
    if (m_stale)
        refreshToc();
}

void Contents::pagesChanged()
{
    if (m_doc != m_c->document()) {
        m_doc = m_c->document();
        setToc({});
        m_list->verticalScrollBar()->setValue(0);
    }
    refreshButton();
    refreshMarks();
    // Erst nachsehen, wenn jemand hinsieht: Lange Skripte öffnen sich sonst langsamer
    ++*m_gen;
    m_stale = true;
    m_busy = false;
    if (isVisible())
        refreshToc();
}

void Contents::refreshButton()
{
    Document *d = m_c->document();
    const int i = m_c->currentPage();
    m_mark->setEnabled(d);
    if (!d || i >= d->pageCount())
        return;
    const bool on = d->page(i).marked;
    m_mark->setText(on ? tr("Seite %1 ist gemerkt").arg(i + 1) : tr("Seite %1 merken").arg(i + 1));
    m_mark->setIconName(on ? "bookmarked" : "bookmark");
}

void Contents::refreshMarks()
{
    int at = m_list->indexOfTopLevelItem(m_marksHead) + 1;
    while (m_list->topLevelItem(at) != m_tocHead)
        delete m_list->takeTopLevelItem(at);
    Document *d = m_c->document();
    for (int i = 0; d && i < d->pageCount(); ++i) {
        const PageState &p = d->page(i);
        if (!p.marked)
            continue;
        auto *it = new QTreeWidgetItem({markName(p, i)});
        it->setData(0, KindRole, Mark);
        it->setData(0, PageRole, p.id);
        it->setData(0, SubRole, p.mark.isEmpty() ? QString() : tr("Seite %1").arg(i + 1));
        m_list->insertTopLevelItem(at++, it);
    }
    m_marksHead->setHidden(at == m_list->indexOfTopLevelItem(m_marksHead) + 1);
    m_tocHead->setHidden(m_toc.isEmpty() || m_marksHead->isHidden()); // allein braucht es keine Überschrift
}

void Contents::setNote(const QString &text)
{
    m_note->setText(0, text);
    m_note->setHidden(text.isEmpty());
}

void Contents::refreshToc()
{
    m_stale = false;
    const int gen = ++*m_gen;
    Document *d = m_c->document();
    if (!d)
        return setToc({});
    const DocState st = d->state();
    if (!toc::startsWithPdf(st)) {
        setToc({});
        return setNote(tr("Merke dir oben Seiten, die du oft brauchst."));
    }
    if (toc::hasOutline(st)) {
        setToc(toc::outline(st));
        return setNote({});
    }
    m_busy = true;
    if (m_toc.isEmpty())
        setNote(tr("Suche Überschriften …"));
    QPointer<Contents> self(this);
    QThreadPool::globalInstance()->start([st, gen, g = m_gen, self] {
        const auto l = toc::headings(st, [&] { return *g != gen; });
        QMetaObject::invokeMethod(qApp, [=] {
            if (!self || *g != gen)
                return;
            self->m_busy = false;
            self->setToc(l);
            self->setNote(l.isEmpty() ? tr("Diese PDF hat keine erkennbaren Überschriften. Merke dir oben Seiten, die du oft brauchst.") : QString());
        });
    });
}

void Contents::setToc(const QVector<TocEntry> &l)
{
    // Nur verschobene Seiten: Auf- und Zugeklapptes bleibt, wie es ist
    bool same = l.size() == m_toc.size();
    for (int i = 0; same && i < l.size(); ++i)
        same = l[i].title == m_toc[i].title && l[i].level == m_toc[i].level;
    m_toc = l;
    if (!same) {
        m_current = nullptr;
        m_items.clear();
        const int at = m_list->indexOfTopLevelItem(m_tocHead) + 1;
        while (m_list->topLevelItem(at) != m_note)
            delete m_list->takeTopLevelItem(at);
        QVector<QTreeWidgetItem *> stack;
        QList<QTreeWidgetItem *> top;
        for (const TocEntry &e : l) {
            stack.resize(std::min<int>(e.level, stack.size()));
            auto *it = new QTreeWidgetItem({e.title});
            it->setData(0, KindRole, Entry);
            stack.isEmpty() ? top.append(it) : stack.last()->addChild(it);
            stack << it;
            m_items << it;
        }
        m_list->insertTopLevelItems(at, top);
    }
    for (int i = 0; i < l.size(); ++i) {
        m_items[i]->setData(0, PageRole, l[i].page);
        m_items[i]->setData(0, YRole, l[i].y);
    }
    if (!same && l.size() <= 150) { // lange klappen erst beim Antippen auf
        const QSignalBlocker b(m_list);
        for (QTreeWidgetItem *it : std::as_const(m_items))
            it->setExpanded(true);
    }
    m_tocHead->setHidden(l.isEmpty() || m_marksHead->isHidden());
    refreshCurrent();
}

void Contents::refreshCurrent()
{
    const int page = m_c->currentPage();
    QTreeWidgetItem *now = nullptr;
    for (int i = 0; i < m_toc.size(); ++i)
        if (m_toc[i].page <= page)
            now = m_items[i];
    // Der erste Abschnitt einer Seite ist der, den man oben sieht
    for (int i = 0; i < m_toc.size(); ++i)
        if (m_toc[i].page == page) {
            now = m_items[i];
            break;
        }
    // Zugeklappt steht der Oberpunkt dafür
    for (QTreeWidgetItem *p = now ? now->parent() : nullptr; p; p = p->parent())
        if (!p->isExpanded())
            now = p;
    if (now == m_current)
        return;
    if (m_current)
        m_current->setData(0, CurrentRole, false);
    m_current = now;
    if (now) {
        now->setData(0, CurrentRole, true);
        m_list->scrollToItem(now);
    }
}

QRect Contents::moreRect(QTreeWidgetItem *it) const
{
    const QRect r = m_list->rowRect(it);
    return QRect(r.right() - 44, r.center().y() - 24, 44, 48);
}

void Contents::menu(QTreeWidgetItem *it)
{
    Document *d = m_c->document();
    const quint64 id = it->data(0, PageRole).toULongLong();
    const int i = d ? d->indexOf(id) : -1;
    if (i < 0)
        return;
    Menu::open(m_list, {{"rename", tr("Umbenennen"), [this, id] {
                             Document *d = m_c->document();
                             const int i = d ? d->indexOf(id) : -1;
                             if (i < 0)
                                 return;
                             Sheet::ask(this, tr("Lesezeichen"), {}, d->page(i).mark, tr("Umbenennen"), [this, id](const QString &t) {
                                 if (Document *d = m_c->document())
                                     d->setMark(d->indexOf(id), true, t);
                             });
                         }},
                        {"trash", tr("Entfernen"), [this, id] {
                             if (Document *d = m_c->document())
                                 d->setMark(d->indexOf(id), false);
                         }}},
               markName(d->page(i), i), 1, moreRect(it));
}
