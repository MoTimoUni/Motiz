#include "FileSearch.h"

#include "Files.h"
#include "Theme.h"

#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QVBoxLayout>

using theme::colors;

namespace {
enum Kind { FileRow, HitRow, MoreRow };
enum { KindRole = Qt::UserRole, FileRole, HitRole, AtRole, LengthRole, SubRole, PageRole, LastRole, DirRole, PathRole };
constexpr int kShown = 3, kGap = 12, kLeft = 66;

QString places(int n) { return n == 1 ? FileSearch::tr("1 Stelle") : FileSearch::tr("%n Stellen", nullptr, n); }
QRect dotsRect(const QRect &row) { return QRect(row.right() - 53, row.top() + kGap + 6, 48, 48); }

class HitDelegate : public QStyledItemDelegate {
public:
    explicit HitDelegate(QListView *l) : QStyledItemDelegate(l), m_l(l) {}
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &i) const override
    {
        const int k = i.data(KindRole).toInt(), end = i.data(LastRole).toBool() ? 6 : 0;
        return {100, end + (k == FileRow ? 60 + kGap : k == HitRow ? 54 : 44)};
    }
    // Text mit hervorgehobenem Treffer, höchstens lines Zeilen
    static void text(QPainter *p, const QRect &r, const QString &s, const QFont &f, const QColor &col, int at, int length, int lines)
    {
        QTextLayout t(s, f, p->device());
        QTextOption o;
        o.setWrapMode(QTextOption::WordWrap);
        t.setTextOption(o);
        if (at >= 0) {
            QTextCharFormat hit;
            hit.setForeground(colors().text);
            hit.setBackground(theme::mix(colors().panel, colors().accent, 0.28));
            hit.setFontWeight(700);
            t.setFormats({{at, length, hit}});
        }
        t.beginLayout();
        double y = 0;
        QVector<QTextLine> l;
        while (l.size() < lines) {
            QTextLine line = t.createLine();
            if (!line.isValid())
                break;
            line.setLineWidth(r.width());
            line.setPosition({0, y});
            y += line.height();
            l << line;
        }
        t.endLayout();
        p->setPen(col);
        const double top = r.top() + (r.height() - y) / 2;
        p->save();
        p->setClipRect(r.adjusted(-2, 0, 2, 0));
        for (const QTextLine &line : std::as_const(l))
            line.draw(p, QPointF(r.left(), top));
        p->restore();
    }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        const theme::Colors &c = colors();
        const int k = i.data(KindRole).toInt();
        const bool last = i.data(LastRole).toBool(), dir = i.data(DirRole).toBool();
        QRect r = o.rect.adjusted(8, k == FileRow ? kGap : 0, -8, last ? -6 : 0);
        p->save();
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        // Die Zeilen einer Datei bilden zusammen eine Karte
        p->setClipRect(r);
        p->setPen(Qt::NoPen);
        p->setBrush(c.panel);
        p->drawRoundedRect(QRectF(r).adjusted(0, k == FileRow ? 0 : -20, 0, last ? 0 : 20), 16, 16);
        p->setClipping(false);
        const QString s = i.data(Qt::DisplayRole).toString();
        if (k == FileRow) {
            const QString path = i.data(PathRole).toString();
            QRectF pic(r.left() + 14, r.top() + 8, 36, 46);
            const QPixmap pm = dir ? QPixmap() : Thumbs::get()->of(QFileInfo(path));
            if (!pm.isNull()) {
                if (pm.width() > pm.height()) { // Folien ganz zeigen
                    const QSizeF s = QSizeF(pm.size()).scaled(44, 46, Qt::KeepAspectRatio);
                    pic = QRectF(pic.center() - QPointF(s.width(), s.height()) / 2, s);
                }
                theme::shadow(*p, pic, 4, 1);
                const double h = std::min<double>(pm.height(), pm.width() * pic.height() / pic.width());
                p->drawPixmap(pic, pm, QRectF(0, 0, h * pic.width() / pic.height(), h));
            } else {
                theme::icon(*p, dir ? "folder" : "pdf", pic.center(), 28, dir ? c.accent : c.dim);
            }
            const QRect t(r.left() + kLeft, r.top() + 9, r.width() - kLeft - 56, 22);
            const QFont f = theme::font(15, 650);
            const QString name = QFontMetrics(f).elidedText(s, Qt::ElideRight, t.width());
            const int at = i.data(AtRole).toInt(), n = i.data(LengthRole).toInt();
            text(p, t, name, f, c.text, at >= 0 && at + n < name.size() + 1 ? at : -1, n, 1);
            const QFont f2 = theme::font(12, 450);
            p->setFont(f2);
            p->setPen(c.dim);
            p->drawText(t.translated(0, 22), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f2).elidedText(i.data(SubRole).toString(), Qt::ElideMiddle, t.width()));
            if (!dir)
                theme::icon(*p, "more", QRectF(dotsRect(o.rect)).center(), 22, c.dim);
        } else if (k == HitRow) {
            p->fillRect(QRectF(r.left() + kLeft, r.top(), r.width() - kLeft - 16, 1), c.border);
            p->setFont(theme::font(12, 650));
            p->setPen(c.accent);
            p->drawText(QRect(r.left() + kLeft, r.top(), 62, r.height()), Qt::AlignLeft | Qt::AlignVCenter, i.data(SubRole).toString());
            text(p, QRect(r.left() + kLeft + 66, r.top() + 3, r.width() - kLeft - 66 - 16, r.height() - 6), s, theme::font(13, 450), c.text, i.data(AtRole).toInt(),
                 i.data(LengthRole).toInt(), 2);
        } else {
            p->fillRect(QRectF(r.left() + kLeft, r.top(), r.width() - kLeft - 16, 1), c.border);
            p->setFont(theme::font(13, 600));
            p->setPen(c.accent);
            p->drawText(r.adjusted(kLeft, 0, -16, 0), Qt::AlignLeft | Qt::AlignVCenter, s);
        }
        p->restore();
    }

