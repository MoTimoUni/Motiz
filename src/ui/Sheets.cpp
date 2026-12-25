#include "Sheets.h"
#ifdef Q_OS_WASM
#include "web/Web.h"
#endif

#include "Canvas.h"
#include "Eyedropper.h"
#include "Keyboard.h"
#include "Theme.h"

#include <QApplication>
#include <QEventLoop>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QVariantAnimation>

using theme::colors;

// ================================================================ PopupPanel

static QPointer<PopupPanel> g_open;

PopupPanel::PopupPanel(QWidget *window, const QString &title) : Surface(uiRoot(window), 22, 2)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    m_scroll = new QScrollArea;
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    v->addWidget(m_scroll);
    m_content = new QWidget;
    m_content->setObjectName("clear");
    m_box = new QVBoxLayout(m_content);
    m_box->setContentsMargins(18, 16, 18, 18);
    m_box->setSpacing(12);
    m_title = new QLabel;
    m_title->setObjectName("panelTitle");
    m_box->addWidget(m_title);
    m_scroll->setWidget(m_content);
    m_content->setAutoFillBackground(false);
    m_content->installEventFilter(this);
    Flick::on(m_scroll);
    setTitle(title);
    hide();
}

void PopupPanel::setTitle(const QString &t)
{
    m_title->setText(t);
    m_title->setVisible(!t.isEmpty());
}

PopupPanel *PopupPanel::current() { return g_open; }

void PopupPanel::closeCurrent()
{
    if (g_open)
        g_open->hide();
}

void PopupPanel::keyboardMoved()
{
    if (!g_open || !g_open->isVisible())
        return;
    g_open->refit();
    g_open->place();
    if (QWidget *f = QApplication::focusWidget(); f && g_open->isAncestorOf(f))
        g_open->m_scroll->ensureWidgetVisible(f, 0, 24);
}

void PopupPanel::refit()
{
    m_content->layout()->invalidate();
    m_content->layout()->activate();
    const QSize s = m_content->layout()->totalSizeHint();
    const int maxH = parentWidget()->height() - 16 - Keyboard::height();
    setFixedSize(std::min(s.width(), parentWidget()->width() - 16), std::min(s.height(), maxH));
}

void PopupPanel::popup(QWidget *anchor, const QRect &part)
{
    if (isVisible() && m_anchor == anchor && m_part == part) {
        hide();
        return;
    }
    m_anchor = anchor;
    m_part = part;
    const QRect r = part.isNull() ? anchor->rect() : part;
    m_at = QRect(anchor->mapTo(parentWidget(), r.topLeft()), r.size());
    // Senkrechte Leisten sagen, auf welcher Seite Platz ist (1 oben, 2 rechts, 3 links, sonst unten)
    m_side = 0;
    for (QWidget *w = anchor; w; w = w->parentWidget())
        if (const QVariant v = w->property("popupSide"); v.isValid()) {
            m_side = v.toInt();
            const QRect bar(w->mapTo(parentWidget(), QPoint(0, 0)), w->size());
            if (m_side >= 2)
                m_at.setLeft(bar.left()), m_at.setRight(bar.right());
            else
                m_at.setTop(bar.top()), m_at.setBottom(bar.bottom());
            break;
        }
    open();
}

void PopupPanel::popupAt(const QPoint &p)
{
    m_anchor = nullptr;
    m_part = {};
    m_at = QRect(p, QSize(1, 1));
    m_side = 0;
    open();
}

void PopupPanel::keepClear(const QWidget *w, const QRect &r) { m_clear = QRect(w->mapTo(parentWidget(), r.topLeft()), r.size()); }

