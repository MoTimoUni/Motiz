#include "Panels.h"

#include "Theme.h"
#include "core/Language.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <cmath>

using theme::colors;

// ================================================================ Bausteine

static void paintDash(QPainter &p, const QRectF &r, LineDash d)
{
    Item it;
    it.type = ItemType::Shape;
    it.shape = ShapeKind::Line;
    it.dash = d;
    it.width = 2.4;
    it.color = colors().text;
    it.pts = {{float(r.left() + 4), float(r.center().y()), 0.5f}, {float(r.right() - 4), float(r.center().y()), 0.5f}};
    paintItem(p, *finalize(std::move(it)));
}

static QWidget *dashRow(TileGroup *g)
{
    auto *w = new QWidget;
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(6);
    for (int i = 0; i < int(LineDash::Count); ++i) {
        auto *b = new Tile(lineDashName(LineDash(i)), {82, 44}, [i](QPainter &p, const QRectF &r, bool) { paintDash(p, r, LineDash(i)); });
        b->setShowText(false);
        b->setBoxed(true);
        g->add(b, i);
        l->addWidget(b);
    }
    l->addStretch();
    return w;
}

// ================================================================ Stift

namespace {
class PenPreview : public QWidget {
public:
    PenPreset p;
    PenPreview() { setFixedHeight(76); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter q(this);
        q.setRenderHint(QPainter::Antialiasing);
        q.setPen(QPen(theme::dark() ? Qt::NoPen : QPen(colors().border, 1)));
        q.setBrush(Qt::white);
        q.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 16, 16);
        q.setClipRect(rect().adjusted(4, 4, -4, -4));
        if (p.kind == PenKind::Highlighter) {
            q.setPen(QColor(40, 40, 50));
            q.setFont(theme::font(18, 500));
            q.drawText(rect(), Qt::AlignCenter, lang::t("Textmarker auf Text"));
        }
        Item it;
        it.type = ItemType::Stroke;
        it.pen = p.kind;
        it.color = p.color;
        it.opacity = p.opacity;
        it.dash = p.dash;
        it.nibAngle = p.nibAngle;
        const double k = 96 / 72.0;
        it.width = p.width * k;
        const bool hl = p.kind == PenKind::Highlighter;
        for (int i = 0; i <= 80; ++i) {
            const double t = i / 80.0;
            it.pts << StrokePoint{float(28 + (width() - 56) * t), float(height() / 2.0 + (hl ? 0 : 17 * std::sin(t * 13) * (1 - t * 0.45))),
                                  float(0.15 + 0.7 * std::sin(t * 3.1))};
        }
        paintItem(q, *finalize(it));
    }
};

void paintPenKind(QPainter &p, const QRectF &r, PenKind k)
{
    Item it;
    it.type = ItemType::Stroke;
    it.pen = k;
    it.color = k == PenKind::Highlighter ? QColor("#F5C400") : colors().text;
    it.width = k == PenKind::Highlighter ? 11 : k == PenKind::Calligraphy ? 5 : k == PenKind::Brush ? 6 : k == PenKind::Ballpoint ? 1.9 : 3;
    for (int i = 0; i <= 40; ++i) {
        const double t = i / 40.0;
        it.pts << StrokePoint{float(r.left() + 4 + (r.width() - 8) * t), float(r.center().y() - 8 * std::sin(t * 6.3) * (k == PenKind::Highlighter ? 0 : 1)),
                              float(0.1 + 0.8 * std::sin(t * 3.1))};
    }
    paintOps(p, finalize(it)->ops, 1, false);
}

QString penKindShort(PenKind k)
{
    static const char *n[] = {"Kuli", "Füller", "Kalligrafie", "Pinsel", "Bleistift", "Marker"};
    return lang::t(n[int(k)], "pen");
}
} // namespace

