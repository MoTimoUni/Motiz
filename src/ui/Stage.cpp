#include "Stage.h"

#include "Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>

using theme::colors;

// ================================================================ Meldung

Toast::Toast(QWidget *root) : QWidget(root)
{
    setObjectName("toast");
    new Shadow(this, 18, 2);
    m_btn = new TextButton(QString(), TextButton::Tonal, {}, this);
    m_btn->setObjectName("toast-action");
    m_btn->setHeightPx(48);
    m_btn->hide();
    connect(m_btn, &QAbstractButton::clicked, this, [this] {
        const auto f = m_f;
        hide();
        if (f)
            f();
    });
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &QWidget::hide);
    hide();
}

void Toast::say(const QString &text, int ms, const QString &action, const std::function<void()> &f)
{
    m_text = text;
    m_f = f;
    m_btn->setText(action);
    m_btn->setVisible(!action.isEmpty());
    // ohne Knopf bleibt das Papier darunter bedienbar
    setAttribute(Qt::WA_TransparentForMouseEvents, action.isEmpty());
    place();
    show();
    raise();
    m_timer.start(ms);
}

void Toast::place()
{
    const int btn = m_btn->text().isEmpty() ? 0 : m_btn->sizeHint().width() + 10;
    const int maxW = std::min(620, parentWidget()->width() - 32) - 44 - btn;
    const QRect r = QFontMetrics(theme::font(14, 550)).boundingRect(QRect(0, 0, maxW, 1000), Qt::TextWordWrap, m_text);
    const QSize s(r.width() + 46 + btn, std::max(60, r.height() + 28));
    setGeometry(QRect(QPoint((parentWidget()->width() - s.width()) / 2, parentWidget()->height() - s.height() - m_bottom), s));
    m_btn->setGeometry(width() - btn, (height() - 48) / 2, btn - 10, 48);
}

void Toast::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(colors().panel);
    p.drawRoundedRect(rect(), 18, 18);
    p.setPen(colors().text);
    p.setFont(theme::font(14, 550));
    const int btn = m_btn->text().isEmpty() ? 0 : m_btn->width() + 10;
    p.drawText(rect().adjusted(22, 0, -20 - btn, 0), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap, m_text);
}

// ================================================================ Blättern

JumpPanel::JumpPanel(Canvas *c, QWidget *window) : PopupPanel(window), m_c(c)
{
    m_s = new ValueSlider(tr("Seite"), 1, 2, "", 0, false);
    m_s->setMinimumWidth(340);
    m_box->addWidget(m_s);
    connect(m_s, &ValueSlider::changed, this, [this](double v) { m_c->goToPage(qRound(v) - 1); });
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    auto *a = new TextButton(tr("Anfang"), TextButton::Tonal), *o = new TextButton(tr("Übersicht"), TextButton::Tonal, "grid"), *e = new TextButton(tr("Ende"), TextButton::Tonal);
    connect(a, &QAbstractButton::clicked, this, [this] { m_c->goToPage(0); prepare(); });
    connect(e, &QAbstractButton::clicked, this, [this] { m_c->goToPage(m_c->document() ? m_c->document()->pageCount() - 1 : 0); prepare(); });
    connect(o, &QAbstractButton::clicked, this, [this] {
        hide();
        emit overview();
    });
    row->addWidget(a, 1);
    row->addWidget(o, 1);
    row->addWidget(e, 1);
    m_box->addLayout(row);
    auto *marks = new QHBoxLayout;
    marks->setSpacing(8);
    m_mark = new TextButton(QString(), TextButton::Tonal, "bookmark");
    m_mark->setObjectName("jump-mark");
    connect(m_mark, &QAbstractButton::clicked, this, [this] {
        if (Document *d = m_c->document())
            d->setMark(m_c->currentPage(), !d->page(m_c->currentPage()).marked);
    });
    marks->addWidget(m_mark, 1);
    m_marks = new TextButton(tr("Lesezeichen"), TextButton::Tonal, "toc");
    m_marks->setObjectName("jump-marks");
    connect(m_marks, &QAbstractButton::clicked, this, [this] {
        hide();
        emit this->marks();
    });
    marks->addWidget(m_marks, 1);
    m_box->addLayout(marks);
    connect(m_c, &Canvas::marksChanged, this, &JumpPanel::refreshMarks);
    connect(m_c, &Canvas::currentPageChanged, this, &JumpPanel::refreshMarks);
}

void JumpPanel::refreshMarks()
{
    Document *d = m_c->document();
    const int i = m_c->currentPage();
    if (!d || i >= d->pageCount())
        return;
    const bool on = d->page(i).marked;
    m_mark->setText(on ? tr("Gemerkt") : tr("Seite merken"));
    m_mark->setIconName(on ? "bookmarked" : "bookmark");
    const auto &l = d->state().pages;
    m_marks->setEnabled(std::any_of(l.begin(), l.end(), [](const PagePtr &p) { return p->marked; }));
}

void JumpPanel::prepare()
{
    refreshMarks();
    const int n = m_c->document() ? m_c->document()->pageCount() : 1;
    m_s->setRange(1, std::max(2, n));
    m_s->setEnabled(n > 1);
    m_s->setValue(m_c->currentPage() + 1);
}

