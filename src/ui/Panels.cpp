#include "Panels.h"

#include "Theme.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

// ================================================================ PopupPanel

static QPointer<PopupPanel> g_open;

PopupPanel::PopupPanel(QWidget *window) : QFrame(window), m_box(new QVBoxLayout(this))
{
    setObjectName("panel");
    setAttribute(Qt::WA_StyledBackground);
    m_box->setContentsMargins(16, 14, 16, 16);
    m_box->setSpacing(10);
    hide();
}

PopupPanel *PopupPanel::current() { return g_open; }

void PopupPanel::closeCurrent()
{
    if (g_open)
        g_open->hide();
}

void PopupPanel::popup(QWidget *anchor)
{
    if (isVisible() && m_anchor == anchor) {
        hide();
        return;
    }
    m_anchor = anchor;
    const QPoint a = anchor->mapTo(parentWidget(), QPoint(0, 0));
    adjustSize();
    int y = a.y() + anchor->height() + 6;
    if (y + height() > parentWidget()->height() - 6 && a.y() - height() - 6 > 0)
        y = a.y() - height() - 6;
    open(QPoint(a.x() + anchor->width() / 2 - width() / 2, y));
}

void PopupPanel::popupAt(const QPoint &p)
{
    m_anchor = nullptr;
    adjustSize();
    open(p);
}

void PopupPanel::open(QPoint p)
{
    if (g_open && g_open != this)
        g_open->hide();
    g_open = this;
    const QSize w = parentWidget()->size();
    p.setX(std::clamp(p.x(), 6, std::max(6, w.width() - width() - 6)));
    p.setY(std::clamp(p.y(), 6, std::max(6, w.height() - height() - 6)));
    move(p);
    raise();
    show();
    qApp->installEventFilter(this);
}

void PopupPanel::hideEvent(QHideEvent *)
{
    qApp->removeEventFilter(this);
    if (g_open == this)
        g_open = nullptr;
}

bool PopupPanel::eventFilter(QObject *o, QEvent *e)
{
    const bool press = e->type() == QEvent::MouseButtonPress || e->type() == QEvent::TabletPress || e->type() == QEvent::TouchBegin;
    if (press && o->isWidgetType()) {
        auto *w = static_cast<QWidget *>(o);
        const bool inside = w == this || isAncestorOf(w);
        const bool popupWin = w->window() != window(); // Aufklapplisten, Farbdialog
        const bool onAnchor = m_anchor && (w == m_anchor || m_anchor->isAncestorOf(w));
        if (!inside && !popupWin && !onAnchor)
            hide();
    } else if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(e)->key() == Qt::Key_Escape) {
        hide();
        return true;
    }
    return false;
}

// ================================================================ Bausteine

static QLabel *heading(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("heading");
    return l;
}

static QToolButton *choice(const QIcon &i, const QString &tip, const QSize &size = {40, 38}, int icon = 26)
{
    auto *b = new QToolButton;
    b->setCheckable(true);
    b->setIcon(i);
    b->setIconSize(QSize(icon, icon));
    b->setFixedSize(size);
    b->setToolTip(tip);
    return b;
}

static QIcon dashIcon(LineDash d)
{
    QPixmap pm(120, 60);
    pm.fill(Qt::transparent);
    Item it;
    it.type = ItemType::Shape;
    it.shape = ShapeKind::Line;
    it.dash = d;
    it.width = 2.2;
    it.color = theme::colors().text;
    it.pts = {{3, 10, 0.5f}, {37, 10, 0.5f}};
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(3, 3);
    paintItem(p, *finalize(it));
    p.end();
    pm.setDevicePixelRatio(3);
    return QIcon(pm);
}

static QWidget *dashRow(QButtonGroup *g)
{
    auto *w = new QWidget;
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < int(LineDash::Count); ++i) {
        auto *b = choice(dashIcon(LineDash(i)), lineDashName(LineDash(i)), {58, 34}, 40);
        g->addButton(b, i);
        l->addWidget(b);
    }
    l->addStretch();
    return w;
}

static QWidget *segmented(QButtonGroup *g, const QStringList &names)
{
    auto *w = new QWidget;
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(6);
    for (int i = 0; i < names.size(); ++i) {
        auto *b = new QPushButton(names[i]);
        b->setCheckable(true);
        b->setAutoDefault(false);
        g->addButton(b, i);
        l->addWidget(b, 1);
    }
    return w;
}