PenPanel::PenPanel(ToolState *t, QWidget *window) : PopupPanel(window), m_t(t), m_kind(new TileGroup(this)), m_dash(new TileGroup(this))
{
    m_preview = new PenPreview;
    m_box->addWidget(m_preview);
    auto *grid = new QGridLayout;
    grid->setSpacing(6);
    for (int i = 0; i < int(PenKind::Count); ++i) {
        auto *b = new Tile(penKindShort(PenKind(i)), {113, 62}, [i](QPainter &p, const QRectF &r, bool) { paintPenKind(p, r.adjusted(16, -2, -16, 2), PenKind(i)); });
        b->setBoxed(true);
        m_kind->add(b, i);
        grid->addWidget(b, i / 3, i % 3);
    }
    m_box->addLayout(grid);
    m_color = new ColorGrid;
    m_box->addWidget(m_color);
    m_width = new ValueSlider(tr("Stärke"), 0.3, 40, " pt", 1, true);
    m_width->setObjectName("pen-width");
    m_width->setTrack(ValueSlider::Wedge);
    m_opacity = new ValueSlider(tr("Deckkraft"), 5, 100, tr(" %"), 0, false);
    m_nib = new ValueSlider(tr("Federwinkel"), 0, 180, "°", 0, false);
    m_box->addWidget(m_width);
    m_box->addWidget(m_opacity);
    m_box->addWidget(m_nib);
    m_dashRow = dashRow(m_dash);
    m_box->addWidget(m_dashRow);
    auto *foot = new QHBoxLayout;
    foot->setSpacing(8);
    auto *dup = new TextButton(tr("Als neuen Stift"), TextButton::Tonal, "plus");
    auto *del = new TextButton(tr("Entfernen"), TextButton::Tonal, "trash");
    foot->addWidget(dup, 1);
    foot->addWidget(del, 1);
    m_box->addLayout(foot);

    connect(m_kind, &TileGroup::picked, this, [this](int k) {
        apply([&](PenPreset &p) {
            const bool was = p.kind == PenKind::Highlighter, is = PenKind(k) == PenKind::Highlighter;
            p.kind = PenKind(k);
            if (is && !was) { p.width = 14; p.opacity = 0.75; p.dash = LineDash::Solid; }
            if (was && !is) { p.width = 1.5; p.opacity = 1; }
            if (p.kind == PenKind::Calligraphy && p.width < 3) p.width = 4;
        });
    });
    connect(m_dash, &TileGroup::picked, this, [this](int d) { apply([&](PenPreset &p) { p.dash = LineDash(d); }); });
    connect(m_color, &ColorGrid::picked, this, [this](const QColor &c) { apply([&](PenPreset &p) { p.color = c; }); });
    connect(m_width, &ValueSlider::changed, this, [this](double v) { apply([&](PenPreset &p) { p.width = v; }); });
    connect(m_opacity, &ValueSlider::changed, this, [this](double v) { apply([&](PenPreset &p) { p.opacity = v / 100; }); });
    connect(m_nib, &ValueSlider::changed, this, [this](double v) { apply([&](PenPreset &p) { p.nibAngle = v; }); });
    connect(dup, &QAbstractButton::clicked, this, [this] {
        m_t->addPen(m_t->pens()[m_i]);
        edit(m_t->penIndex());
    });
    connect(del, &QAbstractButton::clicked, this, [this] {
        m_t->removePen(m_i);
        hide();
    });
}

void PenPanel::edit(int i)
{
    m_i = std::clamp<int>(i, 0, m_t->pens().size() - 1);
    refresh();
}

void PenPanel::apply(const std::function<void(PenPreset &)> &f)
{
    if (m_busy || m_i >= m_t->pens().size())
        return;
    PenPreset p = m_t->pens()[m_i];
    f(p);
    m_t->updatePen(m_i, p);
    refresh();
}

void PenPanel::refresh()
{
    m_busy = true;
    const PenPreset &p = m_t->pens()[m_i];
    m_kind->select(int(p.kind));
    m_dash->select(int(p.dash));
    m_color->setColor(p.color);
    m_width->setValue(p.width);
    m_opacity->setTrack(ValueSlider::Fade, p.color);
    m_opacity->setValue(p.opacity * 100);
    m_nib->setValue(p.nibAngle);
    m_nib->setVisible(p.kind == PenKind::Calligraphy);
    m_dashRow->setVisible(p.kind == PenKind::Ballpoint || p.kind == PenKind::Highlighter);
    static_cast<PenPreview *>(m_preview)->p = p;
    m_preview->update();
    m_busy = false;
}

// ================================================================ Radierer, Auswahl