void PopupPanel::place()
{
    const QSize w = parentWidget()->size();
    const int gap = 10, bottom = w.height() - Keyboard::height() - 8;
    QPoint p(m_at.center().x() - width() / 2, m_at.bottom() + gap);
    if (m_side == 2)
        p = {m_at.right() + gap, m_at.center().y() - height() / 2};
    else if (m_side == 3)
        p = {m_at.left() - gap - width(), m_at.center().y() - height() / 2};
    else if (m_side == 1 || (p.y() + height() > bottom && m_at.top() - gap - height() > 8))
        p.setY(m_at.top() - gap - height());
    p.setX(std::clamp(p.x(), 8, std::max(8, w.width() - width() - 8)));
    p.setY(std::clamp(p.y(), 8, std::max(8, bottom - height())));
    if (!m_clear.isEmpty() && m_clear.intersects(QRect(p, size()))) {
        QRect bar = m_at; // die ganze Leiste, in der der Knopf sitzt
        if (const QWidget *b = m_anchor ? m_anchor->parentWidget() : nullptr; b && b != parentWidget())
            bar = QRect(b->mapTo(parentWidget(), QPoint(0, 0)), b->size());
        const auto fit = [&](int y) { return std::clamp(y, 8, std::max(8, bottom - height())); };
        const int right = std::max(m_clear.right(), bar.right()) + 16, left = std::min(m_clear.left(), bar.left()) - 16 - width();
        // Lieber neben Leiste und Objekt. Reicht das nicht, wenigstens neben das Objekt
        for (const int x : {right, left, m_clear.right() + 24, m_clear.left() - 24 - width()})
            if (x >= 8 && x + width() <= w.width() - 8) {
                p = {x, fit(x < bar.right() && x + width() > bar.left() ? bar.bottom() + gap : bar.top())};
                break;
            }
    }
    move(p);
}

void PopupPanel::open()
{
    if (g_open && g_open != this)
        g_open->hide();
    g_open = this;
    refit();
    place();
    m_scroll->verticalScrollBar()->setValue(0);
    const bool above = y() + height() / 2 < m_at.center().y();
    raise();
    show();
    theme::appear(this, m_side == 2 ? QPoint(-10, 0) : m_side == 3 ? QPoint(10, 0) : QPoint(0, above ? 10 : -10));
    qApp->installEventFilter(this);
}

// Nach kurzem Verstecken an derselben Stelle weitermachen, ohne neu aufzuklappen
void PopupPanel::reopen()
{
    if (g_open && g_open != this)
        g_open->hide();
    g_open = this;
    raise();
    show();
    qApp->installEventFilter(this);
}

void PopupPanel::hideEvent(QHideEvent *)
{
    if (!isHidden())
        return; // nur das Fenster ist minimiert
    qApp->removeEventFilter(this);
    if (g_open == this)
        g_open = nullptr;
}

bool PopupPanel::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_content && e->type() == QEvent::LayoutRequest) {
        if (isVisible()) {
            const QSize before = size();
            refit();
            if (size() != before)
                place();
        }
        return false;
    }
    if (g_open != this)
        return false;
    const bool touch = e->type() == QEvent::TouchBegin || (e->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent *>(e)->pointingDevice()->type() == QInputDevice::DeviceType::TouchScreen);
    if (touch && Canvas::penActive())
        return false; // aufgelegter Handballen
    const bool press = touch || e->type() == QEvent::MouseButtonPress || e->type() == QEvent::TabletPress;
    if (press && o->isWidgetType()) {
        auto *w = static_cast<QWidget *>(o);
        bool keep = w == this || isAncestorOf(w) || w->window() != window(); // eigenes Fenster: Systemdialog
        for (QWidget *p = w; p && !keep; p = p->parentWidget())
            keep = p->property("keepsPopups").toBool() || p == Sheet::active();
        if (m_anchor && (w == m_anchor || m_anchor->isAncestorOf(w)))
            keep = true;
        if (!keep)
            hide();
    } else if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(e)->key() == Qt::Key_Escape && !Sheet::active() && o->objectName() != "number") {
        hide();
        return true;
    }
    return false;
}

// ================================================================ Menü

