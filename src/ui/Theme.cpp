#include "Theme.h"

#include "Widgets.h"
#include "core/Platform.h"

#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QHash>
#include <QPainter>
#include <QSettings>
#include <QSvgRenderer>
#include <QVariantAnimation>
#include <cmath>

namespace theme {

static bool g_dark = false;
static int g_accent = 0;
static Colors g_c;

bool dark() { return g_dark; }
int accent() { return g_accent; }
const Colors &colors() { return g_c; }

QColor mix(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}

const QVector<Accent> &accents()
{
    static const QVector<Accent> a = {
        {"Tinte", QColor("#4B5BD6"), QColor("#93A0FF")},  {"Himmel", QColor("#1B74DB"), QColor("#74B3FF")},
        {"Petrol", QColor("#0A7F7B"), QColor("#55CDC6")}, {"Wald", QColor("#2C8049"), QColor("#76D395")},
        {"Beere", QColor("#B02F7A"), QColor("#F291C4")},  {"Koralle", QColor("#CC4A29"), QColor("#FF9D7C")},
    };
    return a;
}

static void compute()
{
    const Accent &a = accents()[std::clamp<int>(g_accent, 0, accents().size() - 1)];
    Colors &c = g_c;
    if (g_dark) {
        c.accent = a.dark;
        c.canvas = mix(QColor("#121317"), a.dark, 0.03);
        c.bar = mix(QColor("#1A1C21"), a.dark, 0.03);
        c.panel = mix(QColor("#24262D"), a.dark, 0.03);
        c.field = mix(QColor("#31343D"), a.dark, 0.04);
        c.border = QColor("#3B3E49");
        c.text = QColor("#ECEEF4");
        c.dim = QColor("#A2A8B7");
        c.pressed = QColor("#434753");
        c.soft = mix(c.panel, a.dark, 0.24);
        c.onAccent = QColor("#14151A");
        c.danger = QColor("#FF8A80");
    } else {
        c.accent = a.light;
        c.canvas = mix(QColor("#E7E9EE"), a.light, 0.045);
        c.bar = mix(QColor("#F7F8FA"), a.light, 0.02);
        c.panel = QColor("#FFFFFF");
        c.field = mix(QColor("#EFF1F5"), a.light, 0.03);
        c.border = mix(QColor("#DEE1E8"), a.light, 0.04);
        c.text = QColor("#1A1C25");
        c.dim = QColor("#666C7C");
        c.pressed = mix(QColor("#DDE1E9"), a.light, 0.06);
        c.soft = mix(c.panel, a.light, 0.14);
        c.onAccent = Qt::white;
        c.danger = QColor("#C4302B");
    }
}

static QString styleSheet()
{
    const Colors &c = g_c;
    QString s = QStringLiteral(R"(
QWidget { color: %text; }
QLabel, QLineEdit { font-family: "Inter", "Noto Sans", "Segoe UI"; } /* KDE setzt für Beschriftungen sonst seine Systemschrift ein */
QMainWindow, QDialog { background: %canvas; }
QToolTip { background: %text; color: %panel; border: none; padding: 6px 10px; }
QLabel#heading { font-size: 13px; font-weight: 600; color: %dim; }
QLabel#panelTitle { font-size: 16px; font-weight: 650; }
QLabel#sheetTitle { font-size: 20px; font-weight: 700; }
QLabel#section { font-size: 19px; font-weight: 700; }
QLabel#dim { color: %dim; font-size: 13px; }
QLineEdit { background: %field; border: 2px solid transparent; border-radius: 14px; padding: 0 13px; min-height: 42px; font-size: 15px; selection-background-color: %accent; selection-color: %onAccent; }
QLineEdit:focus { border-color: %accent; background: %panel; }
QDialog QLineEdit, QDialog QComboBox, QDialog QSpinBox { background: %field; border: 1px solid %border; border-radius: 8px; padding: 4px 8px; min-height: 28px; }
QDialog QPushButton { background: %field; border: 1px solid %border; border-radius: 10px; padding: 10px 18px; min-height: 22px; }
QDialog QPushButton:default { background: %accent; color: %onAccent; border: none; font-weight: 600; }
QListView, QTreeView, QListWidget { background: transparent; border: none; outline: none; }
QTreeView::item { min-height: 44px; padding: 0 6px; border-radius: 10px; }
QListWidget::item { padding: 11px 10px; border-radius: 12px; }
QListWidget::item:selected, QTreeView::item:selected { background: %soft; color: %text; }
QScrollArea, QScrollArea > QWidget > QWidget#clear { background: transparent; border: none; }
QScrollBar:vertical { width: 7px; background: transparent; margin: 0; }
QScrollBar::handle:vertical { background: %pressed; border-radius: 2px; min-height: 48px; margin: 1px 2px; }
QScrollBar:horizontal { height: 7px; background: transparent; margin: 0; }
QScrollBar::handle:horizontal { background: %pressed; border-radius: 2px; min-width: 48px; margin: 2px 1px; }
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { background: none; border: none; width: 0; height: 0; }
)");
    const QPair<const char *, QColor> map[] = {{"%onAccent", c.onAccent}, {"%border", c.border}, {"%panel", c.panel}, {"%pressed", c.pressed},
                                               {"%canvas", c.canvas},     {"%accent", c.accent}, {"%field", c.field}, {"%soft", c.soft},
                                               {"%text", c.text},         {"%dim", c.dim}};
    for (const auto &m : map)
        s.replace(QLatin1String(m.first), m.second.name());
    return s;
}

static void apply()
{
    compute();
    const Colors &c = g_c;
    QPalette p;
    p.setColor(QPalette::Window, c.canvas);
    p.setColor(QPalette::WindowText, c.text);
    p.setColor(QPalette::Base, c.panel);
    p.setColor(QPalette::AlternateBase, c.field);
    p.setColor(QPalette::Text, c.text);
    p.setColor(QPalette::Button, c.field);
    p.setColor(QPalette::ButtonText, c.text);
    p.setColor(QPalette::Highlight, c.accent);
    p.setColor(QPalette::HighlightedText, c.onAccent);
    p.setColor(QPalette::PlaceholderText, c.dim);
    p.setColor(QPalette::ToolTipBase, c.text);
    p.setColor(QPalette::ToolTipText, c.panel);
    qApp->setFont(font(14, 450));
    qApp->setPalette(p);
    qApp->setStyleSheet(styleSheet());
}

void setDark(bool on)
{
    g_dark = on;
    QSettings().setValue("dark", on);
    apply();
}

void setAccent(int i)
{
    g_accent = std::clamp<int>(i, 0, accents().size() - 1);
    QSettings().setValue("accent", g_accent);
    apply();
}

void load()
{
    g_accent = std::clamp<int>(QSettings().value("accent", 0).toInt(), 0, accents().size() - 1);
    g_dark = QSettings().value("dark", false).toBool();
    apply();
}

QFont font(int px, int weight)
{
    sys::loadFonts();
    QFont f(QStringList{"Inter", "Noto Sans", "Segoe UI"});
    f.setPixelSize(px);
    f.setWeight(QFont::Weight(weight));
    return f;
}

// ---------------------------------------------------------------- Symbole

static const QHash<QString, QByteArray> &paths()
{
    static const QHash<QString, QByteArray> p = {
#include "Icons.inc"
    };
    return p;
}

bool hasIcon(const QString &name) { return paths().contains(name); }

QPixmap pixmap(const QString &name, int size, const QColor &color, double dpr)
{
    static QHash<QString, QPixmap> cache;
    QPixmap &pm = cache[QStringLiteral("%1/%2/%3/%4").arg(name, color.name(QColor::HexArgb)).arg(size).arg(dpr)];
    if (!pm.isNull())
        return pm;
    pm = QPixmap(qRound(size * dpr), qRound(size * dpr));
    pm.fill(Qt::transparent);
    const QByteArray svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='" + color.name().toLatin1() +
                           "' stroke-width='" + (size >= 40 ? "1.5" : "1.9") + "' stroke-linecap='round' stroke-linejoin='round'>" + QByteArray(paths().value(name)).replace("%c", color.name().toLatin1()) + "</svg>";
    QSvgRenderer r(svg);
    QPainter p(&pm);
    p.setOpacity(color.alphaF());
    r.render(&p);
    p.end();
    pm.setDevicePixelRatio(dpr);
    return pm;
}

void icon(QPainter &p, const QString &name, const QPointF &c, int size, const QColor &color)
{
    const double k = p.device()->devicePixelRatioF();
    // auf ganze Gerätepixel legen, sonst werden die Linien unscharf
    const QPointF at(std::round((c.x() - size / 2.0) * k) / k, std::round((c.y() - size / 2.0) * k) / k);
    p.drawPixmap(at, pixmap(name, size, color, k));
}

void shape(QPainter &p, ShapeKind k, const QRectF &r, const QColor &color)
{
    Item it;
    it.type = ItemType::Shape;
    it.shape = k;
    it.color = color;
    it.width = 1.9;
    const double s = std::min(r.width(), r.height());
    it.rect = QRectF(0, 0, s, s * 0.82);
    if (k == ShapeKind::Hexagon || k == ShapeKind::Octagon || k == ShapeKind::Pentagon || k == ShapeKind::Star || k == ShapeKind::Cross)
        it.rect = QRectF(0, 0, s * 0.92, s * 0.92);
    if (k == ShapeKind::Brace)
        it.rect = QRectF(0, 0, s * 0.34, s);
    it.rect.moveCenter(r.center());
    if (isLineShape(k)) {
        const QPointF c = r.center(), d(s * 0.42, -s * 0.38);
        it.pts = {{float(c.x() - d.x()), float(c.y() - d.y()), 0.5f}, {float(c.x() + d.x()), float(c.y() + d.y()), 0.5f}};
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    paintItem(p, *finalize(std::move(it)));
    p.restore();
}

// ---------------------------------------------------------------- Schatten

struct Level {
    int blur, y;
    double light, dark;
};
static const Level kLevels[] = {{8, 2, 0.13, 0.40}, {22, 7, 0.19, 0.55}, {44, 16, 0.30, 0.70}};

int shadowMargin(int level) { return kLevels[level - 1].blur + kLevels[level - 1].y; }

void shadow(QPainter &p, const QRectF &box, double radius, int level)
{
    const Level &l = kLevels[level - 1];
    const double k = p.device()->devicePixelRatioF();
    const int blur = qRound(l.blur * k), r = qRound(radius * k);
    const QRect b(qRound(box.x() * k), qRound((box.y() + l.y) * k), qRound(box.width() * k), qRound(box.height() * k));
    if (b.width() < 4 || b.height() < 4)
        return;
    const int in = std::max(1, std::min({r + blur, b.width() / 2, b.height() / 2})), cs = blur + in;
    static QHash<quint64, QImage> cache;
    QImage &img = cache[quint64(blur) << 40 | quint64(r) << 24 | quint64(in) << 4 | quint64(level) << 1 | quint64(g_dark)];
    if (img.isNull()) {
        // Kleinste Fassung mit einem Pixel Mitte; gezeichnet wird sie in neun Teilen
        const int n = 2 * cs + 1;
        img = QImage(n, n, QImage::Format_ARGB32_Premultiplied);
        const double half = in + 0.5, rr = std::min<double>(r, half), a = (g_dark ? l.dark : l.light) * 255;
        for (int y = 0; y < n; ++y) {
            auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < n; ++x) {
                const double qx = std::abs(x - cs) - (half - rr), qy = std::abs(y - cs) - (half - rr);
                const double d = std::hypot(std::max(qx, 0.0), std::max(qy, 0.0)) + std::min(std::max(qx, qy), 0.0) - rr;
                const double t = std::clamp((blur - d) / (2.0 * blur), 0.0, 1.0);
                const int v = int(a * t * t * (3 - 2 * t));
                line[x] = g_dark ? qRgba(0, 0, 0, v) : qPremultiply(qRgba(24, 28, 52, v));
            }
        }
#ifdef Q_OS_WASM
        img.convertTo(QImage::Format_RGBA8888_Premultiplied); // wie die Zeichenfläche: spart das Umrechnen bei jedem Bild
#endif
    }
    p.save();
    p.scale(1 / k, 1 / k);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    const int x[4] = {b.left() - blur, b.left() + in, b.left() + b.width() - in, b.left() + b.width() + blur};
    const int y[4] = {b.top() - blur, b.top() + in, b.top() + b.height() - in, b.top() + b.height() + blur};
    const int s[4] = {0, cs, cs + 1, 2 * cs + 1};
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) {
            const QRect to(x[i], y[j], x[i + 1] - x[i], y[j + 1] - y[j]);
            if (!to.isEmpty() && !(i == 1 && j == 1))
                p.drawImage(to, img, QRect(s[i], s[j], s[i + 1] - s[i], s[j + 1] - s[j]));
        }
    p.restore();
}