EraserPanel::EraserPanel(ToolState *t, QWidget *window) : PopupPanel(window, tr("Radierer"))
{
    auto *g = new Segments({tr("Genau"), tr("Ganze Striche")}, t->eraseWhole);
    g->setMinimumWidth(300);
    m_box->addWidget(g);
    auto *s = new ValueSlider(tr("Größe"), 6, 90, " px", 0, true);
    s->setTrack(ValueSlider::Wedge);
    s->setValue(t->eraserSize);
    m_box->addWidget(s);
    connect(g, &Segments::changed, this, [t](int i) {
        t->eraseWhole = i == 1;
        t->changed();
    });
    connect(s, &ValueSlider::changed, this, [t](double v) {
        t->eraserSize = v;
        t->changed();
    });
}

SelectPanel::SelectPanel(ToolState *t, QWidget *window) : PopupPanel(window, tr("Auswählen mit"))
{
    auto *g = new Segments({tr("Lasso"), tr("Rechteck")}, t->selectRect);
    g->setIcons({"select", "rectselect"});
    g->setMinimumWidth(320);
    m_box->addWidget(g);
    auto *l = dimLabel(tr("Umkreisen oder antippen, dann ziehen. An den Ecken vergrößern, am Griff darüber drehen."));
    l->setFixedWidth(320);
    m_box->addWidget(l);
    connect(g, &Segments::changed, this, [t](int i) {
        t->selectRect = i == 1;
        t->changed();
    });
}

// ================================================================ Formen

ShapePanel::ShapePanel(ToolState *t, QWidget *window) : PopupPanel(window, tr("Formen"))
{
    auto *g = new TileGroup(this);
    auto *grid = new QGridLayout;
    grid->setSpacing(0);
    grid->setVerticalSpacing(2);
    for (int i = 0; i < int(ShapeKind::Count); ++i) {
        auto *b = new Tile(shapeKindName(ShapeKind(i)), {44, 48}, [i](QPainter &p, const QRectF &r, bool on) {
            theme::shape(p, ShapeKind(i), r.adjusted(1, 3, -1, -3), on ? colors().accent : colors().text);
        });
        b->setShowText(false);
        g->add(b, i);
        grid->addWidget(b, i / 8, i % 8);
    }
    g->select(int(t->shape));
    m_box->addLayout(grid);
    // Linie und Füllung teilen sich ein Farbfeld, damit alles ohne Rollen Platz hat
    auto *which = new Segments({tr("Linie"), tr("Füllung")});
    m_box->addWidget(which);
    auto *line = new ColorGrid;
    line->setColor(t->shapeColor);
    m_box->addWidget(line);
    auto *fill = new ColorGrid(true);
    fill->setColor(t->shapeFill);
    m_box->addWidget(fill);
    auto *w = new ValueSlider(tr("Stärke"), 0.3, 20, " pt", 1, true);
    w->setTrack(ValueSlider::Wedge);
    w->setValue(t->shapeWidth);
    m_box->addWidget(w);
    auto *d = new TileGroup(this);
    QWidget *dashes = dashRow(d);
    d->select(int(t->shapeDash));
    m_box->addWidget(dashes);
    auto *op = new ValueSlider(tr("Deckkraft der Füllung"), 5, 100, tr(" %"), 0, false);
    op->setValue(t->shapeFill.alpha() ? t->shapeFill.alphaF() * 100 : 35);
    m_box->addWidget(op);
    const auto show = [=](int i) {
        line->setVisible(i == 0);
        w->setVisible(i == 0);
        dashes->setVisible(i == 0);
        fill->setVisible(i == 1);
        op->setVisible(i == 1);
        op->setTrack(ValueSlider::Fade, t->shapeFill.alpha() ? QColor(t->shapeFill.rgb()) : QColor());
    };
    show(0);
    connect(which, &Segments::changed, this, show);
    connect(g, &TileGroup::picked, this, [t](int i) {
        t->shape = ShapeKind(i);
        t->setTool(Tool::Shape);
        t->changed();
    });
    connect(line, &ColorGrid::picked, this, [t](const QColor &c) { t->shapeColor = c; t->changed(); });
    connect(fill, &ColorGrid::picked, this, [t, op](QColor c) {
        if (c.alpha()) {
            op->setTrack(ValueSlider::Fade, c);
            c.setAlphaF(float(op->value() / 100));
        }
        t->shapeFill = c;
        t->changed();
    });
    connect(op, &ValueSlider::changed, this, [t](double v) {
        if (t->shapeFill.alpha()) {
            t->shapeFill.setAlphaF(float(v / 100));
            t->changed();
        }
    });
    connect(w, &ValueSlider::changed, this, [t](double v) { t->shapeWidth = v; t->changed(); });
    connect(d, &TileGroup::picked, this, [t](int i) { t->shapeDash = LineDash(i); t->changed(); });
}