// ================================================================ ColorGrid

constexpr int kCell = 34, kCols = 9;

ColorGrid::ColorGrid(bool allowNone, QWidget *parent) : QWidget(parent), m_none(allowNone)
{
    setFixedSize(sizeHint());
    setCursor(Qt::PointingHandCursor);
}

static QVector<QColor> recentColors()
{
    QVector<QColor> r;
    for (const QString &s : QSettings().value("recentColors").toStringList())
        if (QColor c(s); c.isValid())
            r << c;
    return r;
}

QVector<QColor> ColorGrid::all() const
{
    static const QVector<QColor> base = {
        "#141418", "#5B6470", "#A9B1BC", "#D0222B", "#F0592A", "#F5A300", "#FFE23D", "#1B874B", "#7DE88A",
        "#FFFFFF", "#123C9C", "#2F7CF6", "#5CC8F2", "#0E8F8F", "#3A1D6E", "#8E44C9", "#E0529C", "#7A4A24",
    };
    // Dritte Reihe: zuletzt gemischte Farben, davor aufgefüllt mit Pastelltönen
    static const QVector<QColor> soft = {"#F6A6A6", "#FFCB99", "#FFF1A1", "#B9E8C0", "#B5E1F5", "#C3CFFA", "#DEC7F5", "#D9CBB8"};
    return base + (recentColors() + soft).mid(0, kCols - 1 - m_none);
}

QSize ColorGrid::sizeHint() const { return {kCols * kCell, 3 * kCell}; }
QRect ColorGrid::cell(int i) const { return {(i % kCols) * kCell, (i / kCols) * kCell, kCell, kCell}; }

void ColorGrid::setColor(const QColor &c)
{
    m_cur = c;
    update();
}

void ColorGrid::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto v = all();
    auto ring = [&](const QRect &r) {
        p.setPen(QPen(theme::colors().accent, 2.4));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(r).adjusted(3, 3, -3, -3));
    };
    for (int i = 0; i < v.size(); ++i) {
        const QRect r = cell(i);
        p.setPen(QPen(QColor(0, 0, 0, v[i].lightness() > 230 ? 60 : 25), 1));
        p.setBrush(v[i]);
        p.drawEllipse(QRectF(r).adjusted(7, 7, -7, -7));
        if (m_cur.alpha() > 0 && v[i].rgb() == m_cur.rgb())
            ring(r);
    }
    // Letzte Felder: "keine" und freie Wahl
    const QRect plus = cell(3 * kCols - 1);
    p.setPen(QPen(theme::colors().dim, 1.6));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(plus).adjusted(7, 7, -7, -7));
    p.drawLine(plus.center() + QPoint(-4, 1), plus.center() + QPoint(6, 1));
    p.drawLine(plus.center() + QPoint(1, -4), plus.center() + QPoint(1, 6));
    if (m_none) {
        const QRect n = cell(3 * kCols - 2);
        p.drawEllipse(QRectF(n).adjusted(7, 7, -7, -7));
        p.setPen(QPen(QColor("#D0222B"), 2));
        p.drawLine(n.topRight() + QPoint(-10, 10), n.bottomLeft() + QPoint(10, -10));
        if (m_cur.alpha() == 0)
            ring(n);
    }
}

void ColorGrid::mousePressEvent(QMouseEvent *e)
{
    const int i = (e->pos().y() / kCell) * kCols + e->pos().x() / kCell;
    const auto v = all();
    QColor c;
    if (i == 3 * kCols - 1) {
        c = QColorDialog::getColor(m_cur.alpha() ? m_cur : QColor(Qt::black), window(), tr("Farbe wählen"));
        if (!c.isValid())
            return;
        QStringList r = QSettings().value("recentColors").toStringList();
        r.removeAll(c.name());
        r.prepend(c.name());
        QSettings().setValue("recentColors", QStringList(r.mid(0, 8)));
    } else if (m_none && i == 3 * kCols - 2) {
        c = QColor(0, 0, 0, 0);
    } else if (i >= 0 && i < v.size()) {
        c = v[i];
    } else {
        return;
    }
    setColor(c);
    emit picked(c);
}