// ---------------------------------------------------------------- Bewegung

bool animated()
{
    static const bool test = QGuiApplication::platformName() == "offscreen" || qEnvironmentVariableIsSet("NB_STILL");
    return !test && QSettings().value("animations", true).toBool();
}

void appear(QWidget *w, const QPoint &from)
{
    if (!animated())
        return;
    // eine noch laufende Bewegung desselben Fensters zuerst beenden, sie hält das alte Effektobjekt
    delete w->findChild<QVariantAnimation *>("appear", Qt::FindDirectChildrenOnly);
    QPointer<QGraphicsOpacityEffect> fx = new QGraphicsOpacityEffect(w);
    fx->setOpacity(0);
    w->setGraphicsEffect(fx);
    const QPoint to = w->pos();
    w->move(to + from);
    auto *a = new QVariantAnimation(w);
    a->setObjectName("appear");
    a->setDuration(140);
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    a->setEasingCurve(QEasingCurve::OutCubic);
    QObject::connect(a, &QVariantAnimation::valueChanged, w, [=](const QVariant &v) {
        const double t = v.toDouble();
        w->move(to + QPoint(qRound(from.x() * (1 - t)), qRound(from.y() * (1 - t))));
        if (fx)
            fx->setOpacity(t);
        if (Shadow *s = Shadow::of(w))
            s->setStrength(t);
    });
    QObject::connect(a, &QVariantAnimation::finished, w, [w] { w->setGraphicsEffect(nullptr); });
    a->start(QAbstractAnimation::DeleteWhenStopped);
}

} // namespace theme