// ================================================================ Text und Textmarkierung

TextPanel::TextPanel(ToolState *t, QWidget *window) : PopupPanel(window, tr("Text"))
{
    static const QStringList fams = {"Sans", "Serif", "Mono"};
    auto *fam = new Segments({tr("Schlicht"), tr("Serifen"), tr("Maschine")}, std::max<int>(0, fams.indexOf(t->textFamily)));
    m_box->addWidget(fam);
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    auto *b = new TextButton(tr("Fett"), TextButton::Tonal, "bold"), *i = new TextButton(tr("Kursiv"), TextButton::Tonal, "italic");
    b->setCheckable(true);
    i->setCheckable(true);
    b->setChecked(t->textBold);
    i->setChecked(t->textItalic);
    row->addWidget(b, 1);
    row->addWidget(i, 1);
    m_box->addLayout(row);
    auto *s = new ValueSlider(tr("Schriftgröße"), 6, 96, " pt", 0, true);
    s->setValue(t->textSize);
    m_box->addWidget(s);
    auto *c = new ColorGrid;
    c->setColor(t->textColor);
    m_box->addWidget(c);
    connect(fam, &Segments::changed, this, [t](int k) { t->textFamily = fams[k]; t->changed(); });
    connect(b, &QAbstractButton::toggled, this, [t](bool on) { t->textBold = on; t->changed(); });
    connect(i, &QAbstractButton::toggled, this, [t](bool on) { t->textItalic = on; t->changed(); });
    connect(s, &ValueSlider::changed, this, [t](double v) { t->textSize = v; t->changed(); });
    connect(c, &ColorGrid::picked, this, [t](const QColor &col) { t->textColor = col; t->changed(); });
    // Beim Schreiben an der Leiste geändert: hier genauso anzeigen
    connect(t, &ToolState::stateChanged, this, [=] {
        const QSignalBlocker x(b), y(i);
        fam->setValue(std::max<int>(0, fams.indexOf(t->textFamily)));
        b->setChecked(t->textBold);
        i->setChecked(t->textItalic);
        s->setValue(t->textSize);
        c->setColor(t->textColor);
    });
}

MarkPanel::MarkPanel(ToolState *t, QWidget *window) : PopupPanel(window, tr("PDF-Text überstreichen"))
{
    auto *g = new TileGroup(this);
    auto *row = new QHBoxLayout;
    row->setSpacing(6);
    const QPair<const char *, QString> kinds[] = {{"mark", tr("Markieren")}, {"underline", tr("Unterstreichen")}, {"strike", tr("Durchstreichen")}, {"copy", tr("Kopieren")}};
    int id = 0;
    for (const auto &k : kinds) {
        auto *b = new Tile(k.first, k.second, QSize(id == 1 || id == 2 ? 106 : 82, 68));
        b->setBoxed(true);
        g->add(b, id == 3 ? 9 : id);
        row->addWidget(b);
        ++id;
    }
    g->select(t->markCopyOnly ? 9 : std::min(int(t->markKind), 2));
    m_box->addLayout(row);
    auto *c = new ColorGrid;
    c->setColor(t->markColor);
    m_box->addWidget(c, 0, Qt::AlignHCenter);
    c->setVisible(!t->markCopyOnly);
    connect(g, &TileGroup::picked, this, [t, c](int i) {
        t->markCopyOnly = i == 9;
        if (i != 9)
            t->markKind = MarkKind(i);
        c->setVisible(i != 9);
        t->changed();
    });
    connect(c, &ColorGrid::picked, this, [t](const QColor &col) { t->markColor = col; t->changed(); });
}

// ================================================================ Tabelle