ZoomPanel::ZoomPanel(Canvas *c, QWidget *window) : PopupPanel(window), m_c(c)
{
    m_s = new ValueSlider(tr("Vergrößerung"), 25, 500, tr(" %"), 0, true);
    m_s->setMinimumWidth(340);
    m_box->addWidget(m_s);
    connect(m_s, &ValueSlider::changed, this, [this](double v) { m_c->setZoomPercent(v); });
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    const auto btn = [&](const QString &t, const std::function<void()> &f) {
        auto *b = new TextButton(t, TextButton::Tonal);
        connect(b, &QAbstractButton::clicked, this, [=, this] {
            f();
            prepare();
        });
        row->addWidget(b, 1);
    };
    btn(tr("Seitenbreite"), [this] { m_c->fitWidth(); });
    btn(tr("Ganze Seite"), [this] { m_c->fitPage(); });
    btn(tr("100 %"), [this] { m_c->setZoomPercent(100); });
    m_box->addLayout(row);
    m_two = new SwitchRow(tr("Zwei Seiten nebeneinander"), {}, false);
    connect(m_two, &QAbstractButton::toggled, this, [this](bool on) {
        if (on != m_c->twoColumns())
            m_c->setTwoColumns(on);
        prepare();
    });
    m_box->addWidget(m_two);
}

void ZoomPanel::prepare()
{
    m_s->setValue(std::clamp(m_c->zoomPercent(), 25.0, 500.0));
    const QSignalBlocker b(m_two);
    m_two->setChecked(m_c->twoColumns());
    m_two->update();
}

// ================================================================ Übersicht

Overview::Overview(Canvas *c, QWidget *parent) : QWidget(parent), m_c(c)
{
    setObjectName("overview");
    setAttribute(Qt::WA_NoMousePropagation);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(12, 8, 12, 8);
    v->setSpacing(6);
    auto *h = new QHBoxLayout;
    h->setSpacing(8);
    m_title = new QLabel;
    m_title->setObjectName("section");
    m_title->setContentsMargins(12, 0, 0, 0);
    h->addWidget(m_title, 1);
    m_all = new TextButton(tr("Alle"), TextButton::Tonal);
    m_select = new TextButton(tr("Auswählen"), TextButton::Tonal);
    auto *done = new TextButton(tr("Fertig"), TextButton::Primary);
    done->setObjectName("overview-done");
    h->addWidget(m_all);
    h->addWidget(m_select);
    h->addWidget(done);
    v->addLayout(h);
    m_grid = new PageGrid(c, true);
    v->addWidget(m_grid, 1);
    auto *row = new QHBoxLayout;
    row->setSpacing(4);
    row->addStretch(1);
    const auto pages = [this] {
        const QVector<int> s = m_grid->selected();
        return s.isEmpty() ? QVector<int>{m_c->currentPage()} : s;
    };
    const auto btn = [&](const QString &ic, const QString &name, const std::function<void(IconButton *)> &f) {
        auto *b = new IconButton(ic, name);
        b->setCaption(true);
        b->setSize(64);
        b->setObjectName("over-" + ic);
        connect(b, &QAbstractButton::clicked, this, [=] { f(b); });
        row->addWidget(b);
        m_tools << b;
    };
    btn("addpage", tr("Neu"), [this](IconButton *b) { emit addPage(b); });
    btn("duplicate", tr("Kopie"), [=, this](IconButton *) { if (m_c->document()) m_c->document()->duplicatePages(pages()); });
    btn("rotate", tr("Drehen"), [=, this](IconButton *) { if (m_c->document()) m_c->document()->rotatePages(pages(), 90); });
    btn("trash", tr("Löschen"), [=, this](IconButton *) { emit removePages(pages()); });
    btn("more", tr("Mehr"), [this](IconButton *b) { emit pageMenu(b); });
    row->addStretch(1);
    v->addLayout(row);
    connect(done, &QAbstractButton::clicked, this, &QWidget::hide);
    connect(m_all, &QAbstractButton::clicked, this, [this] { m_grid->selectAll(); });
    connect(m_select, &QAbstractButton::clicked, this, [this] { m_grid->setSelecting(!m_grid->selecting()); });
    connect(m_grid, &PageGrid::opened, this, &QWidget::hide);
    connect(m_grid, &PageGrid::selectionChanged, this, &Overview::refresh);
    hide();
}

void Overview::open()
{
    m_grid->setSelecting(false);
    m_grid->reset();
    refresh();
    show();
    raise();
    m_grid->showPage(m_c->currentPage());
}

void Overview::refresh()
{
    const int n = int(m_grid->selected().size()), all = m_c->document() ? m_c->document()->pageCount() : 0;
    m_title->setText(m_grid->selecting() ? tr("%1 von %2 ausgewählt").arg(n).arg(all) : tr("%n Seite(n)", nullptr, all).replace("Seite(n)", all == 1 ? tr("Seite") : tr("Seiten")));
    m_select->setText(m_grid->selecting() ? tr("Auswahl aufheben") : tr("Auswählen"));
    m_all->setVisible(m_grid->selecting());
}

void Overview::hideEvent(QHideEvent *)
{
    if (isHidden())
        emit closed();
}

void Overview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), colors().bar);
}