// ================================================================ ValueSlider

ValueSlider::ValueSlider(const QString &label, double min, double max, const QString &suffix, int dec, bool exp, QWidget *parent)
    : QWidget(parent), m_min(min), m_max(max), m_suffix(suffix), m_dec(dec), m_exp(exp), m_slider(new QSlider(Qt::Horizontal)), m_num(new QLabel)
{
    auto *g = new QGridLayout(this);
    g->setContentsMargins(0, 0, 0, 0);
    g->setVerticalSpacing(0);
    g->addWidget(heading(label), 0, 0);
    m_num->setAlignment(Qt::AlignRight);
    g->addWidget(m_num, 0, 1);
    m_slider->setRange(0, 1000);
    m_slider->setMinimumWidth(240);
    g->addWidget(m_slider, 1, 0, 1, 2);
    connect(m_slider, &QSlider::sliderPressed, this, &ValueSlider::started);
    connect(m_slider, &QSlider::sliderReleased, this, &ValueSlider::finished);
    connect(m_slider, &QSlider::valueChanged, this, [this](int s) {
        const double t = s / 1000.0;
        double v = m_exp ? m_min * std::pow(m_max / m_min, t) : m_min + (m_max - m_min) * t;
        const double r = std::pow(10, m_dec);
        v = std::round(v * r) / r;
        m_num->setText(QLocale().toString(v, 'f', m_dec) + m_suffix);
        if (std::abs(v - m_v) < 1e-9)
            return;
        m_v = v;
        emit changed(v);
    });
}

void ValueSlider::setValue(double v)
{
    m_v = std::clamp(v, m_min, m_max);
    const double t = m_exp ? std::log(m_v / m_min) / std::log(m_max / m_min) : (m_v - m_min) / (m_max - m_min);
    const QSignalBlocker b(m_slider);
    m_slider->setValue(qRound(t * 1000));
    m_num->setText(QLocale().toString(m_v, 'f', m_dec) + m_suffix);
}

// ================================================================ Stift