namespace {
class GridPick : public QWidget {
public:
    static constexpr int C = 42, N = 8;
    int r = 3, c = 3;
    std::function<void()> moved;
    GridPick()
    {
        setFixedSize(N * C, N * C);
        setProperty("noflick", true);
    }
    void at(const QPoint &p)
    {
        c = std::clamp(p.x() / C + 1, 1, N);
        r = std::clamp(p.y() / C + 1, 1, N);
        update();
        moved();
    }
    void mouseMoveEvent(QMouseEvent *e) override { at(e->pos()); }
    void mousePressEvent(QMouseEvent *e) override { at(e->pos()); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                const bool on = x < c && y < r;
                p.setPen(on ? QPen(colors().accent, 1.6) : QPen(Qt::NoPen));
                p.setBrush(on ? colors().soft : colors().field);
                p.drawRoundedRect(QRectF(x * C + 3, y * C + 3, C - 6, C - 6), 8, 8);
            }
    }
};
} // namespace

TablePanel::TablePanel(QWidget *window) : PopupPanel(window, tr("Tabelle"))
{
    m_box->addWidget(dimLabel(tr("Größe aufziehen. Zeilen und Spalten lassen sich später ändern.")));
    auto *g = new GridPick;
    m_box->addWidget(g);
    auto *ok = new TextButton(tr("3 × 3 einfügen"), TextButton::Primary);
    m_box->addWidget(ok);
    g->moved = [=] { ok->setText(tr("%1 × %2 einfügen").arg(g->c).arg(g->r)); };
    connect(ok, &QAbstractButton::clicked, this, [=, this] {
        hide();
        emit chosen(g->r, g->c);
    });
}

// ================================================================ Papier

