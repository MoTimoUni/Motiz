#include "Theme.h"

#include <QTemporaryDir>
#include <QApplication>
#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QSettings>
#include <QSvgRenderer>

namespace theme {

static bool g_dark = false;

bool dark() { return g_dark; }

const Colors &colors()
{
    static const Colors light{QColor("#FBFCFD"), QColor("#DDE2E8"), QColor("#FFFFFF"), QColor("#1F2630"), QColor("#66707E"),
                              QColor("#EDF1F6"), QColor("#DFE6EF"), QColor("#DCE9FE"), QColor("#2F7CF6"), QColor("#F2F5F8"), QColor("#E4E7EB")};
    static const Colors dk{QColor("#2A2D33"), QColor("#3B3F47"), QColor("#30343B"), QColor("#E8EBF0"), QColor("#9AA3B0"),
                           QColor("#3A3F48"), QColor("#454B56"), QColor("#2C4A78"), QColor("#6BA3FF"), QColor("#24272C"), QColor("#1E2024")};
    return g_dark ? dk : light;
}

QString styleSheet()
{
    const Colors &c = colors();
    QString s = QStringLiteral(R"(
* { font-family: "Noto Sans", "Segoe UI", sans-serif; }
QWidget { color: %text; }
QMainWindow, QDialog, #start { background: %canvas; }
#bar { background: %bar; }
#topbar { background: %bar; border-bottom: 1px solid %border; }
#toolbar { background: %bar; border-bottom: 1px solid %border; }
#bottombar { background: %bar; border-top: 1px solid %border; }
#sidebar { background: %bar; border-right: 1px solid %border; }
QToolTip { background: %panel; color: %text; border: 1px solid %border; padding: 5px 8px; }
QToolButton { border: none; border-radius: 8px; padding: 0; background: transparent; }
QToolButton:hover { background: %hover; }
QToolButton:pressed { background: %pressed; }
QToolButton:checked { background: %checked; }
QToolButton#wide { padding: 0 12px 0 8px; font-weight: 600; }
QToolButton#card { background: %panel; border: 1px solid %border; border-radius: 12px; padding: 12px; font-size: 14px; font-weight: 600; text-align: left; }
QToolButton#card:hover { border-color: %accent; }
QPushButton { background: %field; border: 1px solid %border; border-radius: 8px; padding: 8px 14px; min-height: 18px; }
QPushButton:hover { background: %hover; }
QPushButton:checked { background: %checked; border-color: %accent; }
QPushButton:default, QPushButton#primary { background: %accent; color: white; border: none; font-weight: 600; }
QPushButton:disabled { color: %dim; }
#panel { background: %panel; border: 1px solid %border; border-radius: 14px; }
#heading { font-size: 13px; font-weight: 600; color: %dim; }
#title { font-size: 26px; font-weight: 700; }
#dim { color: %dim; }
QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox { background: %field; border: 1px solid %border; border-radius: 8px; padding: 6px 9px; min-height: 20px; selection-background-color: %accent; }
QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border-color: %accent; }
QComboBox::drop-down { border: none; width: 26px; }
QComboBox::down-arrow { image: url(%arrow); width: 16px; height: 16px; }
QComboBox QAbstractItemView { background: %panel; border: 1px solid %border; selection-background-color: %checked; selection-color: %text; outline: none; }
QTabBar { background: transparent; }
QTabBar::tab { background: transparent; padding: 7px 10px 7px 14px; margin: 4px 1px 0 1px; border-top-left-radius: 9px; border-top-right-radius: 9px; color: %dim; min-width: 60px; max-width: 220px; }
QTabBar::tab:selected { background: %canvas; color: %text; font-weight: 600; }
QTabBar::tab:hover:!selected { background: %hover; }
QTabBar#mini::tab { margin: 0 2px; padding: 7px 10px; border-radius: 8px; min-width: 30px; }
QListView, QTreeView, QListWidget { background: transparent; border: none; outline: none; }
QListView::item { border-radius: 8px; padding: 4px; }
QListView::item:hover { background: %hover; }
QListView::item:selected { background: %checked; color: %text; }
QMenu { background: %panel; border: 1px solid %border; border-radius: 10px; padding: 6px; }
QMenu::item { padding: 9px 26px 9px 12px; border-radius: 7px; }
QMenu::item:selected { background: %hover; }
QMenu::item:disabled { color: %dim; }
QMenu::separator { height: 1px; background: %border; margin: 5px 8px; }
QMenu::icon { padding-left: 8px; }
QScrollBar:vertical { width: 10px; background: transparent; margin: 0; }
QScrollBar::handle:vertical { background: %border; border-radius: 4px; min-height: 40px; margin: 1px; }
QScrollBar:horizontal { height: 10px; background: transparent; margin: 0; }
QScrollBar::handle:horizontal { background: %border; border-radius: 4px; min-width: 40px; margin: 1px; }
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { background: none; border: none; width: 0; height: 0; }
QScrollArea { background: transparent; border: none; }
QSlider { min-height: 26px; }
QSlider::groove:horizontal { height: 4px; background: %border; border-radius: 2px; }
QSlider::sub-page:horizontal { background: %accent; border-radius: 2px; }
QSlider::handle:horizontal { background: %panel; border: 2px solid %accent; width: 16px; height: 16px; margin: -8px 0; border-radius: 10px; }
QCheckBox { spacing: 8px; min-height: 26px; }
QFrame#line { background: %border; max-width: 1px; min-width: 1px; }
QFrame#hline { background: %border; max-height: 1px; min-height: 1px; }
#toast { background: rgba(28,32,40,235); color: white; border-radius: 12px; padding: 12px 18px; font-size: 14px; }
)");
    const QPair<const char *, QColor> map[] = {{"%barBorder", c.barBorder}, {"%border", c.barBorder}, {"%bar", c.bar}, {"%panel", c.panel},
                                               {"%text", c.text}, {"%dim", c.dim}, {"%hover", c.hover}, {"%pressed", c.pressed},
                                               {"%checked", c.checked}, {"%accent", c.accent}, {"%field", c.field}, {"%canvas", c.canvas}};
    for (const auto &m : map)
        s.replace(QLatin1String(m.first), m.second.name());
    // Stylesheets nehmen für den Pfeil nur eine Bilddatei an
    static QTemporaryDir tmp;
    const QString arrow = tmp.filePath(g_dark ? "pfeil-dunkel.png" : "pfeil.png");
    if (!QFile::exists(arrow))
        pixmap("down", 32, c.dim, 1).save(arrow);
    s.replace("%arrow", arrow);
    return s;
}