namespace {
class PenPreview : public QWidget {
public:
    PenPreset p;
    PenPreview() { setFixedHeight(56); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter q(this);
        q.setRenderHint(QPainter::Antialiasing);
        q.setPen(Qt::NoPen);
        q.setBrush(Qt::white);
        q.drawRoundedRect(rect(), 8, 8);
        q.setClipRect(rect().adjusted(2, 2, -2, -2));
        if (p.kind == PenKind::Highlighter) {
            q.setPen(QColor(40, 40, 50));
            QFont f = font();
            f.setPixelSize(17);
            q.setFont(f);
            q.drawText(rect(), Qt::AlignCenter, QStringLiteral("Textmarker auf Text"));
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
        for (int i = 0; i <= 60; ++i) {
            const double t = i / 60.0;
            it.pts << StrokePoint{float(22 + (width() - 44) * t), float(height() / 2.0 + (hl ? 0 : 13 * std::sin(t * 11) * (1 - t * 0.4))),
                                  float(0.15 + 0.7 * std::sin(t * 3.1))};
        }
        paintItem(q, *finalize(it));
    }
};

QIcon penKindIcon(PenKind k)
{
    QPixmap pm(120, 90);
    pm.fill(Qt::transparent);
    Item it;
    it.type = ItemType::Stroke;
    it.pen = k;
    it.color = k == PenKind::Highlighter ? QColor("#F5C400") : theme::colors().text;
    it.width = k == PenKind::Highlighter ? 9 : k == PenKind::Calligraphy ? 5 : k == PenKind::Brush ? 5 : k == PenKind::Ballpoint ? 1.8 : 3;
    for (int i = 0; i <= 40; ++i) {
        const double t = i / 40.0;
        it.pts << StrokePoint{float(4 + 32 * t), float(15 - 8 * std::sin(t * 6.3) * (k == PenKind::Highlighter ? 0 : 1)), float(0.1 + 0.8 * std::sin(t * 3.1))};
    }
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(3, 3);
    paintOps(p, finalize(it)->ops, 1, false);
    p.end();
    pm.setDevicePixelRatio(3);
    return QIcon(pm);
}
} // namespace

PenPanel::PenPanel(ToolState *t, QWidget *window) : PopupPanel(window), m_t(t), m_kind(new QButtonGroup(this)), m_dash(new QButtonGroup(this))
{
    m_preview = new PenPreview;
    m_box->addWidget(m_preview);
    auto *row = new QHBoxLayout;
    row->setSpacing(4);
    for (int i = 0; i < int(PenKind::Count); ++i) {
        auto *b = choice(penKindIcon(PenKind(i)), penKindName(PenKind(i)), {50, 42}, 40);
        m_kind->addButton(b, i);
        row->addWidget(b);
    }
    m_box->addLayout(row);
    m_color = new ColorGrid;
    m_box->addWidget(m_color);
    m_width = new ValueSlider(tr("Stärke"), 0.3, 40, " pt", 1, true);
    m_opacity = new ValueSlider(tr("Deckkraft"), 5, 100, " %", 0, false);
    m_nib = new ValueSlider(tr("Federwinkel"), 0, 180, "°", 0, false);
    m_box->addWidget(m_width);
    m_box->addWidget(m_opacity);
    m_box->addWidget(m_nib);
    m_dashRow = dashRow(m_dash);
    m_box->addWidget(m_dashRow);
    auto *foot = new QHBoxLayout;
    auto *dup = new QPushButton(tr("Als neuen Stift"));
    auto *del = new QPushButton(tr("Entfernen"));
    foot->addWidget(dup, 1);
    foot->addWidget(del, 1);
    m_box->addLayout(foot);

    connect(m_kind, &QButtonGroup::idClicked, this, [this](int k) {
        apply([&](PenPreset &p) {
            const bool was = p.kind == PenKind::Highlighter, is = PenKind(k) == PenKind::Highlighter;
            p.kind = PenKind(k);
            if (is && !was) { p.width = 14; p.opacity = 0.75; p.dash = LineDash::Solid; }
            if (was && !is) { p.width = 1.5; p.opacity = 1; }
            if (p.kind == PenKind::Calligraphy && p.width < 3) p.width = 4;
        });
    });
    connect(m_dash, &QButtonGroup::idClicked, this, [this](int d) { apply([&](PenPreset &p) { p.dash = LineDash(d); }); });
    connect(m_color, &ColorGrid::picked, this, [this](const QColor &c) { apply([&](PenPreset &p) { p.color = c; }); });
    connect(m_width, &ValueSlider::changed, this, [this](double v) { apply([&](PenPreset &p) { p.width = v; }); });
    connect(m_opacity, &ValueSlider::changed, this, [this](double v) { apply([&](PenPreset &p) { p.opacity = v / 100; }); });
    connect(m_nib, &ValueSlider::changed, this, [this](double v) { apply([&](PenPreset &p) { p.nibAngle = v; }); });
    connect(dup, &QPushButton::clicked, this, [this] {
        m_t->addPen(m_t->pens()[m_i]);
        edit(m_t->penIndex());
    });
    connect(del, &QPushButton::clicked, this, [this] {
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
    m_kind->button(int(p.kind))->setChecked(true);
    m_dash->button(int(p.dash))->setChecked(true);
    m_color->setColor(p.color);
    m_width->setValue(p.width);
    m_opacity->setValue(p.opacity * 100);
    m_nib->setValue(p.nibAngle);
    m_nib->setVisible(p.kind == PenKind::Calligraphy);
    m_dashRow->setVisible(p.kind == PenKind::Ballpoint || p.kind == PenKind::Highlighter);
    static_cast<PenPreview *>(m_preview)->p = p;
    m_preview->update();
    adjustSize();
    m_busy = false;
}

// ================================================================ Radierer, Auswahl

EraserPanel::EraserPanel(ToolState *t, QWidget *window) : PopupPanel(window)
{
    auto *g = new QButtonGroup(this);
    m_box->addWidget(heading(tr("Radierer")));
    m_box->addWidget(segmented(g, {tr("Genau"), tr("Ganze Striche")}));
    g->button(t->eraseWhole)->setChecked(true);
    auto *s = new ValueSlider(tr("Größe"), 6, 90, " px", 0, true);
    s->setValue(t->eraserSize);
    m_box->addWidget(s);
    connect(g, &QButtonGroup::idClicked, this, [t](int i) {
        t->eraseWhole = i == 1;
        t->changed();
    });
    connect(s, &ValueSlider::changed, this, [t](double v) {
        t->eraserSize = v;
        t->changed();
    });
}

SelectPanel::SelectPanel(ToolState *t, QWidget *window) : PopupPanel(window)
{
    auto *g = new QButtonGroup(this);
    m_box->addWidget(heading(tr("Auswählen mit")));
    m_box->addWidget(segmented(g, {tr("Lasso"), tr("Rechteck")}));
    g->button(t->selectRect)->setChecked(true);
    auto *l = new QLabel(tr("Umkreisen oder antippen, dann ziehen,\nan den Ecken vergrößern oder oben drehen."));
    l->setObjectName("dim");
    m_box->addWidget(l);
    connect(g, &QButtonGroup::idClicked, this, [t](int i) {
        t->selectRect = i == 1;
        t->changed();
    });
}

// ================================================================ Formen

ShapePanel::ShapePanel(ToolState *t, QWidget *window) : PopupPanel(window)
{
    auto *g = new QButtonGroup(this);
    auto *grid = new QGridLayout;
    grid->setSpacing(2);
    for (int i = 0; i < int(ShapeKind::Count); ++i) {
        auto *b = choice(theme::shapeIcon(ShapeKind(i)), shapeKindName(ShapeKind(i)), {40, 38}, 28);
        g->addButton(b, i);
        grid->addWidget(b, i / 8, i % 8);
    }
    g->button(int(t->shape))->setChecked(true);
    m_box->addLayout(grid);
    m_box->addWidget(heading(tr("Linie")));
    auto *line = new ColorGrid;
    line->setColor(t->shapeColor);
    m_box->addWidget(line);
    m_box->addWidget(heading(tr("Füllung")));
    auto *fill = new ColorGrid(true);
    fill->setColor(t->shapeFill);
    m_box->addWidget(fill);
    auto *op = new ValueSlider(tr("Deckkraft der Füllung"), 5, 100, " %", 0, false);
    op->setValue(t->shapeFill.alpha() ? t->shapeFill.alphaF() * 100 : 35);
    m_box->addWidget(op);
    auto *w = new ValueSlider(tr("Stärke"), 0.3, 20, " pt", 1, true);
    w->setValue(t->shapeWidth);
    m_box->addWidget(w);
    auto *d = new QButtonGroup(this);
    m_box->addWidget(dashRow(d));
    d->button(int(t->shapeDash))->setChecked(true);
    connect(g, &QButtonGroup::idClicked, this, [t](int i) {
        t->shape = ShapeKind(i);
        t->setTool(Tool::Shape);
        t->changed();
    });
    connect(line, &ColorGrid::picked, this, [t](const QColor &c) { t->shapeColor = c; t->changed(); });
    connect(fill, &ColorGrid::picked, this, [t, op](QColor c) {
        if (c.alpha())
            c.setAlphaF(float(op->value() / 100));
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
    connect(d, &QButtonGroup::idClicked, this, [t](int i) { t->shapeDash = LineDash(i); t->changed(); });
}

// ================================================================ Text und Textmarkierung

TextPanel::TextPanel(ToolState *t, QWidget *window) : PopupPanel(window)
{
    auto *row = new QHBoxLayout;
    auto *fam = new QComboBox;
    fam->addItem(tr("Ohne Serifen"), "Sans");
    fam->addItem(tr("Mit Serifen"), "Serif");
    fam->addItem(tr("Schreibmaschine"), "Mono");
    fam->setCurrentIndex(std::max(0, fam->findData(t->textFamily)));
    auto *b = choice(theme::icon("bold"), tr("Fett"), {38, 38}, 20), *i = choice(theme::icon("italic"), tr("Kursiv"), {38, 38}, 20);
    b->setChecked(t->textBold);
    i->setChecked(t->textItalic);
    row->addWidget(fam, 1);
    row->addWidget(b);
    row->addWidget(i);
    m_box->addLayout(row);
    auto *s = new ValueSlider(tr("Schriftgröße"), 6, 96, " pt", 0, true);
    s->setValue(t->textSize);
    m_box->addWidget(s);
    auto *c = new ColorGrid;
    c->setColor(t->textColor);
    m_box->addWidget(c);
    connect(fam, &QComboBox::currentIndexChanged, this, [=] { t->textFamily = fam->currentData().toString(); t->changed(); });
    connect(b, &QToolButton::toggled, this, [t](bool on) { t->textBold = on; t->changed(); });
    connect(i, &QToolButton::toggled, this, [t](bool on) { t->textItalic = on; t->changed(); });
    connect(s, &ValueSlider::changed, this, [t](double v) { t->textSize = v; t->changed(); });
    connect(c, &ColorGrid::picked, this, [t](const QColor &col) { t->textColor = col; t->changed(); });
}

MarkPanel::MarkPanel(ToolState *t, QWidget *window) : PopupPanel(window)
{
    m_box->addWidget(heading(tr("PDF-Text beim Überstreichen")));
    auto *g = new QButtonGroup(this);
    m_box->addWidget(segmented(g, {tr("Markieren"), tr("Unterstr."), tr("Durchstr.")}));
    auto *copy = new QPushButton(tr("Nur kopieren"));
    copy->setCheckable(true);
    copy->setAutoDefault(false);
    g->addButton(copy, 9);
    m_box->addWidget(copy);
    g->button(t->markCopyOnly ? 9 : std::min(int(t->markKind), 2))->setChecked(true);
    auto *c = new ColorGrid;
    c->setColor(t->markColor);
    m_box->addWidget(c);
    connect(g, &QButtonGroup::idClicked, this, [t](int i) {
        t->markCopyOnly = i == 9;
        if (i != 9)
            t->markKind = MarkKind(i);
        t->changed();
    });
    connect(c, &ColorGrid::picked, this, [t](const QColor &col) { t->markColor = col; t->changed(); });
}

// ================================================================ Tabelle

namespace {
class GridPick : public QWidget {
public:
    static constexpr int C = 30, N = 8;
    int r = 3, c = 3;
    std::function<void(int, int)> done;
    std::function<void()> moved;
    GridPick()
    {
        setFixedSize(N * C, N * C);
        setMouseTracking(true);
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
    void mouseReleaseEvent(QMouseEvent *) override { done(r, c); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                const bool on = x < c && y < r;
                p.setPen(on ? theme::colors().accent : theme::colors().dim);
                p.setBrush(on ? theme::colors().checked : Qt::transparent);
                p.drawRect(x * C + 2, y * C + 2, C - 5, C - 5);
            }
    }
};
} // namespace

TablePanel::TablePanel(QWidget *window) : PopupPanel(window)
{
    auto *l = heading(tr("Tabelle 3 × 3"));
    m_box->addWidget(l);
    auto *g = new GridPick;
    m_box->addWidget(g);
    g->moved = [=] { l->setText(tr("Tabelle %1 × %2").arg(g->c).arg(g->r)); };
    g->done = [this](int r, int c) {
        hide();
        emit chosen(r, c);
    };
    auto *hint = new QLabel(tr("Zeilen und Spalten lassen sich später ändern."));
    hint->setObjectName("dim");
    m_box->addWidget(hint);
}

// ================================================================ Papier

static QIcon templateIcon(Template::Kind k)
{
    QPixmap pm(132, 168);
    pm.fill(Qt::white);
    PageState s;
    s.blank = true;
    s.size = QSizeF(110, 140);
    s.tpl.kind = k;
    s.tpl.spacing = k == Template::Music ? 4 : k == Template::Millimeter ? 3 : 11;
    s.tpl.line = QColor(0x7F, 0x93, 0xAE);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(1.2, 1.2);
    paintOps(p, backgroundOps(s), 1, false);
    p.resetTransform();
    p.setPen(QPen(QColor(0xB8, 0xC0, 0xCA), 3));
    p.setBrush(Qt::NoBrush);
    p.drawRect(pm.rect().adjusted(1, 1, -2, -2));
    p.end();
    pm.setDevicePixelRatio(3);
    return QIcon(pm);
}

TemplatePicker::TemplatePicker(QWidget *parent) : QWidget(parent), m_kind(new QButtonGroup(this))
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto *grid = new QGridLayout;
    grid->setSpacing(2);
    for (int i = 0; i < Template::Count; ++i) {
        auto *b = choice(templateIcon(Template::Kind(i)), Template::name(Template::Kind(i)), {64, 82}, 56);
        b->setText(QStringList{tr("Blanko"), tr("Liniert"), tr("Mit Rand"), tr("Kariert"), tr("Punkte"), tr("Isometr."), tr("Millim."), tr("Noten"), tr("Cornell")}[i]);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        QFont f = b->font();
        f.setPixelSize(11);
        b->setFont(f);
        m_kind->addButton(b, i);
        grid->addWidget(b, i / 5, i % 5);
    }
    v->addLayout(grid);
    m_space = new ValueSlider(tr("Abstand"), 1, 20, " mm", 1, true);
    v->addWidget(m_space);
    auto *row = new QHBoxLayout;
    row->addWidget(heading(tr("Papier")));
    m_paper = new QComboBox;
    m_paper->addItem(tr("Weiß"), QColor(Qt::white));
    m_paper->addItem(tr("Creme"), QColor("#FFFBEF"));
    m_paper->addItem(tr("Hellgrau"), QColor("#F3F5F7"));
    m_paper->addItem(tr("Hellgelb"), QColor("#FFF9C9"));
    m_paper->addItem(tr("Dunkel"), QColor("#22262E"));
    row->addWidget(m_paper, 1);
    v->addLayout(row);
    connect(m_kind, &QButtonGroup::idClicked, this, [this](int i) {
        m_t.kind = Template::Kind(i);
        m_t.spacing = 0;
        setTemplate(m_t);
        emit changed();
    });
    connect(m_space, &ValueSlider::changed, this, [this](double mm) {
        m_t.spacing = mm * kMm;
        emit changed();
    });
    connect(m_paper, &QComboBox::activated, this, [this] {
        m_t.paper = m_paper->currentData().value<QColor>();
        m_t.line = m_t.paper.lightness() < 100 ? QColor("#4A5361") : Template().line;
        emit changed();
    });
    setTemplate({});
}

void TemplatePicker::setTemplate(const Template &t)
{
    m_t = t;
    m_kind->button(int(t.kind))->setChecked(true);
    m_space->setValue(t.effectiveSpacing() / kMm);
    m_space->setEnabled(t.kind != Template::Blank);
    for (int i = 0; i < m_paper->count(); ++i)
        if (m_paper->itemData(i).value<QColor>().rgb() == t.paper.rgb())
            m_paper->setCurrentIndex(i);
}

PagePanel::PagePanel(ToolState *t, QWidget *window) : PopupPanel(window), m_t(t)
{
    m_box->addWidget(heading(tr("Neue Seite")));
    auto *tpl = new TemplatePicker;
    tpl->setTemplate(t->newPage.tpl);
    m_box->addWidget(tpl);
    auto *row = new QHBoxLayout;
    auto *size = new QComboBox;
    size->addItem(tr("Wie aktuelle Seite"), -2);
    for (int i = 0; i < paperSizes().size(); ++i)
        size->addItem(QString::fromUtf8(paperSizes()[i].name), i);
    size->addItem(tr("Eigene Größe …"), -1);
    size->setCurrentIndex(std::max(0, size->findData(t->newPage.paper)));
    row->addWidget(size, 1);
    auto *orient = new QButtonGroup(this);
    auto *seg = segmented(orient, {tr("Hoch"), tr("Quer")});
    orient->button(t->newPage.landscape)->setChecked(true);
    row->addWidget(seg);
    m_box->addLayout(row);
    auto *custom = new QWidget;
    auto *cl = new QHBoxLayout(custom);
    cl->setContentsMargins(0, 0, 0, 0);
    auto *cw = new QDoubleSpinBox, *ch = new QDoubleSpinBox;
    for (auto *s : {cw, ch}) {
        s->setRange(20, 3000);
        s->setDecimals(0);
        s->setSuffix(" mm");
        s->setButtonSymbols(QAbstractSpinBox::NoButtons);
        cl->addWidget(s);
    }
    cw->setValue(t->newPage.customMm.width());
    ch->setValue(t->newPage.customMm.height());
    m_box->addWidget(custom);
    auto *cnt = new QSpinBox;
    cnt->setRange(1, 100);
    cnt->setPrefix(tr("Anzahl: "));
    cnt->setButtonSymbols(QAbstractSpinBox::NoButtons);
    cnt->setAlignment(Qt::AlignCenter);
    auto *cr = new QHBoxLayout;
    const auto step = [&](const char *icon, int by) {
        auto *b = new QToolButton;
        b->setObjectName("wide");
        b->setIcon(theme::icon(icon));
        b->setFixedSize(48, 36);
        b->setAutoRepeat(true);
        connect(b, &QToolButton::clicked, cnt, [cnt, by] { cnt->stepBy(by); });
        cr->addWidget(b);
    };
    step("minus", -1);
    cr->addWidget(cnt, 1);
    step("plus", 1);
    m_box->addLayout(cr);
    auto *btns = new QHBoxLayout;
    const auto emitAdd = [=, this](int where) {
        PageState p;
        p.blank = true;
        p.tpl = tpl->value();
        p.size = t->newPage.paper == -2 && !m_cur.isEmpty() ? m_cur : t->newPage.sizePt();
        hide();
        emit add(p, cnt->value(), where);
    };
    const QPair<QString, int> places[] = {{tr("Davor"), Before}, {tr("Danach"), After}, {tr("Am Ende"), End}};
    for (const auto &pl : places) {
        auto *b = new QPushButton(pl.first);
        if (pl.second == After)
            b->setObjectName("primary");
        connect(b, &QPushButton::clicked, this, [=] { emitAdd(pl.second); });
        btns->addWidget(b, 1);
    }
    m_box->addLayout(btns);
    const auto sync = [=, this] {
        t->newPage.tpl = tpl->value();
        t->newPage.paper = size->currentData().toInt();
        t->newPage.landscape = orient->checkedId() == 1;
        t->newPage.customMm = QSizeF(cw->value(), ch->value());
        custom->setVisible(t->newPage.paper == -1);
        seg->setVisible(t->newPage.paper >= 0);
        t->changed();
        adjustSize();
    };
    connect(tpl, &TemplatePicker::changed, this, sync);
    connect(size, &QComboBox::currentIndexChanged, this, sync);
    connect(orient, &QButtonGroup::idClicked, this, sync);
    connect(cw, &QDoubleSpinBox::valueChanged, this, sync);
    connect(ch, &QDoubleSpinBox::valueChanged, this, sync);
    custom->setVisible(t->newPage.paper == -1);
    seg->setVisible(t->newPage.paper >= 0);
}

ExtendPanel::ExtendPanel(QWidget *window) : PopupPanel(window)
{
    QSettings s;
    m_box->addWidget(heading(tr("Platz für Notizen neben der Seite")));
    auto *side = new QButtonGroup(this), *scope = new QButtonGroup(this);
    m_box->addWidget(segmented(side, {tr("Rechts"), tr("Links"), tr("Unten"), tr("Oben")}));
    side->button(s.value("extend/side", 0).toInt() & 3)->setChecked(true);
    auto *w = new ValueSlider(tr("Größe im Verhältnis zur Seite"), 20, 200, " %", 0, false);
    w->setValue(s.value("extend/size", 100).toDouble());
    m_box->addWidget(w);
    auto *tpl = new TemplatePicker;
    tpl->setTemplate(Template::fromJson(s.value("extend/template", Template{Template::Grid}.toJson()).toByteArray()));
    m_box->addWidget(tpl);
    m_box->addWidget(segmented(scope, {tr("Diese Seite"), tr("Ab hier"), tr("Alle Seiten")}));
    scope->button(s.value("extend/scope", 2).toInt() % 3)->setChecked(true);
    auto *row = new QHBoxLayout;
    auto *rem = new QPushButton(tr("Entfernen")), *ok = new QPushButton(tr("Platz schaffen"));
    ok->setObjectName("primary");
    row->addWidget(rem, 1);
    row->addWidget(ok, 2);
    m_box->addLayout(row);
    connect(ok, &QPushButton::clicked, this, [=, this] {
        QSettings q;
        q.setValue("extend/side", side->checkedId());
        q.setValue("extend/size", w->value());
        q.setValue("extend/template", tpl->value().toJson());
        q.setValue("extend/scope", scope->checkedId());
        hide();
        emit apply(side->checkedId(), w->value() / 100, tpl->value(), scope->checkedId());
    });
    connect(rem, &QPushButton::clicked, this, [=, this] {
        hide();
        emit removeAll(scope->checkedId());
    });
}