void paintPaper(QPainter &p, const QRectF &r, const Template &t, double spacing)
{
    // Notensysteme beginnen erst weit unten auf der Seite, deshalb dort ein größeres Blatt verkleinert zeichnen
    const double f = t.kind == Template::Music ? r.height() / 170 : 1;
    PageState s;
    s.blank = true;
    s.size = r.size() / f;
    s.tpl = t;
    s.tpl.spacing = t.kind == Template::Music ? 5 : spacing > 0 ? spacing : t.kind == Template::Millimeter ? 2.6 : 8.5;
    if (t.paper.lightness() > 100)
        s.tpl.line = f < 1 ? QColor(0x50, 0x5C, 0x70) : QColor(0x8E, 0xA0, 0xB8);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    theme::shadow(p, r, 3, 1);
    QPainterPath clip;
    clip.addRoundedRect(r, 3, 3);
    p.setClipPath(clip);
    p.fillRect(r, t.paper);
    p.translate(r.topLeft());
    p.scale(f, f);
    paintOps(p, backgroundOps(s), 1, false);
    p.restore();
    p.setPen(QPen(theme::dark() ? QColor(255, 255, 255, 40) : QColor(20, 30, 60, 45), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r, 3, 3);
}

QString templateShort(Template::Kind k)
{
    static const char *n[] = {"Blanko", "Liniert", "Mit Rand", "Kariert", "Punkte", "Isometrisch", "Millimeter", "Noten", "Cornell"};
    return lang::t(n[int(k)]);
}

static const QVector<QPair<QColor, const char *>> &papers()
{
    static const QVector<QPair<QColor, const char *>> l = {
        {QColor(Qt::white), "Weiß"}, {QColor("#FFFBEF"), "Creme"}, {QColor("#F3F5F7"), "Hellgrau"}, {QColor("#FFF9C9"), "Hellgelb"}, {QColor("#22262E"), "Dunkel"}};
    return l;
}

// Linien, die sich auf jeder Papierfarbe zeigen, ohne aufdringlich zu sein
QColor lineOn(const QColor &paper)
{
    if (paper == papers().last().first)
        return QColor("#4A5361");
    const int l = qGray(paper.rgb());
    return l > 225 ? Template().line : l < 128 ? theme::mix(paper, Qt::white, 0.3) : theme::mix(paper, QColor("#16305A"), 0.38);
}

TemplatePicker::TemplatePicker(QWidget *parent) : QWidget(parent), m_kind(new TileGroup(this)), m_paper(new TileGroup(this))
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    auto *grid = m_grid = new QGridLayout;
    grid->setSpacing(4);
    for (int i = 0; i < Template::Count; ++i) {
        auto *b = new Tile(templateShort(Template::Kind(i)), {76, 92}, [this, i](QPainter &p, const QRectF &r, bool) {
            QRectF q(0, 0, 44, 56);
            q.moveCenter(r.center() + QPointF(0, 1));
            Template t = m_t;
            t.kind = Template::Kind(i);
            paintPaper(p, q, t);
        });
        m_kind->add(b, i);
        grid->addWidget(b, i / 5, i % 5);
        m_tiles << b;
    }
    v->addLayout(grid);
    // Papierfarben als Punkte auf dem freien Platz in der zweiten Reihe
    auto *row = new QHBoxLayout;
    row->setSpacing(2);
    row->addWidget(heading(tr("Papierfarbe")), 1);
    for (int i = 0; i < papers().size(); ++i) {
        auto *b = new Tile(lang::t(papers()[i].second), {44, 44}, [i](QPainter &p, const QRectF &r, bool) {
            p.setPen(QPen(theme::mix(papers()[i].first, colors().dim, 0.45), 1.2));
            p.setBrush(papers()[i].first);
            p.drawEllipse(r.center(), 13, 13);
        });
        b->setShowText(false);
        m_paper->add(b, i);
        row->addWidget(b);
    }
    // Eigene Farbe: bunter Ring, in der Mitte die zuletzt gemischte
    m_own = QColor(QSettings().value("paper/own").toString());
    auto *own = new Tile(tr("Eigene Farbe"), {44, 44}, [this](QPainter &p, const QRectF &r, bool) {
        QConicalGradient g(r.center(), 90);
        for (int i = 0; i <= 6; ++i)
            g.setColorAt(i / 6.0, QColor::fromHsv(i * 60 % 360, 170, 245));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(r.center(), 14, 14);
        p.setBrush(m_own.isValid() ? m_own : colors().panel);
        p.drawEllipse(r.center(), 9.5, 9.5);
        if (!m_own.isValid())
            theme::icon(p, "plus", r.center(), 13, colors().text);
    });
    own->setShowText(false);
    own->setObjectName("paper-own");
    m_paper->add(own, int(papers().size()));
    row->addWidget(own);
    m_space = new ValueSlider(tr("Linienabstand"), 1, 20, " mm", 1, true);
    v->addWidget(m_space);
    v->addLayout(row);
    connect(m_kind, &TileGroup::picked, this, [this](int i) {
        m_t.kind = Template::Kind(i);
        m_t.spacing = 0;
        setTemplate(m_t);
        emit changed();
    });
    connect(m_space, &ValueSlider::changed, this, [this](double mm) {
        m_t.spacing = mm * kMm;
        emit changed();
    });
    connect(m_space, &ValueSlider::started, this, &TemplatePicker::started);
    connect(m_space, &ValueSlider::finished, this, &TemplatePicker::finished);
    connect(m_paper, &TileGroup::picked, this, [this](int i) {
        if (i >= papers().size())
            return mixPaper();
        m_t.paper = papers()[i].first;
        m_t.line = lineOn(m_t.paper);
        update();
        emit changed();
    });
    setTemplate({});
}

void TemplatePicker::setTemplate(const Template &t)
{
    m_t = t;
    m_kind->select(int(t.kind));
    m_space->setValue(t.effectiveSpacing() / kMm);
    m_space->setEnabled(t.kind != Template::Blank);
    int paper = 0;
    while (paper < papers().size() && papers()[paper].first.rgb() != t.paper.rgb())
        ++paper;
    if (paper == papers().size())
        m_own = t.paper;
    m_paper->select(paper);
    update();
}

void TemplatePicker::setEndless(bool on)
{
    int at = 0;
    for (int i = 0; i < m_tiles.size(); ++i) {
        const bool fits = !on || i == Template::Blank || i == Template::Lined || i == Template::Grid || i == Template::Dots;
        m_grid->removeWidget(m_tiles[i]);
        m_tiles[i]->setVisible(fits);
        if (fits) {
            m_grid->addWidget(m_tiles[i], at / 5, at % 5);
            ++at;
        }
    }
}

void TemplatePicker::mixPaper()
{
    setTemplate(m_t); // bis zum Übernehmen gilt noch das alte Papier
    pickColor(this, m_own.isValid() ? m_own : QColor("#DDEFD9"), [self = QPointer<TemplatePicker>(this)](const QColor &c) {
        if (!self)
            return;
        QSettings().setValue("paper/own", c.name());
        self->m_own = c;
        self->m_t.paper = c;
        self->m_t.line = lineOn(c);
        self->setTemplate(self->m_t);
        emit self->changed();
    });
}