namespace {
class MenuRow : public TouchButton {
public:
    MenuItem it;
    explicit MenuRow(const MenuItem &i) : it(i)
    {
        setText(i.text);
        setBare();
        setEnabled(i.enabled);
        setObjectName("menu-" + i.icon);
        setFixedHeight(i.sub.isEmpty() ? 52 : 62);
    }
    QSize sizeHint() const override
    {
        const int w = std::max(QFontMetrics(theme::font(15, 550)).horizontalAdvance(text()), QFontMetrics(theme::font(12, 450)).horizontalAdvance(it.sub));
        return {std::max(212, w + 58 + (it.children.isEmpty() && !it.checked ? 8 : 32)), height()};
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const theme::Colors &c = colors();
        if (!isEnabled())
            p.setOpacity(0.35);
        if (isDown() || it.checked) {
            p.setPen(Qt::NoPen);
            p.setBrush(isDown() ? c.pressed : c.soft);
            p.drawRoundedRect(rect(), 13, 13);
        }
        const QColor fg = it.danger ? c.danger : c.text;
        theme::icon(p, it.icon, {24, height() / 2.0}, 22, it.danger ? c.danger : it.checked ? c.accent : c.text);
        p.setPen(fg);
        p.setFont(theme::font(15, 550));
        const QRect r = rect().adjusted(48, 0, -8, 0);
        if (it.sub.isEmpty()) {
            p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter, text());
        } else {
            p.drawText(r.adjusted(0, 9, 0, -28), Qt::AlignLeft | Qt::AlignVCenter, text());
            p.setPen(c.dim);
            p.setFont(theme::font(12, 450));
            p.drawText(r.adjusted(0, 30, 0, -8), Qt::AlignLeft | Qt::AlignVCenter, it.sub);
        }
        if (it.checked)
            theme::icon(p, "check", {width() - 20.0, height() / 2.0}, 20, c.accent);
        else if (!it.children.isEmpty())
            theme::icon(p, "right", {width() - 18.0, height() / 2.0}, 18, c.dim);
    }
};

class Line : public QWidget {
public:
    Line() { setFixedHeight(9); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(QRectF(12, 4, width() - 24, 1), colors().border);
    }
};
} // namespace

Menu::Menu(QWidget *window, const QVector<MenuItem> &items, const QString &title, int columns) : PopupPanel(window, title)
{
    m_box->setContentsMargins(8, title.isEmpty() ? 8 : 14, 8, 8);
    m_box->setSpacing(columns > 1 ? 8 : 2);
    if (!title.isEmpty())
        findChild<QLabel *>("panelTitle")->setContentsMargins(10, 0, 0, 4);
    QGridLayout *grid = nullptr;
    int n = 0;
    for (const MenuItem &i : items) {
        if (i.text.isEmpty()) {
            m_box->addWidget(new Line);
            grid = nullptr;
            n = 0;
            continue;
        }
        TouchButton *b;
        if (columns > 1) {
            if (!grid) {
                grid = new QGridLayout;
                grid->setSpacing(6);
                m_box->addLayout(grid);
            }
            auto *t = new Tile(i.icon, i.text, QSize(100, 80));
            t->setBoxed(true);
            t->setOn(i.checked);
            t->setEnabled(i.enabled);
            grid->addWidget(t, n / columns, n % columns);
            ++n;
            b = t;
        } else {
            m_box->addWidget(b = new MenuRow(i));
        }
        connect(b, &QAbstractButton::clicked, this, [this, i, title, columns] {
            const QRect at = geometry();
            QWidget *root = parentWidget();
            hide();
            if (!i.children.isEmpty())
                openAt(root, QPoint(at.center().x(), at.top() - 10), i.children, i.text, columns);
            else if (i.run)
                i.run();
        });
    }
}

// Liegt unter einem offenen Menü und fängt das Tippen daneben ab: es schließt nur das Menü und trifft nicht noch etwas anderes
class MenuBack : public QWidget {
public:
    explicit MenuBack(Menu *m) : QWidget(m->parentWidget()), m_m(m)
    {
        setProperty("keepsPopups", true);
        setAttribute(Qt::WA_NoMousePropagation);
        setGeometry(parentWidget()->rect());
        show();
        m->raise();
        if (QWidget *s = Shadow::of(m))
            s->stackUnder(m);
    }
protected:
    void mousePressEvent(QMouseEvent *) override { m_down = true; }
    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (m_down && m_m)
            m_m->hide();
    }
