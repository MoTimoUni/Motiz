#include "SelectionBar.h"

#include "Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
class StylePanel : public PopupPanel {
public:
    using PopupPanel::PopupPanel;
    QVBoxLayout *box() { return m_box; }
};
} // namespace

SelectionBar::SelectionBar(Canvas *canvas, QWidget *stage, QWidget *window) : QFrame(stage), m_c(canvas)
{
    setObjectName("panel");
    setAttribute(Qt::WA_StyledBackground);
    setAttribute(Qt::WA_NoMousePropagation);
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(5, 4, 5, 4);
    l->setSpacing(1);

    auto *sp = new StylePanel(window);
    m_style = sp;
    m_color = new ColorGrid;
    m_fill = new ColorGrid(true);
    m_width = new ValueSlider(tr("Stärke"), 0.3, 40, " pt", 1, true);
    m_font = new ValueSlider(tr("Schriftgröße"), 5, 96, " pt", 0, true);
    m_opacity = new ValueSlider(tr("Deckkraft"), 5, 100, " %", 0, false);
    sp->box()->addWidget(m_color);
    m_fillBox = new QWidget;
    auto *fl = new QVBoxLayout(m_fillBox);
    fl->setContentsMargins(0, 0, 0, 0);
    auto *lab = new QLabel(tr("Füllung"));
    lab->setObjectName("heading");
    fl->addWidget(lab);
    fl->addWidget(m_fill);
    sp->box()->addWidget(m_fillBox);
    sp->box()->addWidget(m_width);
    sp->box()->addWidget(m_font);
    sp->box()->addWidget(m_opacity);
    connect(m_color, &ColorGrid::picked, this, [this](const QColor &c) { m_c->modifySelection([c](Item &i) { i.color = c; }); });
    connect(m_fill, &ColorGrid::picked, this, [this](const QColor &c) {
        m_c->modifySelection([c](Item &i) {
            if (i.type != ItemType::Shape && i.type != ItemType::Text && i.type != ItemType::Table)
                return;
            QColor f = c;
            if (f.alpha() && i.type == ItemType::Shape)
                f.setAlphaF(i.fill.alpha() ? i.fill.alphaF() : 0.35f);
            i.fill = f;
        });
    });
    connect(m_width, &ValueSlider::changed, this, [this](double v) {
        m_c->modifySelection([v](Item &i) {
            if (i.type == ItemType::Stroke || i.type == ItemType::Shape || i.type == ItemType::Table)
                i.width = v;
        });
    });
    connect(m_font, &ValueSlider::changed, this, [this](double v) {
        m_c->modifySelection([v](Item &i) {
            if (i.type == ItemType::Text || i.type == ItemType::Table)
                i.fontSize = v;
        });
    });
    connect(m_opacity, &ValueSlider::changed, this, [this](double v) { m_c->modifySelection([v](Item &i) { i.opacity = v / 100; }); });

    for (ValueSlider *s : {m_width, m_font, m_opacity}) {
        connect(s, &ValueSlider::started, this, [this] { if (m_c->document()) m_c->document()->beginGesture(); });
        connect(s, &ValueSlider::finished, this, [this] { if (m_c->document()) m_c->document()->endGesture(); });
    }

    m_styleBtn = add("palette", tr("Farbe und Stärke"), [this] {
        m_style->popup(m_styleBtn);
    });
    m_edit = add("edit", tr("Text bearbeiten"), [this] {
        // Doppelklick-Ersatz für Stift und Finger
        const ItemList s = m_c->selection();
        if (s.size() == 1)
            QMetaObject::invokeMethod(m_c, "editSelected");
    });
    const auto table = [this](const std::function<void(Item &)> &f) {
        m_c->modifySelection([&f](Item &i) {
            if (i.type != ItemType::Table)
                return;
            while (i.cells.size() < i.cols.size() * i.rows.size())
                i.cells << QString();
            f(i);
        });
    };
    m_table << add("rowadd", tr("Zeile anhängen"), [=] {
        table([](Item &i) {
            const double h = i.rows.last(), k = 1 / (1 + h);
            i.rect.setHeight(i.rect.height() * (1 + h));
            i.rows << h;
            for (double &r : i.rows) r *= k;
            for (int c = 0; c < i.cols.size(); ++c) i.cells << QString();
        });
    });
    m_table << add("rowdel", tr("Letzte Zeile entfernen"), [=] {
        table([](Item &i) {
            if (i.rows.size() < 2) return;
            const double h = i.rows.takeLast();
            i.rect.setHeight(i.rect.height() * (1 - h));
            for (double &r : i.rows) r /= 1 - h;
            i.cells.resize(i.cols.size() * i.rows.size());
        });
    });
    m_table << add("coladd", tr("Spalte anhängen"), [=] {
        table([](Item &i) {
            const int nc = i.cols.size();
            for (int r = i.rows.size(); r >= 1; --r) i.cells.insert(r * nc, QString());
            const double w = i.cols.last(), k = 1 / (1 + w);
            i.rect.setWidth(i.rect.width() * (1 + w));
            i.cols << w;
            for (double &c : i.cols) c *= k;
        });
    });
    m_table << add("coldel", tr("Letzte Spalte entfernen"), [=] {
        table([](Item &i) {
            const int nc = i.cols.size();
            if (nc < 2) return;
            for (int r = i.rows.size(); r >= 1; --r) i.cells.removeAt(r * nc - 1);
            const double w = i.cols.takeLast();
            i.rect.setWidth(i.rect.width() * (1 - w));
            for (double &c : i.cols) c /= 1 - w;
        });
    });
    m_table << add("header", tr("Kopfzeile ein/aus"), [=] { table([](Item &i) { i.headerRow = !i.headerRow; }); });
    add("duplicate", tr("Duplizieren"), [this] { m_c->duplicateSelection(); });
    add("copy", tr("Kopieren"), [this] {
        m_c->copySelection();
        emit m_c->message(tr("Kopiert"));
    });
    add("front", tr("Nach vorn"), [this] { m_c->raiseSelection(true); });
    add("back", tr("Nach hinten"), [this] { m_c->raiseSelection(false); });
    add("trash", tr("Löschen"), [this] { m_c->deleteSelection(); });
    hide();
    connect(canvas, &Canvas::selectionChanged, this, &SelectionBar::refresh);
    connect(canvas, &Canvas::viewChanged, this, [this] {
        if (isVisible())
            place();
    });
}