PaperPanel::PaperPanel(QWidget *window) : PopupPanel(window, tr("Papier ändern")), m_tpl(new TemplatePicker)
{
    m_box->addWidget(m_tpl);
    m_all = new TextButton(tr("Für alle Seiten übernehmen"), TextButton::Tonal, "pages");
    m_all->setObjectName("paper-all");
    m_box->addWidget(m_all);
    connect(m_tpl, &TemplatePicker::changed, this, [this] { emit changed(m_tpl->value(), false); });
    connect(m_tpl, &TemplatePicker::started, this, &PaperPanel::started);
    connect(m_tpl, &TemplatePicker::finished, this, &PaperPanel::finished);
    connect(m_all, &QAbstractButton::clicked, this, [this] {
        emit changed(m_tpl->value(), true);
        hide();
    });
}

void PaperPanel::prepare(const Template &t, bool more, bool endless)
{
    m_tpl->setEndless(endless);
    m_tpl->setTemplate(t);
    m_all->setVisible(more);
}

PagePanel::PagePanel(ToolState *t, QWidget *window) : PopupPanel(window, tr("Neue Seite")), m_t(t)
{
    m_tpl = new TemplatePicker;
    m_tpl->setTemplate(t->newPage.tpl);
    m_box->addWidget(m_tpl);
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    m_size = new TextButton(QString(), TextButton::Tonal, "pages");
    row->addWidget(m_size, 1);
    m_orient = new Segments({tr("Hoch"), tr("Quer")}, t->newPage.landscape);
    m_orient->setFixedWidth(150);
    row->addWidget(m_orient);
    m_box->addLayout(row);
    m_custom = new QWidget;
    auto *cl = new QHBoxLayout(m_custom);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->setSpacing(8);
    m_cw = new Stepper({}, 20, 3000, qRound(t->newPage.customMm.width()), " mm", 5);
    m_cw->setObjectName("page-width");
    m_ch = new Stepper({}, 20, 3000, qRound(t->newPage.customMm.height()), " mm", 5);
    m_ch->setObjectName("page-height");
    cl->addWidget(m_cw);
    cl->addWidget(m_ch);
    m_box->addWidget(m_custom);
    m_count = new Stepper(tr("Anzahl"), 1, 100, 1);
    m_count->setValue(1);
    m_box->addWidget(m_count);

    const auto emitAdd = [this](int where) {
        PageState p;
        p.blank = true;
        p.tpl = m_tpl->value();
        p.size = m_t->newPage.paper == -2 && !m_cur.isEmpty() ? m_cur : m_t->newPage.paper == -2 ? QSizeF(210, 297) * kMm : m_t->newPage.sizePt();
        hide();
        emit add(p, m_count->value(), where);
    };
    m_places = new QWidget;
    auto *btns = new QHBoxLayout(m_places);
    btns->setContentsMargins(0, 0, 0, 0);
    btns->setSpacing(8);
    const QPair<QString, int> places[] = {{tr("Davor"), Before}, {tr("Danach"), After}, {tr("Am Ende"), End}};
    for (const auto &pl : places) {
        auto *b = new TextButton(pl.first, pl.second == After ? TextButton::Primary : TextButton::Tonal);
        connect(b, &QAbstractButton::clicked, this, [=] { emitAdd(pl.second); });
        btns->addWidget(b, 1);
    }
    m_box->addWidget(m_places);
    m_create = new TextButton(tr("Notiz anlegen"), TextButton::Primary);
    m_create->setObjectName("page-create");
    connect(m_create, &QAbstractButton::clicked, this, [=] { emitAdd(End); });
    m_box->addWidget(m_create);

    const auto sync = [this] {
        m_t->newPage.tpl = m_tpl->value();
        m_t->newPage.landscape = m_orient->value() == 1;
        m_t->newPage.customMm = QSizeF(m_cw->value(), m_ch->value());
        m_t->changed();
    };
    connect(m_tpl, &TemplatePicker::changed, this, sync);
    connect(m_orient, &Segments::changed, this, sync);
    connect(m_cw, &Stepper::changed, this, sync);
    connect(m_ch, &Stepper::changed, this, sync);
    connect(m_size, &QAbstractButton::clicked, this, [this] {
        // Die Größen erscheinen anstelle dieses Felds, danach geht es hier weiter
        const QRect at = geometry();
        QWidget *root = parentWidget();
        QVector<MenuItem> l;
        const auto item = [&](const QString &name, int id) {
            MenuItem m{"pages", name, [this, id, at] {
                           m_t->newPage.paper = id;
                           m_t->changed();
                           sizeChanged();
                           popupAt(QPoint(at.center().x(), at.top() - 10));
                       }};
            m.checked = m_t->newPage.paper == id;
            l << m;
        };
        if (!m_cur.isEmpty())
            item(tr("Wie diese Seite"), -2);
        for (int i = 0; i < paperSizes().size(); ++i)
            item(QString::fromUtf8(paperSizes()[i].name), i);
        item(tr("Eigene Größe"), -1);
        hide();
        Menu::openAt(root, QPoint(at.center().x(), at.top() - 10), l, tr("Seitengröße"), 3);
    });
    sizeChanged();
    prepare(false);
}