private:
    QListView *m_l;
};
} // namespace

// ================================================================ Liste

HitList::HitList(QWidget *parent) : QListView(parent)
{
    setObjectName("hits");
    setItemDelegate(new HitDelegate(this));
    setSelectionMode(NoSelection);
    setEditTriggers(NoEditTriggers);
    setFocusPolicy(Qt::NoFocus);
    setResizeMode(Adjust);
    setVerticalScrollMode(ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAutoFillBackground(false);
    Flick::on(this)->held = [this](const QPoint &p) {
        if (const QModelIndex i = indexAt(p); i.isValid() && held)
            held(i, p);
    };
    connect(Thumbs::get(), &Thumbs::ready, viewport(), qOverload<>(&QWidget::update));
}

void HitList::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || !viewport()->rect().contains(e->pos()))
        return;
    if (const QModelIndex i = indexAt(e->pos()); i.isValid() && tapped)
        tapped(i, e->pos());
}

void HitList::contextMenuEvent(QContextMenuEvent *e)
{
    if (const QModelIndex i = indexAt(e->pos()); i.isValid() && held)
        held(i, e->pos());
}

// ================================================================ Suche

FileSearch::FileSearch(QWidget *parent) : QWidget(parent), m_index(new TextIndex(this)), m_model(new QStandardItemModel(this))
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(2);
    m_info = dimLabel({});
    m_info->setContentsMargins(8, 0, 8, 0);
    v->addWidget(m_info);
    m_list = new HitList;
    m_list->setModel(m_model);
    v->addWidget(m_list, 1);
    m_list->tapped = [this](const QModelIndex &i, const QPoint &p) {
        const int k = i.data(KindRole).toInt(), n = i.data(FileRole).toInt();
        File &f = m_files[n];
        if (k == MoreRow && f.open) { // mehr merkt sich der Index nicht, die Suche im Dokument zeigt alle
            const TextIndex::Hit h = f.f.hits.last();
            emit openHit(f.f.path, h.page, h.nth, m_needle);
        } else if (k == MoreRow) {
            f.open = true;
            const int row = f.head->row();
            m_model->removeRows(row, f.rows);
            put(row, n);
        } else if (k == HitRow) {
            const TextIndex::Hit h = f.f.hits[i.data(HitRole).toInt()];
            emit openHit(f.f.path, h.page, h.nth, m_needle);
        } else if (f.f.dir) {
            emit openFolder(f.f.path);
        } else if (moreRect(i).adjusted(-4, -4, 8, 8).contains(p + m_list->viewport()->pos())) {
            emit menuRequested(f.f.path, moreRect(i));
        } else {
            emit openFile(f.f.path);
        }
    };
    m_list->held = [this](const QModelIndex &i, const QPoint &) {
        const File &f = m_files[i.data(FileRole).toInt()];
        if (i.data(KindRole).toInt() == FileRow && !f.f.dir)
            emit menuRequested(f.f.path, moreRect(i));
    };
    connect(m_index, &TextIndex::found, this, &FileSearch::add);
    connect(m_index, &TextIndex::progress, this, [this](int done, int total) {
        m_done = done;
        m_total = total;
        refreshInfo();
    });
    connect(m_index, &TextIndex::finished, this, [this](int unread) {
        m_total = 0;
        m_unread = unread;
        refreshInfo();
    });
}