void setDark(bool on)
{
    g_dark = on;
    QSettings().setValue("dark", on);
    QPalette p;
    const Colors &c = colors();
    p.setColor(QPalette::Window, c.canvas);
    p.setColor(QPalette::WindowText, c.text);
    p.setColor(QPalette::Base, c.panel);
    p.setColor(QPalette::AlternateBase, c.field);
    p.setColor(QPalette::Text, c.text);
    p.setColor(QPalette::Button, c.bar);
    p.setColor(QPalette::ButtonText, c.text);
    p.setColor(QPalette::Highlight, c.accent);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::PlaceholderText, c.dim);
    p.setColor(QPalette::ToolTipBase, c.panel);
    p.setColor(QPalette::ToolTipText, c.text);
    qApp->setPalette(p);
    qApp->setStyleSheet(styleSheet());
}

// ---------------------------------------------------------------- Symbole (24x24, Linien)

static const QHash<QString, QByteArray> &paths()
{
    static const QHash<QString, QByteArray> p = {
        {"home", "<path d='M4 11 12 4l8 7v8a1 1 0 0 1-1 1h-4v-6H9v6H5a1 1 0 0 1-1-1z'/>"},
        {"undo", "<path d='M8 5 4 9l4 4M4 9h10a5 5 0 0 1 0 10H9'/>"},
        {"redo", "<path d='m16 5 4 4-4 4M20 9H10a5 5 0 0 0 0 10h5'/>"},
        {"hand", "<path d='M8 12V6.5a1.5 1.5 0 0 1 3 0V11V4.8a1.5 1.5 0 0 1 3 0V11V6a1.5 1.5 0 0 1 3 0v7.5c0 4-2.2 6.5-5.6 6.5-2.7 0-4-1.2-5.2-3.2L4 13.4c-.8-1.5 1-2.7 2.1-1.5L8 14z'/>"},
        {"select", "<path d='M12 4.5c4.7 0 8.2 2.3 8.2 5.6s-3.5 5.6-8.2 5.6c-1.2 0-2.4-.2-3.4-.5M5.4 13.3c-1-.9-1.6-2-1.6-3.2 0-3.3 3.5-5.6 8.2-5.6' stroke-dasharray='3.2 2.4'/><circle cx='7' cy='15' r='1.9'/><path d='M6.4 17c.2 1.6-.4 2.8-1.8 3.6'/>"},
        {"snip", "<path d='M8 3v13h13M3 8h13v13' /><path d='M12 12h.01'/>"},
        {"eraser", "<path d='m9 19-4.6-4.6a1.5 1.5 0 0 1 0-2.1L12.6 4a1.5 1.5 0 0 1 2.1 0L19.9 9.300a1.500 1.500 0 0 1 0 2.100L12.400 19zM8.500 8.200l7.300 7.300M7 19h13'/>"},
        {"shapes", "<rect x='3.500' y='11' width='9.500' height='9.500' rx='1.500'/><circle cx='15.500' cy='8.500' r='5'/>"},
        {"text", "<path d='M5 7V5h14v2M12 5v14M9.500 19h5'/>"},
        {"mark", "<path d='M4 20h16' stroke-width='3'/><path d='m8 13 7.500-8.500 3.500 3-7.500 8.500H8z'/>"},
        {"table", "<rect x='3.500' y='5' width='17' height='14' rx='1.500'/><path d='M3.500 9.700h17M3.500 14.300h17M9.200 5v14M14.800 5v14'/>"},
        {"image", "<rect x='3.500' y='5' width='17' height='14' rx='2'/><circle cx='9' cy='10' r='1.600'/><path d='m4 17 5-4 3.500 3 3-2.500 5 4'/>"},
        {"pdf", "<path d='M6 3.500h8l4.500 4.500v12.500H6zM14 3.500V8h4.500M9 13h6M9 16.500h6'/>"},
        {"addpage", "<path d='M13 3.500H6v17h12.500V9zM13 3.500V9h5.500M12.200 12v5M9.700 14.500h5'/>"},
        {"sidenote", "<rect x='3.500' y='4.500' width='17' height='15' rx='1.500'/><path d='M11.500 4.500v15'/><path d='M14 8.500h4M14 12h4M14 15.500h4'/>"},
        {"menu", "<path d='M5 7h14M5 12h14M5 17h14'/>"},
        {"more", "<path d='M6 12h.01M12 12h.01M18 12h.01' stroke-width='3'/>"},
        {"search", "<circle cx='10.500' cy='10.500' r='6'/><path d='m15 15 5 5'/>"},
        {"sidebar", "<rect x='3.500' y='5' width='17' height='14' rx='2'/><path d='M9 5v14'/>"},
        {"close", "<path d='m7 7 10 10M17 7 7 17'/>"},
        {"plus", "<path d='M12 5v14M5 12h14'/>"},
        {"minus", "<path d='M5 12h14'/>"},
        {"fitwidth", "<path d='M4 5v14M20 5v14M7 12h10M9.500 9.500 7 12l2.500 2.500M14.500 9.500 17 12l-2.500 2.500'/>"},
        {"fullscreen", "<path d='M9 4H4v5M15 4h5v5M9 20H4v-5M15 20h5v-5'/>"},
        {"cloud", "<path d='M7 18.500a4 4 0 0 1-.500-7.950 5.500 5.500 0 0 1 10.700 1.050A3.500 3.500 0 0 1 17 18.500z'/>"},
        {"cloudok", "<path d='M7 18.500a4 4 0 0 1-.500-7.950 5.500 5.500 0 0 1 10.700 1.050A3.500 3.500 0 0 1 17 18.500z'/><path d='m9.500 14 2 2 3.500-3.500'/>"},
        {"cloudbad", "<path d='M7 18.500a4 4 0 0 1-.500-7.950 5.500 5.500 0 0 1 10.700 1.050A3.500 3.500 0 0 1 17 18.500z'/><path d='M12 10.500v3M12 16h.01'/>"},
        {"check", "<path d='m5 12.500 4.500 4.500L19 7.500'/>"},
        {"trash", "<path d='M5 7h14M9.500 7V4.500h5V7M7 7l.800 12.500h8.400L17 7M10.500 10.500v5.500M13.500 10.500v5.500'/>"},
        {"copy", "<rect x='8.500' y='8.500' width='11' height='11' rx='2'/><path d='M15.500 5.500v-1h-11v11h1'/>"},
        {"duplicate", "<rect x='8.500' y='8.500' width='11' height='11' rx='2'/><path d='M15.500 5.500v-1h-11v11h1M14 11.500v5M11.500 14h5'/>"},
        {"front", "<path d='M12 20V9M8 12.500 12 8.500l4 4M5 4.500h14'/>"},
        {"back", "<path d='M12 4v11M8 11.500l4 4 4-4M5 19.500h14'/>"},
        {"rotate", "<path d='M19 12a7 7 0 1 1-2.500-5.360M19.500 3.500V8H15'/>"},
        {"up", "<path d='m6 15 6-6 6 6'/>"},
        {"down", "<path d='m6 9 6 6 6-6'/>"},
        {"left", "<path d='m15 6-6 6 6 6'/>"},
        {"right", "<path d='m9 6 6 6-6 6'/>"},
        {"moon", "<path d='M19.500 14.500A8 8 0 0 1 9.500 4.500a8 8 0 1 0 10 10z'/>"},
        {"save", "<path d='M12 4v11M8 11.500l4 4 4-4M5 19.500h14'/>"},
        {"flatten", "<path d='M4 17.500h16M4 20.500h16M12 3.500v9.500M8.500 9.500 12 13l3.500-3.500'/>"},
        {"folder", "<path d='M3.500 7a1.500 1.500 0 0 1 1.500-1.500h4.500l2 2.500H19a1.500 1.500 0 0 1 1.500 1.500v8A1.500 1.500 0 0 1 19 19H5a1.500 1.500 0 0 1-1.500-1.500z'/>"},
        {"clock", "<circle cx='12' cy='12' r='8'/><path d='M12 7.500V12l3 2'/>"},
        {"settings", "<circle cx='12' cy='12' r='3'/><path d='M12 3.500v3M12 17.500v3M3.500 12h3M17.500 12h3M6 6l2.100 2.100M15.900 15.900 18 18M18 6l-2.100 2.100M8.100 15.900 6 18'/>"},
        {"print", "<path d='M7 9V4h10v5M7 17H4.500V9h15v8H17M7 14h10v6H7z'/>"},
        {"share", "<path d='M12 15V4M8 7.500 12 3.500l4 4M6 11H5v9h14v-9h-1'/>"},
        {"pen", "<path d='m4.500 19.500 1-4L16 5a1.800 1.800 0 0 1 2.600 0l.400.400a1.800 1.800 0 0 1 0 2.600L8.500 18.500zM14 7l3 3'/>"},
        {"columns", "<rect x='4' y='5' width='7' height='14' rx='1'/><rect x='13' y='5' width='7' height='14' rx='1'/>"},
        {"rowadd", "<rect x='4' y='4.500' width='16' height='8' rx='1.500'/><path d='M12 4.500v8M12 15.500v5M9.500 18h5'/>"},
        {"rowdel", "<rect x='4' y='4.500' width='16' height='8' rx='1.500'/><path d='M12 4.500v8M9.500 18h5'/>"},
        {"coladd", "<rect x='4.500' y='4' width='8' height='16' rx='1.500'/><path d='M4.500 12h8M18 9.500v5M15.500 12h5'/>"},
        {"coldel", "<rect x='4.500' y='4' width='8' height='16' rx='1.500'/><path d='M4.500 12h8M15.500 12h5'/>"},
        {"header", "<rect x='4' y='5' width='16' height='14' rx='1.500'/><path d='M4 7.500h16' stroke-width='4.500'/><path d='M4 14.500h16'/>"},
        {"edit", "<path d='M5 7V5h10v2M10 5v12M8 17h4'/><path d='M18 8v11M16 8h4M16 19h4'/>"},
        {"palette", "<path d='M12 4a8 8 0 1 0 0 16c1.500 0 2-1 1.500-2.200-.500-1.300.300-2.300 1.700-2.300H17a3 3 0 0 0 3-3C20 7.500 16.500 4 12 4z'/><path d='M8 11h.01M11 7.800h.01M15 8.800h.01' stroke-width='2.600'/>"},
        {"thickness", "<path d='M4 6.500h16' stroke-width='1.200'/><path d='M4 11.500h16' stroke-width='2.600'/><path d='M4 17.500h16' stroke-width='4.600'/>"},
        {"bold", "<path d='M8 5h5a3.300 3.300 0 0 1 0 6.700H8zM8 11.700h6a3.600 3.600 0 0 1 0 7.300H8z' stroke-width='2.400'/>"},
        {"italic", "<path d='M10 5h7M7 19h7M14 5l-4 14'/>"},
    };
    return p;
}