void PagePanel::sizeChanged()
{
    const int s = m_t->newPage.paper;
    m_size->setText(s == -2 ? tr("Wie diese Seite") : s == -1 ? tr("Eigene Größe") : QString::fromUtf8(paperSizes()[s].name));
    m_custom->setVisible(s == -1);
    m_orient->setVisible(s >= 0);
}

void PagePanel::prepare(bool fresh, const QSizeF &cur)
{
    m_cur = cur;
    setTitle(fresh ? tr("Neue Notiz") : tr("Neue Seite"));
    m_places->setVisible(!fresh);
    m_create->setVisible(fresh);
    m_count->setValue(1);
}

ExtendPanel::ExtendPanel(QWidget *window) : PopupPanel(window, tr("Notizplatz neben der Seite"))
{
    QSettings s;
    auto *side = new Segments({tr("Rechts"), tr("Links"), tr("Unten"), tr("Oben")}, s.value("extend/side", 0).toInt() & 3);
    m_box->addWidget(side);
    m_size = new ValueSlider({}, 20, 200, tr(" %"), 0, false);
    m_size->setObjectName("extend-size");
    m_size->setTyped(1, 400);
    m_size->setValue(s.value("extend/size", 100).toDouble());
    m_box->addWidget(m_size);
    const auto name = [this](int side) { m_size->setLabel(side < 2 ? tr("Breite (100 % = so breit wie die Seite)") : tr("Höhe (100 % = so hoch wie die Seite)")); };
    name(side->value());
    connect(side, &Segments::changed, this, name);
    auto *pull = new TextButton(tr("Selbst ziehen"), TextButton::Tonal, "move");
    pull->setObjectName("extend-pull");
    m_box->addWidget(pull);
    auto *tpl = new TemplatePicker;
    tpl->setTemplate(Template::fromJson(s.value("extend/template", Template{Template::Grid}.toJson()).toByteArray()));
    m_box->addWidget(tpl);
    auto *scope = new Segments({tr("Diese Seite"), tr("Ab hier"), tr("Alle Seiten")}, s.value("extend/scope", 2).toInt() % 3);
    m_box->addWidget(scope);
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    auto *rem = new TextButton(tr("Entfernen")), *ok = new TextButton(tr("Platz schaffen"), TextButton::Primary);
    row->addWidget(rem, 1);
    row->addWidget(ok, 2);
    m_box->addLayout(row);
    const auto keep = [=, this] {
        QSettings q;
        q.setValue("extend/side", side->value());
        q.setValue("extend/size", m_size->value());
        q.setValue("extend/template", tpl->value().toJson());
        q.setValue("extend/scope", scope->value());
        hide();
    };
    connect(ok, &QAbstractButton::clicked, this, [=, this] {
        keep();
        emit apply(side->value(), m_size->value() / 100, tpl->value(), scope->value());
    });
    connect(pull, &QAbstractButton::clicked, this, [=, this] {
        keep();
        emit stretch(side->value(), tpl->value(), scope->value());
    });
    connect(rem, &QAbstractButton::clicked, this, [=, this] {
        hide();
        emit removeAll(scope->value());
    });
}

void ExtendPanel::setSize(double percent)
{
    m_size->setValue(percent);
    QSettings().setValue("extend/size", m_size->value());
}