private:
    QPointer<Menu> m_m;
    bool m_down = false;
};

static void selfDelete(Menu *m)
{
    // erst löschen, wenn das Antippen fertig verarbeitet ist
    struct Watch : QObject {
        using QObject::QObject;
        bool eventFilter(QObject *o, QEvent *e) override
        {
            if (e->type() == QEvent::Hide) {
                o->deleteLater();
                if (back) {
                    back->setAttribute(Qt::WA_TransparentForMouseEvents);
                    back->deleteLater();
                }
            }
            return false;
        }
        QPointer<QWidget> back;
    };
    auto *w = new Watch(m);
    w->back = new MenuBack(m);
    m->installEventFilter(w);
}

Menu *Menu::open(QWidget *anchor, const QVector<MenuItem> &items, const QString &title, int columns, const QRect &part)
{
    // Erneutes Antippen desselben Knopfs schließt
    static QPointer<QWidget> last;
    static QPointer<Menu> lastMenu;
    if (lastMenu && lastMenu->isVisible() && last == anchor && part.isNull()) {
        lastMenu->hide();
        return nullptr;
    }
    auto *m = new Menu(anchor, items, title, columns);
    last = anchor;
    lastMenu = m;
    m->popup(anchor, part);
    selfDelete(m);
    return m;
}

Menu *Menu::openAt(QWidget *window, const QPoint &pos, const QVector<MenuItem> &items, const QString &title, int columns)
{
    auto *m = new Menu(window, items, title, columns);
    m->popupAt(pos);
    selfDelete(m);
    return m;
}

TouchButton *Menu::row(const QString &text) const
{
    for (TouchButton *b : findChildren<TouchButton *>())
        if (b->text().startsWith(text))
            return b;
    return nullptr;
}

// ================================================================ Karte

static QVector<Sheet *> g_sheets;

Sheet *Sheet::active() { return g_sheets.isEmpty() ? nullptr : g_sheets.last(); }

Sheet::Sheet(QWidget *window, const QString &title, int width, int height, bool scroll) : QWidget(uiRoot(window)), m_w(width), m_h(height)
{
    setAttribute(Qt::WA_NoMousePropagation);
    // kein Fokus durch Antippen: sonst klappt die Tastatur weg und die Karte rutscht unter dem Finger fort
    setFocusPolicy(Qt::NoFocus);
    hide();
    m_card = new Surface(this, 26, 3);
    auto *v = new QVBoxLayout(m_card);
    v->setContentsMargins(24, 18, 18, 22);
    v->setSpacing(14);
    m_head = new QHBoxLayout;
    auto *t = new QLabel(title);
    t->setObjectName("sheetTitle");
    m_head->addWidget(t, 1);
    auto *x = new IconButton("close", tr("Schließen"));
    x->setObjectName("sheet-close");
    connect(x, &QAbstractButton::clicked, this, &Sheet::dismiss);
    m_head->addWidget(x);
    v->addLayout(m_head);
    if (scroll) {
        auto *a = new QScrollArea;
        a->setFrameShape(QFrame::NoFrame);
        a->setWidgetResizable(true);
        a->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        a->viewport()->setAutoFillBackground(false);
        auto *c = new QWidget;
        c->setObjectName("clear");
        m_body = new QVBoxLayout(c);
        m_body->setContentsMargins(0, 0, 8, 0);
        a->setWidget(c);
        c->setAutoFillBackground(false);
        Flick::on(a);
        v->addWidget(a, 1);
    } else {
        m_body = new QVBoxLayout;
        m_body->setContentsMargins(0, 0, 6, 0);
        v->addLayout(m_body, 1);
    }
    m_body->setSpacing(12);
    m_foot = new QHBoxLayout;
    m_foot->setContentsMargins(0, 0, 6, 0);
    m_foot->setSpacing(10);
    m_foot->addStretch(1);
    v->addLayout(m_foot);
    parentWidget()->installEventFilter(this);
}

