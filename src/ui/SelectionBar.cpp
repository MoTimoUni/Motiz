#include "SelectionBar.h"

#include "Theme.h"

#include <QHBoxLayout>
#include <QLabel>

namespace {
class StylePanel : public PopupPanel {
public:
    using PopupPanel::PopupPanel;
    QVBoxLayout *box() { return m_box; }
};
} // namespace

SelectionBar::SelectionBar(Canvas *canvas, QWidget *stage, QWidget *window) : Surface(stage, 20, 2), m_c(canvas)
{
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(6, 5, 6, 5);
    l->setSpacing(1);

    auto *sp = new StylePanel(window);
    m_style = sp;
    m_color = new ColorGrid;
    m_fill = new ColorGrid(true);
    m_width = new ValueSlider(tr("Stärke"), 0.3, 40, " pt", 1, true);
    m_width->setTrack(ValueSlider::Wedge);
    m_opacity = new ValueSlider(tr("Deckkraft"), 5, 100, tr(" %"), 0, false);
    m_opacity->setObjectName("sel-opacity");
    // Eigener Regler: Eine zu 35 % gedeckte Füllung bekäme man mit dem für die ganze Form nur noch blasser
    m_fillOpacity = new ValueSlider(tr("Deckkraft der Füllung"), 5, 100, tr(" %"), 0, false);
    m_fillOpacity->setObjectName("sel-fill-opacity");
    sp->box()->addWidget(m_color);
    m_fillBox = new QWidget;
    auto *fl = new QVBoxLayout(m_fillBox);
    fl->setContentsMargins(0, 0, 0, 0);
    fl->addWidget(heading(tr("Füllung")));
    fl->addWidget(m_fill);
    fl->addWidget(m_fillOpacity);
    sp->box()->addWidget(m_fillBox);
    sp->box()->addWidget(m_width);
    sp->box()->addWidget(m_opacity);
    connect(m_color, &ColorGrid::picked, this, [this](const QColor &c) { m_c->modifySelection([c](Item &i) { i.color = c; }); });
    connect(m_fill, &ColorGrid::picked, this, [this](const QColor &c) {
        m_c->modifySelection([c](Item &i) {
            if (i.type != ItemType::Shape && i.type != ItemType::Text && i.type != ItemType::Table)
                return;
            QColor f = c;
            if (f.alpha() && (i.fill.alpha() || i.type == ItemType::Shape))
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
    connect(m_opacity, &ValueSlider::changed, this, [this](double v) { m_c->modifySelection([v](Item &i) { i.opacity = v / 100; }); });
    connect(m_fillOpacity, &ValueSlider::changed, this, [this](double v) {
        m_c->modifySelection([v](Item &i) {
            if (i.fill.alpha())
                i.fill.setAlphaF(float(v / 100));
        });
    });

    buildFont(window);
    for (ValueSlider *s : {m_width, m_size, m_opacity, m_fillOpacity}) {
        connect(s, &ValueSlider::started, this, [this] { if (m_c->document()) m_c->document()->beginGesture(); });
        connect(s, &ValueSlider::finished, this, [this] { if (m_c->document()) m_c->document()->endGesture(); });
    }

    m_styleBtn = add("palette", tr("Farbe"), [this] {
        openPanel(m_style, m_styleBtn);
    });
    m_edit = add("edit", tr("Text"), [this] {
        // Doppelklick-Ersatz für Stift und Finger
        const ItemList s = m_c->selection();
        if (s.size() == 1)
            QMetaObject::invokeMethod(m_c, "editSelected");
    });
    m_smaller = add("textsmaller", tr("Kleiner"), [this] { resizeText([this] { m_c->stepTextSize(-1); }); });
    m_fontBtn = add("text", tr("Schrift"), [this] { openPanel(m_font, m_fontBtn); });
    m_fontBtn->setObjectName("sel-font");
    m_bigger = add("textbigger", tr("Größer"), [this] { resizeText([this] { m_c->stepTextSize(1); }); });
    for (IconButton *b : {m_smaller, m_bigger}) {
        b->setAutoRepeat(true);
        b->setAutoRepeatDelay(400);
        b->setAutoRepeatInterval(120);
    }
    m_bold = add("bold", tr("Fett"), [this] { m_c->styleText([on = !m_c->textStyle().bold](Item &i) { i.bold = on; }); });
    m_italic = add("italic", tr("Kursiv"), [this] { m_c->styleText([on = !m_c->textStyle().italic](Item &i) { i.italic = on; }); });
    m_done = add("check", tr("Fertig"), [this] { m_c->finishEditing(); });
    m_done->setObjectName("sel-done");
    const auto table = [this](const std::function<void(Item &)> &f) {
        m_c->modifySelection([&f](Item &i) {
            if (i.type != ItemType::Table)
                return;
            while (i.cells.size() < i.cols.size() * i.rows.size())
                i.cells << QString();
            f(i);
        });
    };
    m_table = add("table", tr("Tabelle"), [=, this] {
        QVector<MenuItem> t;
        t << MenuItem{"rowadd", tr("Zeile anhängen"), [=] {
            table([](Item &i) {
                const double h = i.rows.last(), k = 1 / (1 + h);
                i.rect.setHeight(i.rect.height() * (1 + h));
                i.rows << h;
                for (double &r : i.rows) r *= k;
                for (int c = 0; c < i.cols.size(); ++c) i.cells << QString();
            });
        }};
        t << MenuItem{"rowdel", tr("Letzte Zeile entfernen"), [=] {
            table([](Item &i) {
                if (i.rows.size() < 2) return;
                const double h = i.rows.takeLast();
                i.rect.setHeight(i.rect.height() * (1 - h));
                for (double &r : i.rows) r /= 1 - h;
                i.cells.resize(i.cols.size() * i.rows.size());
            });
        }};
        t << MenuItem{"coladd", tr("Spalte anhängen"), [=] {
            table([](Item &i) {
                const int nc = i.cols.size();
                for (int r = i.rows.size(); r >= 1; --r) i.cells.insert(r * nc, QString());
                const double w = i.cols.last(), k = 1 / (1 + w);
                i.rect.setWidth(i.rect.width() * (1 + w));
                i.cols << w;
                for (double &c : i.cols) c *= k;
            });
        }};
        t << MenuItem{"coldel", tr("Letzte Spalte entfernen"), [=] {
            table([](Item &i) {
                const int nc = i.cols.size();
                if (nc < 2) return;
                for (int r = i.rows.size(); r >= 1; --r) i.cells.removeAt(r * nc - 1);
                const double w = i.cols.takeLast();
                i.rect.setWidth(i.rect.width() * (1 - w));
                for (double &c : i.cols) c /= 1 - w;
            });
        }};
        MenuItem head{"header", tr("Kopfzeile"), [=] { table([](Item &i) { i.headerRow = !i.headerRow; }); }};
        head.checked = m_c->hasSelection() && m_c->selection().first()->headerRow;
        t << MenuItem{} << head;
        Menu::open(m_table, t);
    });
    m_crop = add("snip", tr("Zuschneiden"), [this] { m_c->startCrop(); });
    m_crop->setObjectName("sel-crop");
    m_wide = add("fitwidth", tr("Seitenbreite"), [this] { m_c->fillPageWidth(); });
    m_wide->setObjectName("sel-wide");
    m_cropAll = add("image", tr("Ganzes Bild"), [this] { m_c->resetCrop(); });
    m_cropAll->setObjectName("sel-cropall");
    m_cropDone = add("check", tr("Fertig"), [this] { m_c->endCrop(); });
    m_cropDone->setObjectName("sel-cropdone");
    m_double = add("duplicate", tr("Doppeln"), [this] { m_c->duplicateSelection(); });
    const auto copy = [this] {
        m_c->copySelection();
        emit m_c->message(tr("Kopiert"));
    };
    m_copy = add("copy", tr("Kopieren"), copy);
    auto *more = add("more", tr("Mehr"), {});
    connect(more, &QAbstractButton::clicked, this, [=, this] {
        QVector<MenuItem> l;
        if (m_double->isHidden()) // in der Leiste war kein Platz
            l << MenuItem{"duplicate", tr("Doppeln"), [this] { m_c->duplicateSelection(); }} << MenuItem{"copy", tr("Kopieren"), copy};
        l << MenuItem{"cut", tr("Ausschneiden"), [this] { m_c->cutSelection(); }}
          << MenuItem{"front", tr("Nach vorn holen"), [this] { m_c->raiseSelection(true); }}
          << MenuItem{"back", tr("Nach hinten legen"), [this] { m_c->raiseSelection(false); }}
          << MenuItem{}
          << MenuItem{"selectall", tr("Alles auf der Seite"), [this] { m_c->selectAll(); }};
        Menu::open(more, l);
    });
    add("trash", tr("Löschen"), [this] { m_c->deleteSelection(); });
    hide();
    connect(canvas, &Canvas::selectionChanged, this, &SelectionBar::refresh);
    connect(canvas, &Canvas::viewChanged, this, [this] {
        if (isVisible())
            place();
    });
}

IconButton *SelectionBar::add(const QString &icon, const QString &name, const std::function<void()> &f)
{
    auto *b = new IconButton(icon, name);
    b->setCaption(true);
    b->setObjectName("sel-" + icon);
    layout()->addWidget(b);
    if (f)
        connect(b, &QAbstractButton::clicked, this, f);
    return b;
}

void SelectionBar::buildFont(QWidget *window)
{
    static const QStringList families = {"Sans", "Serif", "Mono"};
    auto *sp = new StylePanel(window);
    m_font = sp;
    m_size = new ValueSlider(tr("Schriftgröße"), 5, 96, " pt", 0, true);
    m_size->setObjectName("font-size");
    m_family = new Segments({tr("Schlicht"), tr("Serifen"), tr("Maschine")});
    m_boldRow = new TextButton(tr("Fett"), TextButton::Tonal, "bold");
    m_italicRow = new TextButton(tr("Kursiv"), TextButton::Tonal, "italic");
    m_align = new Segments({tr("Links"), tr("Mitte"), tr("Rechts")});
    m_align->setObjectName("font-align");
    m_align->setIcons({"alignleft", "aligncenter", "alignright"});
    m_top = new Segments({tr("In der Mitte"), tr("Oben")});
    m_top->setObjectName("font-top");
    m_ink = new ColorGrid;
    m_ink->setObjectName("font-color");
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    row->addWidget(m_boldRow, 1);
    row->addWidget(m_italicRow, 1);
    sp->box()->addWidget(m_size);
    sp->box()->addWidget(m_family);
    sp->box()->addLayout(row);
    sp->box()->addWidget(m_align);
    sp->box()->addWidget(m_top);
    sp->box()->addWidget(heading(tr("Textfarbe")));
    sp->box()->addWidget(m_ink);
    connect(m_size, &ValueSlider::changed, this, [this](double v) { resizeText([this, v] { m_c->setTextSize(v); }); });
    connect(m_family, &Segments::changed, this, [this](int k) { m_c->styleText([k](Item &i) { i.family = families[k]; }); });
    connect(m_boldRow, &QAbstractButton::clicked, this, [this] { m_c->styleText([on = !m_c->textStyle().bold](Item &i) { i.bold = on; }); });
    connect(m_italicRow, &QAbstractButton::clicked, this, [this] { m_c->styleText([on = !m_c->textStyle().italic](Item &i) { i.italic = on; }); });
    connect(m_align, &Segments::changed, this, [this](int k) { m_c->styleText([k](Item &i) { i.align = TextAlign(k + 1); }); });
    connect(m_top, &Segments::changed, this, [this](int k) { m_c->styleText([k](Item &i) { i.textTop = k == 1 && i.type == ItemType::Shape; }); });
    // Ein Textfeld hat nur eine Farbe, in Formen und Tabellen gehört color zur Linie
    connect(m_ink, &ColorGrid::picked, this, [this](const QColor &c) { m_c->styleText([c](Item &i) { (i.type == ItemType::Text ? i.color : i.textColor) = c; }); });
}

void SelectionBar::resizeText(const std::function<void()> &f)
{
    m_still = isVisible();
    f();
    m_still = false;
}

void SelectionBar::refresh()
{
    const bool editing = m_c->isEditing();
    const bool show = editing || (m_c->hasSelection() && !m_c->isFresh() && !m_c->isDrawing());
    if (!show) {
        hide();
        if (!m_c->hasSelection()) {
            m_style->hide();
            m_font->hide();
        }
        return;
    }
    if (m_c->hasTextStyle()) {
        const Item s = m_c->textStyle();
        m_fontBtn->setGlyph(QString::number(qRound(s.fontSize)));
        m_size->setValue(s.fontSize);
        m_family->setValue(s.family == QLatin1String("Serif") ? 1 : s.family == QLatin1String("Mono") ? 2 : 0);
        for (TouchButton *b : {static_cast<TouchButton *>(m_bold), static_cast<TouchButton *>(m_boldRow)})
            b->setOn(s.bold);
        for (TouchButton *b : {static_cast<TouchButton *>(m_italic), static_cast<TouchButton *>(m_italicRow)})
            b->setOn(s.italic);
        m_align->setValue(int(s.aligned()) - 1);
        m_top->setValue(s.textTop);
        m_top->setVisible(s.type == ItemType::Shape);
        m_ink->setColor(s.ink());
    }
    if (editing) { // nur, was zur Schrift gehört
        m_style->hide();
        for (IconButton *b : findChildren<IconButton *>(Qt::FindDirectChildrenOnly))
            b->setVisible(b == m_smaller || b == m_fontBtn || b == m_bigger || b == m_bold || b == m_italic || b == m_done);
        adjustSize();
        place();
        QWidget::show();
        raise();
        return;
    }
    const ItemList &s = m_c->selection();
    bool width = false, fill = false, color = false;
    const bool font = m_c->hasTextStyle();
    const Item *first = s.first().get();
    for (const ItemPtr &i : s) {
        width |= i->type == ItemType::Stroke || i->type == ItemType::Shape || i->type == ItemType::Table;
        fill |= (i->type == ItemType::Shape && !isLineShape(i->shape)) || i->type == ItemType::Text || i->type == ItemType::Table;
        color |= i->type != ItemType::Image && i->type != ItemType::PdfClip;
    }
    const bool table = s.size() == 1 && first->type == ItemType::Table, crop = m_c->isCropping();
    if (crop)
        m_style->hide();
    // Beim Zuschneiden zählen nur „Ganzes Bild“ und „Fertig“
    for (IconButton *b : findChildren<IconButton *>(Qt::FindDirectChildrenOnly))
        b->setVisible(!crop);
    for (IconButton *b : {m_bold, m_italic, m_done})
        b->hide();
    for (IconButton *b : {m_smaller, m_fontBtn, m_bigger})
        b->setVisible(!crop && font);
    if (!font)
        m_font->hide();
    m_wide->setVisible(!crop && m_c->canFillWidth());
    m_crop->setVisible(!crop && m_c->canCropSelection());
    m_cropAll->setVisible(crop);
    m_cropDone->setVisible(crop);
    m_table->setVisible(table);
    m_styleBtn->setDot(color ? QColor(first->color.rgb()) : QColor());
    m_edit->setVisible(!crop && s.size() == 1 && (table || first->type == ItemType::Text || holdsText(*first)));
    m_color->setVisible(color);
    m_fillBox->setVisible(fill);
    m_width->setVisible(width);
    m_color->setColor(first->color);
    m_fill->setColor(first->fill);
    const auto filled = std::find_if(s.begin(), s.end(), [](const ItemPtr &i) { return i->fill.alpha() > 0; });
    m_fillOpacity->setVisible(filled != s.end());
    if (filled != s.end()) {
        m_fillOpacity->setTrack(ValueSlider::Fade, QColor((*filled)->fill.rgb()));
        m_fillOpacity->setValue((*filled)->fill.alphaF() * 100);
    }
    m_width->setValue(first->width);
    m_opacity->setValue(first->opacity * 100);
    // Schmales Fenster: Die Größe steht auch im Feld hinter „Schrift“, Doppeln und Kopieren dann unter „Mehr“
    const QMargins in = m_c->insets();
    for (const auto &some : {QVector<IconButton *>{m_smaller, m_bigger}, QVector<IconButton *>{m_double, m_copy}})
        if (layout()->totalSizeHint().width() > parentWidget()->width() - in.left() - in.right() - 16)
            for (IconButton *b : some)
                b->hide();
    adjustSize();
    place();
    QWidget::show();
    raise();
}

QRect SelectionBar::target() const { return (m_c->isEditing() ? m_c->editorRect() : m_c->selectionRect()).translated(m_c->pos()); }

void SelectionBar::openPanel(PopupPanel *p, QWidget *anchor)
{
    p->keepClear(parentWidget(), target());
    p->popup(anchor);
}

void SelectionBar::place()
{
    if (m_still)
        return;
    const bool editing = m_c->isEditing();
    const QRect r = target();
    const QSize st = parentWidget()->size();
    const QMargins in = m_c->insets(); // nicht unter die Werkzeugleiste
    const int top = in.top() + 8, bottom = st.height() - in.bottom() - 8 - height();
    int y = r.top() - height() - (editing ? 16 : 54); // über dem Drehgriff
    if (y < top)
        y = r.bottom() + 24;
    if (y > bottom)
        y = editing && m_c->cursorLow() ? top : std::max(top, bottom); // nicht über der Zeile, in der man gerade tippt
    const int l = in.left() + 8;
    move(std::clamp(r.center().x() - width() / 2, l, std::max(l, st.width() - in.right() - width() - 8)), y);
}