QPixmap pixmap(const QString &name, int size, const QColor &color, double dpr)
{
    QPixmap pm(qRound(size * dpr), qRound(size * dpr));
    pm.fill(Qt::transparent);
    const QByteArray svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='" + color.name().toLatin1() +
                           "' stroke-width='1.7' stroke-linecap='round' stroke-linejoin='round'>" + paths().value(name) + "</svg>";
    QSvgRenderer r(svg);
    QPainter p(&pm);
    r.render(&p);
    p.end();
    pm.setDevicePixelRatio(dpr);
    return pm;
}

namespace {
class Engine : public QIconEngine {
public:
    Engine(QString n, QColor c) : name(std::move(n)), fixed(std::move(c)) {}
    void paint(QPainter *p, const QRect &r, QIcon::Mode mode, QIcon::State state) override
    {
        const double k = p->device()->devicePixelRatioF();
        p->drawPixmap(r, scaledPixmap(r.size(), mode, state, k));
    }
    QPixmap pixmap(const QSize &s, QIcon::Mode m, QIcon::State st) override { return scaledPixmap(s, m, st, 1); }
    QPixmap scaledPixmap(const QSize &s, QIcon::Mode mode, QIcon::State state, qreal k) override
    {
        const Colors &c = colors();
        const QColor col = fixed.isValid() ? fixed : mode == QIcon::Disabled ? (g_dark ? QColor("#5C636E") : QColor("#B4BCC7")) : state == QIcon::On ? c.accent : c.text;
        const QString key = QStringLiteral("nb/%1/%2/%3/%4").arg(name, col.name()).arg(s.width()).arg(k);
        static QHash<QString, QPixmap> cache;
        QPixmap &pm = cache[key];
        if (pm.isNull())
            pm = theme::pixmap(name, std::min(s.width(), s.height()), col, k);
        return pm;
    }
    QIconEngine *clone() const override { return new Engine(*this); }
    QString name;
    QColor fixed;
};
} // namespace

QIcon icon(const QString &name) { return QIcon(new Engine(name, {})); }
QIcon icon(const QString &name, const QColor &color) { return QIcon(new Engine(name, color)); }

QIcon shapeIcon(ShapeKind k)
{
    Item it;
    it.type = ItemType::Shape;
    it.shape = k;
    it.color = colors().text;
    it.width = 1.6;
    it.rect = QRectF(4, 6, 24, 20);
    if (k == ShapeKind::Hexagon || k == ShapeKind::Octagon || k == ShapeKind::Pentagon || k == ShapeKind::Star || k == ShapeKind::Cross)
        it.rect = QRectF(5, 5, 22, 22);
    if (k == ShapeKind::Brace)
        it.rect = QRectF(12, 5, 8, 22);
    if (isLineShape(k))
        it.pts = {{5, 26, 0.5f}, {27, 6, 0.5f}};
    const ItemPtr p = finalize(it);
    QPixmap pm(96, 96);
    pm.fill(Qt::transparent);
    QPainter q(&pm);
    q.setRenderHint(QPainter::Antialiasing);
    q.scale(3, 3);
    paintItem(q, *p);
    q.end();
    pm.setDevicePixelRatio(3);
    return QIcon(pm);
}

} // namespace theme