TextButton *Sheet::addButton(const QString &text, TextButton::Kind kind, const std::function<void()> &f)
{
    auto *b = new TextButton(text, kind);
    b->setObjectName(kind == TextButton::Tonal || kind == TextButton::Plain ? "sheet-other" : "sheet-ok");
    connect(b, &QAbstractButton::clicked, this, f);
    m_foot->addWidget(b);
    return b;
}

void Sheet::place()
{
    const QSize r = parentWidget()->size();
    setGeometry(QRect(QPoint(0, 0), r));
    const int room = r.height() - Keyboard::height(), m = r.width() < 760 ? 10 : 24;
    const int w = std::min(m_w, r.width() - 2 * m);
    m_card->setFixedWidth(w);
    m_card->layout()->activate();
    int h = m_h;
    if (!h) {
        h = m_card->layout()->hasHeightForWidth() ? m_card->layout()->totalHeightForWidth(w) : m_card->layout()->totalSizeHint().height();
    }
    h = std::min(h, room - 2 * std::min(m, 12));
    m_card->setFixedHeight(std::max(h, 120));
    // etwas über der Mitte wirkt mittig
    m_card->move((r.width() - w) / 2, std::max(std::min(m, 12), int((room - h) * 0.45)));
}

void Sheet::open()
{
    PopupPanel::closeCurrent();
    g_sheets << this;
    place();
    raise();
    if (QWidget *k = Keyboard::widget())
        k->raise();
    show();
    setFocus();
    if (theme::animated()) {
        m_dim = 0;
        const QPoint to = m_card->pos();
        auto *a = new QVariantAnimation(this);
        a->setDuration(170);
        a->setEasingCurve(QEasingCurve::OutCubic);
        a->setStartValue(0.0);
        a->setEndValue(1.0);
        connect(a, &QVariantAnimation::valueChanged, this, [=, this](const QVariant &v) {
            m_dim = v.toDouble();
            update();
        });
        a->start(QAbstractAnimation::DeleteWhenStopped);
        theme::appear(m_card, QPoint(0, 26));
        Q_UNUSED(to);
    }
}

void Sheet::done()
{
    if (m_done)
        return;
    m_done = true;
    g_sheets.removeAll(this);
    parentWidget()->removeEventFilter(this);
    if (QWidget *f = QApplication::focusWidget(); f && isAncestorOf(f))
        f->clearFocus();
    hide();
    deleteLater();
}

void Sheet::dismiss()
{
    const auto f = dismissed;
    done();
    if (f)
        f();
}

bool Sheet::eventFilter(QObject *o, QEvent *e)
{
    if (o == parentWidget() && e->type() == QEvent::Resize)
        place();
    return false;
}

void Sheet::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(12, 14, 26, int((theme::dark() ? 150 : 96) * m_dim)));
}

void Sheet::mousePressEvent(QMouseEvent *e) { m_down = !m_card->geometry().contains(e->pos()); }
void Sheet::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_down && !m_card->geometry().contains(e->pos()))
        dismiss();
    m_down = false;
}

bool Sheet::event(QEvent *e)
{
    if (e->type() == QEvent::ShortcutOverride)
        e->accept(); // Kürzel des Hauptfensters ruhen, solange die Karte offen ist
    return QWidget::event(e);
}

void Sheet::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape)
        dismiss();
    else if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        if (auto *b = m_card->findChild<TextButton *>("sheet-ok"))
            b->click();
    }
    e->accept(); // nichts zum Papier durchlassen
}

void Sheet::ask(QWidget *w, const QString &title, const QString &label, const QString &value, const QString &ok,
                const std::function<void(const QString &)> &f, bool password)
{
    auto *s = new Sheet(w, title, 460);
    if (!label.isEmpty())
        s->body()->addWidget(dimLabel(label));
    auto *e = new QLineEdit(value);
    if (password)
        e->setEchoMode(QLineEdit::Password);
    s->body()->addWidget(e);
    const auto accept = [=] {
        const QString t = e->text();
        s->done();
        f(t);
    };
    s->addButton(tr("Abbrechen"), TextButton::Tonal, [s] { s->dismiss(); });
    s->addButton(ok, TextButton::Primary, accept);
    s->open();
    e->setFocus();
    e->selectAll();
}