QRect FileSearch::moreRect(const QModelIndex &i) const { return dotsRect(m_list->rowRect(i)); }

void FileSearch::stop()
{
    m_index->stop();
    m_model->clear();
    m_files.clear();
    m_at.clear();
    m_needle.clear();
    m_info->clear();
}

void FileSearch::search(const QString &needle, const QVector<TextIndex::Place> &places, const QStringList &files, const QString &hint)
{
    stop();
    m_needle = needle.simplified();
    m_hint = hint;
    m_done = m_total = m_unread = 0;
    m_index->search(m_needle, places, files);
    refreshInfo();
}

void FileSearch::add(const QVector<TextIndex::Found> &l)
{
    for (const TextIndex::Found &f : l) {
        const auto known = m_at.constFind(f.path);
        if (known == m_at.cend()) {
            m_at.insert(f.path, int(m_files.size()));
            m_files << File{f};
            put(m_model->rowCount(), int(m_files.size()) - 1);
            continue;
        }
        File &old = m_files[*known];
        const int row = old.head->row();
        m_model->removeRows(row, old.rows);
        old.f = f;
        put(row, *known);
    }
    refreshInfo();
}

void FileSearch::put(int row, int n)
{
    File &f = m_files[n];
    const auto item = [&](Kind k, const QString &text) {
        auto *it = new QStandardItem(text);
        it->setData(k, KindRole);
        it->setData(n, FileRole);
        return it;
    };
    QList<QStandardItem *> rows;
    const QFileInfo info(f.f.path);
    f.head = item(FileRow, TextIndex::displayName(f.f.path, f.f.dir));
    f.head->setData(f.f.path, PathRole);
    f.head->setData(f.f.dir, DirRole);
    f.head->setData(f.f.nameAt, AtRole);
    f.head->setData(m_needle.size(), LengthRole);
    QStringList sub{f.f.dir ? tr("Ordner") : friendlyTime(info.lastModified()), shortPath(info.path())};
    if (f.f.count)
        sub.prepend(places(f.f.count));
    f.head->setData(sub.join("  ·  "), SubRole);
    rows << f.head;
    const int show = f.open || f.f.hits.size() <= kShown + 1 ? int(f.f.hits.size()) : kShown;
    for (int k = 0; k < show; ++k) {
        const TextIndex::Hit &h = f.f.hits[k];
        auto *it = item(HitRow, h.text);
        it->setData(k, HitRole);
        it->setData(h.at, AtRole);
        it->setData(h.length, LengthRole);
        it->setData(h.page, PageRole);
        it->setData(tr("Seite %1").arg(h.page + 1), SubRole);
        rows << it;
    }
    if (f.f.count > show)
        rows << item(MoreRow, tr("%n weitere Stellen", nullptr, f.f.count - show));
    rows.last()->setData(true, LastRole);
    f.rows = int(rows.size());
    for (int k = 0; k < rows.size(); ++k)
        m_model->insertRow(row + k, rows[k]);
}

void FileSearch::refreshInfo()
{
    int hits = 0, files = 0;
    for (const File &f : std::as_const(m_files)) {
        hits += f.f.count;
        files += f.f.count > 0;
    }
    QStringList l;
    if (m_total)
        l << tr("Lese deine PDFs zum ersten Mal: %1 von %2").arg(m_done).arg(m_total);
    else if (m_index->running() && m_files.isEmpty())
        l << tr("Suche …");
    if (hits)
        l << places(hits) + (files > 1 ? tr(" in %1 Dateien").arg(files) : QString());
    else if (!m_index->running() && m_files.isEmpty())
        l << tr("Nichts gefunden.");
    if (m_needle.size() < 2)
        l << tr("Ab zwei Buchstaben auch im Text der Dateien.");
    if (m_unread == 1)
        l << tr("Eine PDF ließ sich nicht durchsuchen (Passwort, beschädigt oder zu groß).");
    else if (m_unread)
        l << tr("%n PDFs ließen sich nicht durchsuchen (Passwort, beschädigt oder zu groß).", nullptr, m_unread);
    if (!m_hint.isEmpty())
        l << m_hint;
    m_info->setText(l.join("  ·  "));
}

QString FileSearch::info() const { return m_info->text(); }

QStringList FileSearch::rows() const
{
    QStringList l;
    for (int i = 0; i < m_model->rowCount(); ++i) {
        const QModelIndex x = m_model->index(i, 0);
        const int k = x.data(KindRole).toInt();
        l << (k == FileRow ? x.data().toString() : k == HitRow ? "  S. " + QString::number(x.data(PageRole).toInt() + 1) + ' ' + x.data().toString() : "  +" + x.data().toString());
    }
    return l;
}