QToolButton *SelectionBar::add(const QString &icon, const QString &tip, const std::function<void()> &f)
{
    auto *b = new QToolButton;
    b->setIcon(theme::icon(icon));
    b->setIconSize({22, 22});
    b->setFixedSize(38, 38);
    b->setToolTip(tip);
    b->setObjectName("sel-" + icon);
    layout()->addWidget(b);
    connect(b, &QToolButton::clicked, this, f);
    return b;
}

void SelectionBar::refresh()
{
    const bool show = m_c->hasSelection() && !m_c->isDrawing() && !m_c->isEditing();
    if (!show) {
        hide();
        if (!m_c->hasSelection())
            m_style->hide();
        return;
    }
    const ItemList &s = m_c->selection();
    bool width = false, fill = false, font = false, color = false;
    const Item *first = s.first().get();
    for (const ItemPtr &i : s) {
        width |= i->type == ItemType::Stroke || i->type == ItemType::Shape || i->type == ItemType::Table;
        fill |= (i->type == ItemType::Shape && !isLineShape(i->shape)) || i->type == ItemType::Text || i->type == ItemType::Table;
        font |= i->type == ItemType::Text || i->type == ItemType::Table;
        color |= i->type != ItemType::Image && i->type != ItemType::PdfClip;
    }
    const bool table = s.size() == 1 && first->type == ItemType::Table;
    for (QToolButton *b : std::as_const(m_table))
        b->setVisible(table);
    m_edit->setVisible(s.size() == 1 && (table || first->type == ItemType::Text));
    m_color->setVisible(color);
    m_fillBox->setVisible(fill);
    m_width->setVisible(width);
    m_font->setVisible(font);
    m_color->setColor(first->color);
    m_fill->setColor(first->fill);
    m_width->setValue(first->width);
    m_font->setValue(first->fontSize);
    m_opacity->setValue(first->opacity * 100);
    if (m_style->isVisible())
        m_style->adjustSize();
    adjustSize();
    place();
    QFrame::show();
    raise();
}

void SelectionBar::place()
{
    const QRect r = m_c->selectionRect().translated(m_c->pos());
    const QSize st = parentWidget()->size();
    int y = r.top() - height() - 46; // über dem Drehgriff
    if (y < 6)
        y = r.bottom() + 18;
    if (y + height() > st.height() - 6)
        y = std::max(6, st.height() - height() - 6);
    move(std::clamp(r.center().x() - width() / 2, 6, std::max(6, st.width() - width() - 6)), y);
}