Sheet *Sheet::choose(QWidget *w, const QString &title, const QString &text, const QVector<MenuItem> &items, const QStringList &files)
{
    auto *s = new Sheet(w, title, 480);
    auto *l = dimLabel(text);
    l->setWordWrap(true);
    s->body()->addWidget(l);
    if (!files.isEmpty()) {
        auto *names = new QLabel(files.join(u'\n'));
        names->setObjectName("clear");
        names->setTextFormat(Qt::PlainText);
        names->setFont(theme::font(13, 500));
        names->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        auto *a = new QScrollArea;
        a->setObjectName("files");
        a->setFrameShape(QFrame::NoFrame);
        a->setWidgetResizable(true);
        a->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        a->viewport()->setAutoFillBackground(false);
        a->setWidget(names);
        names->setAutoFillBackground(false);
        // Eine halbe Zeile schaut hervor: Da geht es weiter
        const int line = QFontMetrics(names->font()).lineSpacing(), all = names->sizeHint().height();
        a->setMaximumHeight(std::min(all, line * 11 / 2));
        a->setMinimumHeight(std::min(all, line * 5 / 2));
        Flick::on(a);
        s->body()->addWidget(a, 1);
    }
    for (const MenuItem &i : items) {
        auto *b = new MenuRow(i);
        connect(b, &QAbstractButton::clicked, s, [s, run = i.run] {
            s->done();
            run();
        });
        s->body()->addWidget(b);
    }
    s->open();
    return s;
}

bool Sheet::confirm(QWidget *w, const QString &title, const QString &text, const QString &ok, bool danger)
{
#ifdef Q_OS_WASM
    // Im Browser kann das Programm nicht mitten in einer Funktion auf eine Antwort warten, nur der Browser selbst
    Q_UNUSED(w) Q_UNUSED(danger)
    return web::confirm(title + "\n\n" + text + "\n\n" + ok + "?");
#else
    auto *s = new Sheet(w, title, 480);
    auto *l = new QLabel(text);
    l->setWordWrap(true);
    l->setFont(theme::font(15, 450));
    s->body()->addWidget(l);
    bool yes = false;
    QEventLoop loop;
    s->dismissed = [&] { loop.quit(); };
    s->addButton(tr("Abbrechen"), TextButton::Tonal, [&, s] {
        s->done();
        loop.quit();
    });
    s->addButton(ok, danger ? TextButton::Danger : TextButton::Primary, [&, s] {
        yes = true;
        s->done();
        loop.quit();
    });
    s->open();
    loop.exec();
    return yes;
#endif
}

// ================================================================ Eigene Farbe

namespace {
class ColorPlane : public QWidget {
public:
    double h, s, v;
    std::function<void()> moved;
    explicit ColorPlane(const QColor &c)
    {
        h = std::max(0.0f, c.hsvHueF());
        set(c);
        setFixedHeight(290);
        setProperty("noflick", true);
    }
    void set(const QColor &c)
    {
        if (c.hsvHueF() >= 0) // Grau hat keinen Farbton, dann bleibt der alte
            h = c.hsvHueF();
        s = c.hsvSaturationF();
        v = c.valueF();
        update();
    }
    QColor color() const { return QColor::fromHsvF(float(std::clamp(h, 0.0, 0.9999)), float(s), float(v)); }
    QRectF plane() const { return {0, 0, double(width()), 220}; }
    QRectF bar() const { return {0, 244, double(width()), 36}; }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        const QRectF a = plane(), b = bar();
        p.setBrush(QColor::fromHsvF(float(std::clamp(h, 0.0, 0.9999)), 1, 1));
        p.drawRoundedRect(a, 16, 16);
        QLinearGradient w(a.topLeft(), a.topRight()), k(a.topLeft(), a.bottomLeft()), r(b.topLeft(), b.topRight());
        w.setColorAt(0, Qt::white);
        w.setColorAt(1, QColor(255, 255, 255, 0));
        p.setBrush(w);
        p.drawRoundedRect(a, 16, 16);
        k.setColorAt(0, QColor(0, 0, 0, 0));
        k.setColorAt(1, Qt::black);
        p.setBrush(k);
        p.drawRoundedRect(a, 16, 16);
        for (int i = 0; i <= 12; ++i)
            r.setColorAt(i / 12.0, QColor::fromHsv(i * 30 % 360, 255, 255));
        p.setBrush(r);
        p.drawRoundedRect(b, 14, 14);
        const auto knob = [&](QPointF c, const QColor &f, const QRectF &in) {
            c = {std::clamp(c.x(), in.left() + 16, in.right() - 16), std::clamp(c.y(), in.top() + 16, in.bottom() - 16)};
            theme::shadow(p, QRectF(c.x() - 16, c.y() - 16, 32, 32), 16, 1);
            p.setPen(QPen(Qt::white, 3.5));
            p.setBrush(f);
            p.drawEllipse(c, 14, 14);
        };
        knob({a.left() + s * a.width(), a.top() + (1 - v) * a.height()}, color(), a);
        knob({b.left() + h * b.width(), b.center().y()}, QColor::fromHsvF(float(std::clamp(h, 0.0, 0.9999)), 1, 1), b.adjusted(0, 2, 0, -2));
    }
    void at(const QPointF &q)
    {
        if (m_bar) {
            h = std::clamp(q.x() / width(), 0.0, 1.0);
        } else {
            s = std::clamp(q.x() / width(), 0.0, 1.0);
            v = std::clamp(1 - q.y() / plane().height(), 0.0, 1.0);
        }
        update();
        moved();
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        m_bar = e->position().y() > 232;
        at(e->position());
    }
    void mouseMoveEvent(QMouseEvent *e) override { at(e->position()); }
private:
    bool m_bar = false;
};

class Swatch : public QWidget {
public:
    QColor a, b;
    Swatch() { setFixedHeight(46); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(colors().border, 1));
        QLinearGradient g(rect().topLeft(), rect().topRight());
        g.setColorAt(0.4999, a);
        g.setColorAt(0.5, b);
        p.setBrush(g);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
    }
};
} // namespace

void pickColor(QWidget *w, const QColor &start, const std::function<void(const QColor &)> &f)
{
    // Das Feld darunter (z. B. die Stifteinstellungen) soll danach noch offen sein
    QPointer<PopupPanel> below = PopupPanel::current();
    auto *s = new Sheet(w, Sheet::tr("Farbe mischen"), 420);
    auto *plane = new ColorPlane(start);
    auto *sw = new Swatch;
    sw->a = start;
    sw->b = plane->color();
    plane->moved = [=] {
        sw->b = plane->color();
        sw->update();
    };
    s->body()->addWidget(plane);
    auto *row = new QHBoxLayout;
    row->setSpacing(10);
    row->addWidget(sw, 1);
    auto *drop = new TextButton(Sheet::tr("Pipette"), TextButton::Tonal, "pipette");
    drop->setObjectName("color-pipette");
    row->addWidget(drop);
    s->body()->addLayout(row);
    QObject::connect(drop, &QAbstractButton::clicked, s, [=] {
        // Beides aus dem Weg, damit man an jede Farbe kommt. Danach geht es hier weiter
        const bool panel = below && below->isVisible();
        s->hide();
        if (panel)
            below->hide();
        eyedropper::pick(s->parentWidget(), [=, s = QPointer<Sheet>(s)](const QColor &c) {
            if (panel && below)
                below->reopen();
            if (!s)
                return;
            s->show();
            s->raise();
            s->setFocus();
            if (c.isValid()) {
                plane->set(c);
                plane->moved();
            }
        });
    });
    s->addButton(Sheet::tr("Abbrechen"), TextButton::Tonal, [s] { s->done(); });
    s->addButton(Sheet::tr("Übernehmen"), TextButton::Primary, [=] {
        const QColor c = plane->color();
        s->done();
        f(c);
    });
    const bool keep = below && below->isVisible();
    g_open = nullptr; // sonst schließt open() das Feld
    s->open();
    if (keep)
        g_open = below;
}
