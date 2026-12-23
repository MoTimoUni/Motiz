#include "MainWindow.h"

#include "SettingsDialog.h"
#include "Theme.h"
#include "pdf/PdfWriter.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPrintDialog>
#include <QPrinter>
#include <QScrollArea>
#include <QScroller>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QStackedWidget>
#include <QTabBar>
#include <QThreadPool>
#include <QToolButton>
#include <QVBoxLayout>

static QFrame *separator()
{
    auto *f = new QFrame;
    f->setObjectName("line");
    f->setFixedHeight(26);
    return f;
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), m_tools(new ToolState(this)), m_sync(new SyncService(this))
{
    setWindowTitle("Notizblatt");
    setAcceptDrops(true);
    resize(1280, 860);
    setMinimumSize(620, 460);

    auto *root = new QWidget;
    root->setObjectName("bar");
    setCentralWidget(root);
    auto *v = new QVBoxLayout(root);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    m_canvas = new Canvas(m_tools);
    m_side = new Sidebar(m_canvas);
    m_start = new StartPage;

    auto bar = [&](const char *name, int h) {
        auto *w = new QWidget;
        w->setObjectName(name);
        w->setAttribute(Qt::WA_StyledBackground);
        w->setFixedHeight(h);
        auto *l = new QHBoxLayout(w);
        l->setContentsMargins(8, 0, 8, 0);
        l->setSpacing(2);
        v->addWidget(w);
        return l;
    };
    m_penPanel = new PenPanel(m_tools, root);
    m_pagePanel = new PagePanel(m_tools, root);
    m_extendPanel = new ExtendPanel(root);
    m_tablePanel = new TablePanel(root);
    buildTop(bar("topbar", 44));
    auto *tl = bar("toolbar", 50);
    m_toolbar = tl->parentWidget();
    buildTools(tl);

    m_stack = new QStackedWidget;
    m_stack->addWidget(m_start);
    auto *work = new QWidget;
    auto *wl = new QHBoxLayout(work);
    wl->setContentsMargins(0, 0, 0, 0);
    wl->setSpacing(0);
    wl->addWidget(m_side);
    m_stage = new QWidget;
    auto *sl = new QHBoxLayout(m_stage);
    sl->setContentsMargins(0, 0, 0, 0);
    sl->addWidget(m_canvas);
    wl->addWidget(m_stage, 1);
    m_stack->addWidget(work);
    v->addWidget(m_stack, 1);
    auto *bl = bar("bottombar", 40);
    m_bottom = bl->parentWidget();
    buildBottom(bl);

    m_wheel = new QuickWheel(m_tools, m_stage);
    m_wheel->setVisible(QSettings().value("wheel/visible", true).toBool());
    m_selBar = new SelectionBar(m_canvas, m_stage, root);
    m_stage->installEventFilter(this);
    m_side->setVisible(QSettings().value("sidebar", true).toBool());
    m_sideBtn->setChecked(QSettings().value("sidebar", true).toBool());

    m_toast = new QLabel(root);
    m_toast->setObjectName("toast");
    m_toast->setAlignment(Qt::AlignCenter);
    m_toast->setWordWrap(true);
    m_toast->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_toast->hide();
    m_toastTimer.setSingleShot(true);
    connect(&m_toastTimer, &QTimer::timeout, m_toast, &QWidget::hide);

    // --- Verbindungen
    connect(m_tools, &ToolState::toolChanged, this, &MainWindow::refreshTools);
    connect(m_tools, &ToolState::stateChanged, this, [this] {
        if (m_penButtons.size() != m_tools->pens().size())
            rebuildPens();
        refreshTools();
    });
    connect(m_canvas, &Canvas::viewChanged, this, &MainWindow::refreshPageInfo);
    connect(m_canvas, &Canvas::currentPageChanged, this, &MainWindow::refreshPageInfo);
    connect(m_canvas, &Canvas::addPageRequested, this, [this] { quickAddPage(true); });
    connect(m_canvas, &Canvas::message, this, [this](const QString &t) { toast(t); });
    connect(m_canvas, &Canvas::textCopied, this, [this](const QString &t) { toast(tr("Kopiert: %1").arg(t.simplified().left(60))); });
    connect(m_canvas, &Canvas::contextMenuRequested, this, &MainWindow::contextMenu);
    connect(m_wheel, &QuickWheel::triggered, this, &MainWindow::trigger);
    connect(m_wheel, &QuickWheel::editPen, this, [this](int i, const QPoint &g) {
        m_tools->selectPen(i);
        m_penPanel->edit(i);
        m_penPanel->popupAt(centralWidget()->mapFromGlobal(g));
    });
    connect(m_side, &Sidebar::addPage, this, [this](QWidget *a) {
        if (current())
            m_pagePanel->setCurrentSize(current()->page(m_canvas->currentPage()).size);
        m_pagePanel->popup(a);
    });
    connect(m_side, &Sidebar::pageMenu, this, &MainWindow::pageMenu);
    connect(m_pagePanel, &PagePanel::add, this, [this](const PageState &p, int n, int where) {
        if (m_stack->currentIndex() == 0)
            newNote(&p, n);
        else
            addPages(p, n, where);
    });
    connect(m_extendPanel, &ExtendPanel::apply, this, &MainWindow::extend);
    connect(m_extendPanel, &ExtendPanel::removeAll, this, &MainWindow::removeExtension);
    connect(m_tablePanel, &TablePanel::chosen, this, &MainWindow::insertTable);
    connect(m_start, &StartPage::newNote, this, [this] { newNote(); });
    connect(m_start, &StartPage::newNoteWithTemplate, this, [this](QWidget *a) { m_pagePanel->popup(a); });
    connect(m_start, &StartPage::openPdf, this, &MainWindow::openDialog);
    connect(m_start, &StartPage::openFile, this, &MainWindow::openPath);
    connect(m_start, &StartPage::openSettings, this, &MainWindow::openSettings);
    connect(m_start, &StartPage::message, this, [this](const QString &t) { toast(t); });
    connect(m_sync, &SyncService::stateChanged, this, &MainWindow::refreshSaveState);
    connect(m_sync, &SyncService::filesChanged, this, [this] {
        for (Tab &t : m_docs)
            t.doc->checkExternalChange();
        m_start->refresh();
    });
    connect(m_sync, &SyncService::conflicts, this, [this](const QStringList &f) {
        toast(tr("Auf zwei Geräten geändert. Beide Fassungen sind da: %1").arg(f.join(", ")), 9000);
    });
    qApp->installEventFilter(this);
    buildShortcuts();
    rebuildPens();
    refreshTools();
    refreshSaveState();
    showStart();
    const QByteArray geo = QSettings().value("geometry").toByteArray();
    if (!geo.isEmpty())
        restoreGeometry(geo);
}

MainWindow::~MainWindow()
{
    qApp->removeEventFilter(this);
    m_canvas->setDocument(nullptr);
}

// ================================================================ Aufbau

QToolButton *MainWindow::button(const QString &icon, const QString &tip, const std::function<void()> &f, bool checkable)
{
    auto *b = new QToolButton;
    b->setIcon(theme::icon(icon));
    b->setIconSize({24, 24});
    b->setFixedSize(40, 40);
    b->setToolTip(tip);
    b->setCheckable(checkable);
    b->setFocusPolicy(Qt::NoFocus);
    b->setObjectName("btn-" + icon);
    if (f)
        connect(b, &QToolButton::clicked, this, f);
    return b;
}

void MainWindow::buildTop(QHBoxLayout *l)
{
    m_home = button("home", tr("Startseite"), [this] { showStart(); }, true);
    m_home->setFixedSize(38, 36);
    l->addWidget(m_home);
    m_tabs = new QTabBar;
    m_tabs->setDrawBase(false);
    m_tabs->setExpanding(false);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(false);
    m_tabs->setElideMode(Qt::ElideMiddle);
    m_tabs->setFocusPolicy(Qt::NoFocus);
    l->addWidget(m_tabs, 1);
    connect(m_tabs, &QTabBar::tabBarClicked, this, [this](int i) { if (i >= 0) switchTo(i); });
    connect(m_tabs, &QTabBar::tabCloseRequested, this, &MainWindow::closeTab);
    connect(m_tabs, &QTabBar::tabBarDoubleClicked, this, [this](int i) { if (i >= 0) renameDialog(); });
    m_save = new QLabel;
    m_save->setObjectName("dim");
    m_save->setContentsMargins(6, 0, 6, 0);
    l->addWidget(m_save);
    m_cloud = button("cloud", tr("pCloud"), [this] {
        if (m_sync->state() == SyncService::Off)
            openSettings();
        else {
            m_sync->syncNow();
            toast(m_sync->message());
        }
    });
    m_cloud->setFixedSize(38, 36);
    l->addWidget(m_cloud);
    m_searchBtn = button("search", tr("Suchen (Strg+F)"), [this] { trigger("search"); });
    m_searchBtn->setFixedSize(38, 36);
    l->addWidget(m_searchBtn);
    auto *full = button("fullscreen", tr("Vollbild (F11)"), [this] { toggleFullscreen(); });
    full->setFixedSize(38, 36);
    l->addWidget(full);
    m_menuBtn = button("menu", tr("Menü"), [this] { mainMenu(); });
    m_menuBtn->setFixedSize(38, 36);
    l->addWidget(m_menuBtn);
}

QToolButton *MainWindow::toolButton(const QString &icon, const QString &tip, Tool t, PopupPanel *panel)
{
    QToolButton *b = button(icon, tip, {}, true);
    m_toolButtons.insert(int(t), b);
    // Erstes Antippen wählt das Werkzeug, erneutes öffnet seine Einstellungen
    connect(b, &QToolButton::clicked, this, [=, this] {
        if (m_tools->tool() == t && panel)
            panel->popup(b);
        else
            m_tools->setTool(t);
        refreshTools();
    });
    if (panel) {
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(b, &QWidget::customContextMenuRequested, this, [=] { panel->popup(b); });
    }
    return b;
}

void MainWindow::buildTools(QHBoxLayout *l)
{
    QWidget *root = centralWidget();
    m_sideBtn = button("sidebar", tr("Seitenleiste"), [this] {
        m_side->setVisible(m_sideBtn->isChecked());
        QSettings().setValue("sidebar", m_sideBtn->isChecked());
    }, true);
    l->addWidget(m_sideBtn);
    m_undo = button("undo", tr("Rückgängig (Strg+Z)"), [this] { trigger("undo"); });
    m_redo = button("redo", tr("Wiederholen (Strg+Y)"), [this] { trigger("redo"); });
    l->addWidget(m_undo);
    l->addWidget(m_redo);
    l->addWidget(separator());
    l->addWidget(toolButton("hand", tr("Ansicht verschieben (H)"), Tool::Hand, nullptr));
    l->addWidget(toolButton("select", tr("Auswählen und verschieben (L)"), Tool::Select, new SelectPanel(m_tools, root)));
    l->addWidget(toolButton("eraser", tr("Radierer (E)"), Tool::Eraser, new EraserPanel(m_tools, root)));
    l->addWidget(separator());

    // Stifte: wischbar, falls der Platz knapp wird
    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setFixedHeight(48);
    area->setMinimumWidth(130);
    auto *pens = new QWidget;
    pens->setObjectName("bar");
    m_penRow = new QHBoxLayout(pens);
    m_penRow->setContentsMargins(0, 0, 0, 0);
    m_penRow->setSpacing(0);
    area->setWidget(pens);
    QScroller::grabGesture(area->viewport(), QScroller::TouchGesture);
    l->addWidget(area, 1);

    l->addWidget(separator());
    l->addWidget(toolButton("shapes", tr("Formen (F)"), Tool::Shape, new ShapePanel(m_tools, root)));
    l->addWidget(toolButton("text", tr("Text (T)"), Tool::Text, new TextPanel(m_tools, root)));
    l->addWidget(toolButton("mark", tr("PDF-Text markieren (M)"), Tool::TextMark, new MarkPanel(m_tools, root)));
    l->addWidget(toolButton("snip", tr("PDF-Ausschnitt kopieren (A)"), Tool::Snip, nullptr));
    auto *tab = button("table", tr("Tabelle einfügen"), {});
    connect(tab, &QToolButton::clicked, this, [=, this] { m_tablePanel->popup(tab); });
    l->addWidget(tab);
    auto *img = button("image", tr("Bild oder PDF einfügen"), {});
    connect(img, &QToolButton::clicked, this, [=, this] {
        auto *m = new QMenu(this);
        m->setAttribute(Qt::WA_DeleteOnClose);
        m->addAction(theme::icon("image"), tr("Bild …"), this, &MainWindow::insertImageDialog);
        m->addAction(theme::icon("pdf"), tr("PDF-Seite als Objekt …"), this, &MainWindow::insertPdfObjectDialog);
        m->addAction(theme::icon("addpage"), tr("PDF-Seiten hinter dieser Seite …"), this, [this] {
            insertPdfPages(askOpenPdf(tr("PDF-Seiten einfügen")), m_canvas->currentPage() + 1);
        });
        m->popup(img->mapToGlobal(QPoint(0, img->height() + 4)));
    });
    l->addWidget(img);
    l->addWidget(separator());
    m_extendBtn = button("sidenote", tr("Platz für Notizen neben der Seite"), [this] { trigger("extend"); });
    l->addWidget(m_extendBtn);
    m_addPage = button("addpage", tr("Seite hinzufügen"), [this] {
        if (current())
            m_pagePanel->setCurrentSize(current()->page(m_canvas->currentPage()).size);
        m_pagePanel->popup(m_addPage);
    });
    l->addWidget(m_addPage);
}

void MainWindow::buildBottom(QHBoxLayout *l)
{
    const auto small = [&](const QString &ic, const QString &tip, const std::function<void()> &f) {
        auto *b = button(ic, tip, f);
        b->setFixedSize(36, 34);
        b->setIconSize({20, 20});
        l->addWidget(b);
        return b;
    };
    small("left", tr("Vorherige Seite"), [this] { m_canvas->goToPage(m_canvas->currentPage() - 1); });
    m_pageLabel = new QLabel;
    m_pageLabel->setMinimumWidth(74);
    m_pageLabel->setAlignment(Qt::AlignCenter);
    l->addWidget(m_pageLabel);
    small("right", tr("Nächste Seite"), [this] { m_canvas->goToPage(m_canvas->currentPage() + 1); });
    m_slider = new QSlider(Qt::Horizontal);
    m_slider->setToolTip(tr("Durch die Seiten blättern"));
    m_slider->setFocusPolicy(Qt::NoFocus);
    l->addWidget(m_slider, 1);
    connect(m_slider, &QSlider::valueChanged, this, [this](int p) { m_canvas->goToPage(p); });
    l->addSpacing(10);
    small("columns", tr("Zwei Seiten nebeneinander"), [this] { m_canvas->setTwoColumns(!m_canvas->twoColumns()); });
    small("minus", tr("Kleiner"), [this] { m_canvas->zoomBy(1 / 1.2); });
    m_zoom = new QToolButton;
    m_zoom->setFixedSize(58, 34);
    m_zoom->setToolTip(tr("Zoom"));
    m_zoom->setFocusPolicy(Qt::NoFocus);
    connect(m_zoom, &QToolButton::clicked, this, [this] {
        auto *m = new QMenu(this);
        m->setAttribute(Qt::WA_DeleteOnClose);
        m->addAction(tr("Seitenbreite"), this, [this] { m_canvas->fitWidth(); });
        m->addAction(tr("Ganze Seite"), this, [this] { m_canvas->fitPage(); });
        for (int p : {50, 75, 100, 150, 200, 400})
            m->addAction(QStringLiteral("%1 %").arg(p), this, [=, this] { m_canvas->setZoomPercent(p); });
        m->popup(m_zoom->mapToGlobal(QPoint(0, -m->sizeHint().height() - 4)));
    });
    l->addWidget(m_zoom);
    small("plus", tr("Größer"), [this] { m_canvas->zoomBy(1.2); });
    small("fitwidth", tr("Seitenbreite"), [this] { m_canvas->fitWidth(); });
}

void MainWindow::buildShortcuts()
{
    const auto key = [this](const QKeySequence &k, const std::function<void()> &f, bool plain = false) {
        auto *s = new QShortcut(k, this);
        connect(s, &QShortcut::activated, this, [=, this] {
            // Einzelne Buchstaben nicht abfangen, während getippt wird
            if (plain && (m_canvas->isEditing() || !m_canvas->isVisible() || m_canvas->isDrawing()))
                return;
            f();
        });
    };
    key(QKeySequence::Undo, [this] { trigger("undo"); });
    key(QKeySequence::Redo, [this] { trigger("redo"); });
    key(QKeySequence("Ctrl+Shift+Z"), [this] { trigger("redo"); });
    key(QKeySequence::Find, [this] { trigger("search"); });
    key(QKeySequence::New, [this] { newNote(); });
    key(QKeySequence::Open, [this] { openDialog(); });
    key(QKeySequence::Save, [this] {
        if (Document *d = current()) {
            m_canvas->finishEditing();
            toast(d->saveNow() ? tr("Gespeichert") : tr("Speichern fehlgeschlagen: %1").arg(d->saveError()));
        }
    });
    key(QKeySequence::Print, [this] { printDocument(); });
    key(QKeySequence::Close, [this] { if (m_cur >= 0) closeTab(m_cur); });
    key(QKeySequence("F11"), [this] { toggleFullscreen(); });
    key(QKeySequence::Copy, [this] { m_canvas->copySelection(); }, true);
    key(QKeySequence::Cut, [this] { m_canvas->cutSelection(); }, true);
    key(QKeySequence::Paste, [this] { m_canvas->paste(); }, true);
    key(QKeySequence("Ctrl+D"), [this] { m_canvas->duplicateSelection(); }, true);
    key(QKeySequence::SelectAll, [this] { m_canvas->selectAll(); }, true);
    key(QKeySequence(Qt::Key_Delete), [this] { m_canvas->deleteSelection(); }, true);
    key(QKeySequence(Qt::Key_Backspace), [this] { m_canvas->deleteSelection(); }, true);
    key(QKeySequence(Qt::Key_Escape), [this] { m_canvas->clearSelection(); }, true);
    key(QKeySequence::ZoomIn, [this] { m_canvas->zoomBy(1.2); });
    key(QKeySequence("Ctrl+="), [this] { m_canvas->zoomBy(1.2); });
    key(QKeySequence::ZoomOut, [this] { m_canvas->zoomBy(1 / 1.2); });
    key(QKeySequence("Ctrl+0"), [this] { m_canvas->fitWidth(); });
    key(QKeySequence(Qt::Key_PageDown), [this] { m_canvas->goToPage(m_canvas->currentPage() + 1); }, true);
    key(QKeySequence(Qt::Key_PageUp), [this] { m_canvas->goToPage(m_canvas->currentPage() - 1); }, true);
    key(QKeySequence("Ctrl+Home"), [this] { m_canvas->goToPage(0); }, true);
    key(QKeySequence("Ctrl+End"), [this] { if (current()) m_canvas->goToPage(current()->pageCount() - 1); }, true);
    const QPair<const char *, Tool> tools[] = {{"P", Tool::Pen}, {"E", Tool::Eraser}, {"L", Tool::Select}, {"H", Tool::Hand},
                                               {"F", Tool::Shape}, {"T", Tool::Text}, {"M", Tool::TextMark}, {"A", Tool::Snip}};
    for (const auto &t : tools)
        key(QKeySequence(t.first), [this, x = t.second] { m_tools->setTool(x); }, true);
    for (int i = 0; i < 9; ++i)
        key(QKeySequence(Qt::Key_1 + i), [this, i] { m_tools->selectPen(i); }, true);
}

// ================================================================ Anzeigen auffrischen

static QIcon penIcon(const PenPreset &p)
{
    QPixmap pm(108, 108);
    pm.fill(Qt::transparent);
    QPainter q(&pm);
    q.setRenderHint(QPainter::Antialiasing);
    q.scale(3, 3);
    QColor c = p.color;
    c.setAlphaF(float(0.4 + 0.6 * p.opacity));
    // Stiftkörper mit farbiger Spitze; die Form der Spitze zeigt die Art
    const QColor body = theme::dark() ? QColor("#5A616D") : QColor("#C9D0DA");
    q.setPen(Qt::NoPen);
    q.setBrush(body);
    if (p.kind == PenKind::Highlighter) {
        q.drawRoundedRect(QRectF(10, 14, 16, 22), 3, 3);
        q.setBrush(c);
        q.drawPolygon(QPolygonF({{12, 13}, {24, 13}, {24, 7}, {12, 3}}));
        q.drawRect(QRectF(10, 22, 16, 5));
    } else {
        q.drawRoundedRect(QRectF(11.5, 15, 13, 21), 3, 3);
        q.setBrush(c);
        q.drawRect(QRectF(11.5, 23, 13, 5));
        if (theme::dark() && c.lightness() < 110) // dunkle Spitzen auf dunklem Grund umranden
            q.setPen(QPen(QColor("#AEB6C2"), 1));
        if (p.kind == PenKind::Calligraphy)
            q.drawPolygon(QPolygonF({{12, 14}, {24, 14}, {21, 4}, {15, 6}}));
        else if (p.kind == PenKind::Brush) {
            QPainterPath b(QPointF(12, 14));
            b.cubicTo(11, 8, 17, 8, 18, 1.5);
            b.cubicTo(20, 7, 25, 9, 24, 14);
            q.drawPath(b);
        } else if (p.kind == PenKind::Pencil)
            q.drawPolygon(QPolygonF({{12, 14}, {24, 14}, {18, 2}}));
        else if (p.kind == PenKind::Fountain) {
            QPainterPath b(QPointF(12.5, 14));
            b.cubicTo(12.5, 9, 16, 6, 18, 1.5);
            b.cubicTo(20, 6, 23.5, 9, 23.5, 14);
            q.drawPath(b);
            q.setBrush(body);
            q.drawEllipse(QPointF(18, 10.5), 1.4, 1.4);
        } else
            q.drawPolygon(QPolygonF({{12.5, 14}, {23.5, 14}, {19.4, 4}, {16.6, 4}}));
    }
    q.end();
    pm.setDevicePixelRatio(3);
    return QIcon(pm);
}

void MainWindow::rebuildPens()
{
    while (QLayoutItem *it = m_penRow->takeAt(0)) {
        delete it->widget();
        delete it;
    }
    m_penButtons.clear();
    m_penRow->addStretch(1);
    for (int i = 0; i < m_tools->pens().size(); ++i) {
        auto *b = new QToolButton;
        b->setCheckable(true);
        b->setIconSize({36, 36});
        b->setFixedSize(40, 44);
        b->setFocusPolicy(Qt::NoFocus);
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        const auto edit = [this, i, b] {
            m_penPanel->edit(i);
            m_penPanel->popup(b);
        };
        connect(b, &QToolButton::clicked, this, [=, this] {
            if (m_tools->tool() == Tool::Pen && m_tools->penIndex() == i)
                edit();
            else
                m_tools->selectPen(i);
            refreshTools();
        });
        connect(b, &QWidget::customContextMenuRequested, this, edit);
        m_penRow->addWidget(b);
        m_penButtons << b;
    }
    auto *add = button("plus", tr("Weiteren Stift anlegen"), [this] {
        m_tools->addPen(m_tools->pen());
        m_penPanel->edit(m_tools->penIndex());
        m_penPanel->popup(m_penButtons.last());
    });
    add->setIconSize({18, 18});
    add->setFixedSize(30, 40);
    m_penRow->addWidget(add);
    m_penRow->addStretch(1);
}

void MainWindow::refreshTools()
{
    const Tool t = m_tools->tool();
    for (auto it = m_toolButtons.cbegin(); it != m_toolButtons.cend(); ++it)
        it.value()->setChecked(int(t) == it.key());
    for (int i = 0; i < m_penButtons.size(); ++i) {
        const PenPreset &p = m_tools->pens()[i];
        m_penButtons[i]->setIcon(penIcon(p));
        m_penButtons[i]->setToolTip(tr("%1, %2 pt\nNochmal antippen zum Einstellen").arg(penKindName(p.kind), QLocale().toString(p.width, 'f', 1)));
        m_penButtons[i]->setChecked(t == Tool::Pen && i == m_tools->penIndex());
    }
    if (t == Tool::Pen && m_tools->penIndex() < m_penButtons.size())
        if (auto *a = qobject_cast<QScrollArea *>(m_penRow->parentWidget()->parentWidget()->parentWidget()))
            a->ensureWidgetVisible(m_penButtons[m_tools->penIndex()], 20, 0);
}

void MainWindow::refreshPageInfo()
{
    Document *d = current();
    const int n = d ? d->pageCount() : 0, p = m_canvas->currentPage();
    m_pageLabel->setText(n ? tr("%1 / %2").arg(p + 1).arg(n) : QString());
    const QSignalBlocker b(m_slider);
    m_slider->setRange(0, std::max(0, n - 1));
    m_slider->setEnabled(n > 1);
    m_slider->setValue(p);
    m_zoom->setText(QStringLiteral("%1 %").arg(qRound(m_canvas->zoomPercent())));
}

void MainWindow::refreshSaveState()
{
    Document *d = m_stack->currentIndex() == 1 ? current() : nullptr;
    QString s;
    if (d) {
        switch (d->saveState()) {
        case Document::Saving:
        case Document::Dirty: s = tr("Speichert …"); break;
        case Document::Failed: s = tr("Nicht gespeichert!"); break;
        default: s = tr("Gespeichert");
        }
        m_save->setToolTip(d->saveState() == Document::Failed ? d->saveError() + tr("\nEine Sicherung liegt in %1").arg(paths::recovery()) : d->path());
        m_save->setStyleSheet(d->saveState() == Document::Failed ? "color:#D0222B;font-weight:600" : "");
    }
    m_save->setText(s);
    const bool can = d && d->canUndo(), re = d && d->canRedo();
    m_undo->setEnabled(can);
    m_redo->setEnabled(re);
    m_wheel->setUndoState(can, re);
    m_cloud->setIcon(theme::icon(m_sync->state() == SyncService::Error ? "cloudbad" : m_sync->state() == SyncService::Idle ? "cloudok" : "cloud"));
    m_cloud->setToolTip(m_sync->message());
}

void MainWindow::refreshTabs()
{
    while (m_tabs->count() > int(m_docs.size()))
        m_tabs->removeTab(m_tabs->count() - 1);
    while (m_tabs->count() < int(m_docs.size()))
        m_tabs->addTab(QString());
    for (int i = 0; i < int(m_docs.size()); ++i) {
        m_tabs->setTabText(i, m_docs[i].doc->title().replace('&', "&&"));
        m_tabs->setTabToolTip(i, m_docs[i].doc->path());
        auto *x = new QToolButton;
        x->setIcon(theme::icon("close"));
        x->setIconSize({14, 14});
        x->setFixedSize(24, 24);
        connect(x, &QToolButton::clicked, this, [this, d = m_docs[i].doc.get()] {
            for (int k = 0; k < int(m_docs.size()); ++k)
                if (m_docs[k].doc.get() == d)
                    return closeTab(k);
        });
        m_tabs->setTabButton(i, QTabBar::RightSide, x);
    }
    if (m_cur >= 0)
        m_tabs->setCurrentIndex(m_cur);
}

void MainWindow::toast(const QString &t, int ms)
{
    m_toast->setText(t);
    m_toast->setMaximumWidth(std::max(300, centralWidget()->width() - 120));
    m_toast->setMinimumWidth(std::min(m_toast->maximumWidth(), QFontMetrics(m_toast->font()).horizontalAdvance(t) + 48));
    m_toast->adjustSize();
    m_toast->move((centralWidget()->width() - m_toast->width()) / 2, centralWidget()->height() - m_toast->height() - 62);
    m_toast->show();
    m_toast->raise();
    m_toastTimer.start(ms);
}

// ================================================================ Dokumente

Document *MainWindow::current() const { return m_cur >= 0 && m_cur < int(m_docs.size()) ? m_docs[m_cur].doc.get() : nullptr; }

void MainWindow::showStart()
{
    m_canvas->finishEditing();
    if (Document *d = current(); d && d->hasUnsavedChanges())
        d->saveNow();
    m_start->refresh();
    m_stack->setCurrentIndex(0);
    m_toolbar->hide();
    m_bottom->hide();
    m_searchBtn->hide();
    m_home->setChecked(true);
    PopupPanel::closeCurrent();
    refreshSaveState();
}

void MainWindow::switchTo(int i)
{
    if (i < 0 || i >= int(m_docs.size()))
        return;
    PopupPanel::closeCurrent();
    const bool same = i == m_cur && m_canvas->document() == m_docs[i].doc.get();
    if (!same) {
        if (current() && m_canvas->document() == current()) {
            m_docs[m_cur].view = m_canvas->view();
            m_docs[m_cur].page = m_canvas->currentPage();
        }
        m_cur = i;
    }
    m_stack->setCurrentIndex(1);
    m_toolbar->show();
    m_bottom->show();
    m_searchBtn->show();
    m_home->setChecked(false);
    m_tabs->setCurrentIndex(i);
    if (!same) {
        m_canvas->setDocument(m_docs[i].doc.get());
        m_side->setDocument(m_docs[i].doc.get());
        if (m_docs[i].view.scale > 0)
            m_canvas->setView(m_docs[i].view);
    }
    m_docs[i].doc->checkExternalChange();
    m_canvas->setFocus();
    refreshPageInfo();
    refreshSaveState();
}

void MainWindow::addTab(std::unique_ptr<Document> doc)
{
    Document *d = doc.get();
    connect(d, &Document::saveStateChanged, this, &MainWindow::refreshSaveState);
    connect(d, &Document::undoChanged, this, &MainWindow::refreshSaveState);
    connect(d, &Document::structureChanged, this, &MainWindow::refreshPageInfo);
    connect(d, &Document::pathChanged, this, &MainWindow::refreshTabs);
    connect(d, &Document::notice, this, [this](const QString &t) { toast(t, 7000); });
    connect(d, &Document::saved, this, [this](const QString &p) {
        StartPage::addRecent(p);
        if (p.startsWith(paths::library() + "/"))
            m_sync->syncSoon();
    });
    m_docs.push_back({std::move(doc), {}, 0});
    // Startansicht immer auf Seitenbreite
    refreshTabs();
    switchTo(int(m_docs.size()) - 1);
    m_canvas->fitWidth();
    m_canvas->goToPage(0);
    emit opened(d);
}

void MainWindow::newNote(const PageState *tpl, int count)
{
    DocState st;
    PageState p;
    if (tpl) {
        p = *tpl;
    } else {
        p.blank = true;
        p.tpl = m_tools->newPage.tpl;
        NewPageSettings s = m_tools->newPage;
        if (s.paper == -2)
            s.paper = 0;
        p.size = s.sizePt();
    }
    for (int i = 0; i < std::max(1, count); ++i) {
        p.id = newPageId();
        st.pages << std::make_shared<const PageState>(p);
    }
    QString path;
    // Name darf auch mit noch nicht gespeicherten Notizen nicht kollidieren
    for (int k = 1;; ++k) {
        path = paths::freeName(m_start->targetFolder() + "/" + tr("Notiz %1").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm")) +
                               (k > 1 ? QStringLiteral(" (%1)").arg(k) : QString()) + ".pdf");
        if (std::none_of(m_docs.begin(), m_docs.end(), [&](const Tab &t) { return t.doc->path() == path; }))
            break;
    }
    addTab(std::make_unique<Document>(st, path));
    if (m_tools->tool() != Tool::Pen)
        m_tools->setTool(Tool::Pen);
}

void MainWindow::loadAsync(const QString &path, const QString &password, const std::function<void(std::shared_ptr<PdfSource>, int, QString)> &done)
{
    QPointer<MainWindow> self(this);
    QThreadPool::globalInstance()->start([=] {
        PdfSource::Status st = PdfSource::Broken;
        QString err;
        std::shared_ptr<PdfSource> src;
        QFile f(path);
        if (f.open(QIODevice::ReadOnly))
            src = PdfSource::open(f.readAll(), password, &st, &err);
        else
            err = f.errorString();
        QMetaObject::invokeMethod(qApp, [=] {
            if (self)
                done(src, int(st), err);
        });
    });
}

void MainWindow::openPath(const QString &pathIn)
{
    if (pathIn.isEmpty())
        return;
    const QString path = QFileInfo(pathIn).absoluteFilePath();
    for (int i = 0; i < int(m_docs.size()); ++i)
        if (m_docs[i].doc->path() == path)
            return switchTo(i);
    if (QFileInfo(path).size() > 5 << 20)
        toast(tr("Öffne %1 …").arg(QFileInfo(path).fileName()), 20000);
    loadAsync(path, {}, [=, this](std::shared_ptr<PdfSource> s, int st, const QString &e) { openFinished(path, s, st, e); });
}

void MainWindow::openFinished(const QString &path, const std::shared_ptr<PdfSource> &src, int status, const QString &err)
{
    m_toast->hide();
    if (status == PdfSource::NeedsPassword) {
        bool ok = false;
        const QString pw = QInputDialog::getText(this, tr("Geschützte PDF"), tr("Passwort für %1:").arg(QFileInfo(path).fileName()), QLineEdit::Password, {}, &ok);
        if (ok)
            loadAsync(path, pw, [=, this](std::shared_ptr<PdfSource> s, int st, const QString &e) { openFinished(path, s, st, e); });
        return;
    }
    if (!src) {
        toast(tr("%1 lässt sich nicht öffnen. %2").arg(QFileInfo(path).fileName(), err), 6000);
        return;
    }
    for (int i = 0; i < int(m_docs.size()); ++i) // doppelt angetippt
        if (m_docs[i].doc->path() == path)
            return switchTo(i);
    StartPage::addRecent(path);
    addTab(std::make_unique<Document>(PdfSource::stateFor(src), path));
}

void MainWindow::closeTab(int i)
{
    if (i < 0 || i >= int(m_docs.size()))
        return;
    m_canvas->finishEditing();
    Document *d = m_docs[i].doc.get();
    if (!d->saveNow()) {
        const auto a = QMessageBox::warning(this, tr("Nicht gespeichert"),
                                            tr("%1 konnte nicht gespeichert werden:\n%2\n\nEine Sicherung liegt in\n%3\n\nTrotzdem schließen?")
                                                .arg(d->title(), d->saveError(), paths::recovery()),
                                            QMessageBox::Close | QMessageBox::Cancel, QMessageBox::Cancel);
        if (a != QMessageBox::Close)
            return;
    }
    const bool wasCurrent = i == m_cur;
    if (wasCurrent) {
        m_canvas->setDocument(nullptr);
        m_side->setDocument(nullptr);
    }
    m_docs.erase(m_docs.begin() + i);
    if (wasCurrent)
        m_cur = -1;
    else if (m_cur > i)
        --m_cur;
    refreshTabs();
    if (wasCurrent) {
        if (m_docs.empty() || m_stack->currentIndex() == 0)
            showStart();
        else
            switchTo(std::min(i, int(m_docs.size()) - 1));
    }
}

bool MainWindow::closeAll()
{
    m_canvas->finishEditing();
    QStringList open, failed;
    for (Tab &t : m_docs) {
        if (!t.doc->saveNow())
            failed << t.doc->title();
        if (QFileInfo::exists(t.doc->path()))
            open << t.doc->path();
    }
    if (!failed.isEmpty() &&
        QMessageBox::warning(this, tr("Nicht gespeichert"),
                             tr("Nicht gespeichert: %1\nSicherungen liegen in %2\n\nTrotzdem beenden?").arg(failed.join(", "), paths::recovery()),
                             QMessageBox::Close | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Close)
        return false;
    QSettings().setValue("session", open);
    QSettings().setValue("session/current", m_stack->currentIndex() == 1 ? m_cur : -1);
    return true;
}

void MainWindow::restoreSession()
{
    for (const QString &p : QSettings().value("session").toStringList())
        if (QFileInfo::exists(p))
            openPath(p);
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    QSettings().setValue("geometry", saveGeometry());
    if (closeAll())
        e->accept();
    else
        e->ignore();
}

// ================================================================ Befehle

void MainWindow::trigger(const QString &a)
{
    Document *d = current();
    if (a == "fullscreen") return toggleFullscreen();
    if (!d || m_stack->currentIndex() == 0) return;
    if (a == "undo") { m_canvas->finishEditing(); d->undo(); }
    else if (a == "redo") d->redo();
    else if (a == "eraser") m_tools->setTool(m_tools->tool() == Tool::Eraser ? Tool::Pen : Tool::Eraser);
    else if (a == "select") m_tools->setTool(Tool::Select);
    else if (a == "hand") m_tools->setTool(Tool::Hand);
    else if (a == "text") m_tools->setTool(Tool::Text);
    else if (a == "shape") m_tools->setTool(Tool::Shape);
    else if (a == "mark") m_tools->setTool(Tool::TextMark);
    else if (a == "snip") m_tools->setTool(Tool::Snip);
    else if (a == "addpage") quickAddPage(false);
    else if (a == "extend") m_extendPanel->popup(m_extendBtn);
    else if (a == "table") m_tablePanel->popup(m_extendBtn);
    else if (a == "image") insertImageDialog();
    else if (a == "paste") m_canvas->paste();
    else if (a == "fit") m_canvas->fitWidth();
    else if (a == "search") {
        m_sideBtn->setChecked(true);
        m_side->show();
        m_side->showSearch();
    }
}

QString MainWindow::askOpenPdf(const QString &title)
{
    QSettings s;
    const QString cloud = findPCloudDrive();
    const QString f = QFileDialog::getOpenFileName(this, title, s.value("lastDir", cloud.isEmpty() ? QDir::homePath() : cloud).toString(), tr("PDF (*.pdf *.PDF)"));
    if (!f.isEmpty())
        s.setValue("lastDir", QFileInfo(f).path());
    return f;
}

void MainWindow::openDialog() { openPath(askOpenPdf(tr("PDF öffnen"))); }

QVector<int> MainWindow::targetPages() const
{
    const QVector<int> s = m_side->selectedPages();
    return s.isEmpty() ? QVector<int>{m_canvas->currentPage()} : s;
}

void MainWindow::addPages(const PageState &tpl, int count, int where)
{
    Document *d = current();
    if (!d)
        return;
    QVector<PagePtr> l;
    for (int i = 0; i < count; ++i) {
        PageState p = tpl;
        p.id = newPageId();
        l << std::make_shared<const PageState>(std::move(p));
    }
    const int cur = m_canvas->currentPage();
    const int at = where == PagePanel::Before ? cur : where == PagePanel::After ? cur + 1 : d->pageCount();
    d->insertPages(at, l);
    m_canvas->goToPage(at);
}

void MainWindow::quickAddPage(bool atEnd)
{
    // Ein Tipp genügt: gleiche Vorlage wie zuletzt; hinter einer eigenen Seite einfach dieselbe noch einmal
    Document *d = current();
    if (!d)
        return;
    const PageState &ref = d->page(atEnd ? d->pageCount() - 1 : m_canvas->currentPage());
    PageState p;
    p.blank = true;
    if (ref.blank) {
        p.tpl = ref.tpl;
        p.size = ref.size;
    } else {
        p.tpl = m_tools->newPage.tpl;
        p.size = m_tools->newPage.paper == -2 ? ref.size : m_tools->newPage.sizePt();
    }
    addPages(p, 1, atEnd ? PagePanel::End : PagePanel::After);
}

QVector<int> MainWindow::scopePages(int scope) const
{
    QVector<int> r;
    if (scope == ExtendPanel::ThisPage)
        return targetPages();
    for (int i = scope == ExtendPanel::FromHere ? m_canvas->currentPage() : 0; i < current()->pageCount(); ++i)
        r << i;
    return r;
}

void MainWindow::extend(int side, double f, const Template &t, int scope)
{
    Document *d = current();
    if (!d)
        return;
    DocState n = d->state();
    for (int i : scopePages(scope)) {
        PageState p = *n.pages[i];
        p.ext.tpl = t;
        double &v = side == 0 ? p.ext.r : side == 1 ? p.ext.l : side == 2 ? p.ext.b : p.ext.t;
        v = (side < 2 ? p.size.width() : p.size.height()) * f;
        n.pages[i] = std::make_shared<const PageState>(std::move(p));
    }
    const int page = m_canvas->currentPage();
    d->apply(std::move(n));
    m_canvas->fitWidth();
    m_canvas->goToPage(page);
}

void MainWindow::removeExtension(int scope)
{
    Document *d = current();
    if (!d)
        return;
    QVector<int> pages;
    bool notes = false;
    for (int i : scopePages(scope)) {
        const PageState &p = d->page(i);
        if (!p.ext.any())
            continue;
        pages << i;
        for (const ItemPtr &it : p.items)
            notes |= !p.baseRect().adjusted(-4, -4, 4, 4).contains(it->bounds.center());
    }
    if (pages.isEmpty())
        return toast(tr("Hier gibt es keinen zusätzlichen Notizplatz."));
    d->setExtension(pages, {});
    m_canvas->fitWidth();
    if (notes)
        toast(tr("Notizen auf dem entfernten Platz sind jetzt verdeckt. Mit „Rückgängig“ ist alles wieder da."), 7000);
}

void MainWindow::insertImageDialog()
{
    if (!current())
        return;
    QSettings s;
    const QString f = QFileDialog::getOpenFileName(this, tr("Bild einfügen"), s.value("lastImageDir", QDir::homePath()).toString(),
                                                   tr("Bilder (*.png *.jpg *.jpeg *.webp *.gif *.bmp *.svg)"));
    if (f.isEmpty())
        return;
    s.setValue("lastImageDir", QFileInfo(f).path());
    QFile file(f);
    if (!file.open(QIODevice::ReadOnly) || !m_canvas->insertImage(file.readAll()))
        toast(tr("Das Bild lässt sich nicht öffnen."));
}

void MainWindow::insertPdfPages(const QString &file, int at)
{
    if (file.isEmpty() || !current())
        return;
    QPointer<Document> d = current();
    loadAsync(file, {}, [=, this](std::shared_ptr<PdfSource> s, int, const QString &err) {
        if (!s || !d)
            return toast(tr("Einfügen nicht möglich. %1").arg(err));
        d->insertPages(at, PdfSource::stateFor(s).pages);
        if (current() == d)
            m_canvas->goToPage(at);
    });
}

void MainWindow::insertPdfObjectDialog()
{
    const QString f = askOpenPdf(tr("PDF als Objekt einfügen"));
    if (f.isEmpty() || !current())
        return;
    loadAsync(f, {}, [this](std::shared_ptr<PdfSource> s, int, const QString &err) {
        if (!s || !current())
            return toast(tr("Einfügen nicht möglich. %1").arg(err));
        int page = 1;
        if (s->pageCount() > 1) {
            bool ok = false;
            page = QInputDialog::getInt(this, tr("PDF einfügen"), tr("Welche Seite (1 bis %1)?").arg(s->pageCount()), 1, 1, s->pageCount(), 1, &ok);
            if (!ok)
                return;
        }
        // Enthält die Seite Notizen, werden sie für das Objekt fest eingerechnet
        if (!s->info(page - 1).items.isEmpty() || s->info(page - 1).ext.any()) {
            WriteOptions o;
            o.flattenAll = true;
            if (const auto flat = PdfSource::open(writePdf(PdfSource::stateFor(s), o)))
                s = flat;
        }
        m_canvas->insertPdfObject(s, page - 1);
    });
}

void MainWindow::insertTable(int rows, int cols)
{
    if (!current())
        return;
    Item it;
    it.type = ItemType::Table;
    it.color = m_tools->shapeColor;
    it.width = 1;
    it.fontSize = 11;
    for (int i = 0; i < rows; ++i)
        it.rows << 1.0 / rows;
    for (int i = 0; i < cols; ++i)
        it.cols << 1.0 / cols;
    for (int i = 0; i < rows * cols; ++i)
        it.cells << QString();
    m_canvas->placeItem(it, QSizeF(std::min(460.0, 100.0 * cols), 30.0 * rows));
}

void MainWindow::flatten(bool all)
{
    Document *d = current();
    if (!d)
        return;
    m_canvas->clearSelection();
    QVector<int> p = targetPages();
    if (all) {
        p.clear();
        for (int i = 0; i < d->pageCount(); ++i)
            p << i;
    }
    p.removeIf([d](int i) { return d->page(i).items.isEmpty(); });
    if (p.isEmpty())
        return toast(tr("Hier gibt es keine Notizen zum Flatten."));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString err;
    const bool ok = d->flatten(p, &err);
    QApplication::restoreOverrideCursor();
    toast(ok ? tr("Geflattet: %n Seite(n). Rückgängig geht, solange die Datei offen ist.", nullptr, int(p.size())) : tr("Flatten fehlgeschlagen: %1").arg(err), 6000);
}

void MainWindow::exportPdf(bool flat)
{
    Document *d = current();
    if (!d)
        return;
    m_canvas->finishEditing();
    const QString f = QFileDialog::getSaveFileName(this, flat ? tr("Geflattete PDF exportieren") : tr("Kopie speichern"),
                                                   QFileInfo(d->path()).path() + "/" + d->title() + (flat ? tr(" (flach)") : tr(" (Kopie)")) + ".pdf", "PDF (*.pdf)");
    if (f.isEmpty())
        return;
    if (f == d->path())
        return toast(tr("Bitte einen anderen Namen wählen, damit deine bearbeitbare Fassung erhalten bleibt."), 6000);
    const DocState st = d->state();
    QPointer<MainWindow> self(this);
    toast(tr("Exportiere …"), 60000);
    QThreadPool::globalInstance()->start([=] {
        WriteOptions o;
        o.flattenAll = flat;
        QString err;
        const QByteArray b = writePdf(st, o, &err);
        const bool ok = !b.isEmpty() && paths::writeAtomically(f, b, &err);
        QMetaObject::invokeMethod(qApp, [=] {
            if (self)
                self->toast(ok ? tr("Gespeichert: %1").arg(QFileInfo(f).fileName()) : tr("Export fehlgeschlagen: %1").arg(err), 5000);
        });
    });
}

void MainWindow::exportImages()
{
    Document *d = current();
    if (!d)
        return;
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Seiten als Bilder speichern in"), QFileInfo(d->path()).path());
    if (dir.isEmpty())
        return;
    const QVector<int> pages = targetPages();
    int n = 0;
    for (int i : pages)
        n += TileRenderer::renderPage(d->page(i), 200 / 72.0).save(paths::freeName(QStringLiteral("%1/%2 Seite %3.png").arg(dir, d->title()).arg(i + 1)));
    toast(tr("%n Bild(er) gespeichert", nullptr, n));
}

void MainWindow::printDocument()
{
    Document *d = current();
    if (!d)
        return;
    QPrinter pr(QPrinter::HighResolution);
    pr.setDocName(d->title());
    pr.setFullPage(true);
    pr.setPageSize(QPageSize(QPageSize::A4));
    QPrintDialog dlg(&pr, this);
    dlg.setMinMax(1, d->pageCount());
    if (dlg.exec() != QDialog::Accepted)
        return;
    const bool range = pr.printRange() == QPrinter::PageRange;
    const int a = range ? std::max(1, pr.fromPage()) : 1, b = range ? pr.toPage() : d->pageCount();
    QPainter p;
    for (int i = a - 1; i < std::min(b, d->pageCount()); ++i) {
        const QSizeF s = d->page(i).rect().size();
        pr.setPageOrientation(s.width() > s.height() ? QPageLayout::Landscape : QPageLayout::Portrait);
        if (i == a - 1 ? !p.begin(&pr) : !pr.newPage())
            break;
        const QRectF full = pr.pageLayout().fullRectPixels(pr.resolution());
        const QImage img = TileRenderer::renderPage(d->page(i), 300 / 72.0);
        const QSizeF t = QSizeF(img.size()).scaled(full.size(), Qt::KeepAspectRatio);
        p.drawImage(QRectF(QPointF((full.width() - t.width()) / 2, (full.height() - t.height()) / 2), t), img);
    }
    p.end();
}

void MainWindow::renameDialog()
{
    Document *d = current();
    if (!d)
        return;
    bool ok = false;
    const QString n = QInputDialog::getText(this, tr("Umbenennen"), tr("Name der Notiz:"), QLineEdit::Normal, d->title(), &ok);
    if (!ok)
        return;
    const QString old = d->path();
    QString err;
    if (!d->rename(n, &err))
        toast(err);
    else
        StartPage::replaceRecent(old, d->path());
}

void MainWindow::openSettings()
{
    SettingsDialog s(m_tools, m_sync, this);
    connect(&s, &SettingsDialog::darkChanged, this, &MainWindow::setDark);
    connect(&s, &SettingsDialog::wheelVisible, m_wheel, &QWidget::setVisible);
    connect(&s, &SettingsDialog::libraryChanged, m_start, &StartPage::refresh);
    s.exec();
    m_start->refresh();
}

void MainWindow::mainMenu()
{
    auto *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    const bool doc = m_stack->currentIndex() == 1 && current();
    m->addAction(theme::icon("plus"), tr("Neue Notiz"), this, [this] { newNote(); });
    m->addAction(theme::icon("folder"), tr("PDF öffnen …"), this, &MainWindow::openDialog);
    if (doc) {
        m->addAction(theme::icon("edit"), tr("Umbenennen …"), this, &MainWindow::renameDialog);
        m->addSeparator();
        m->addAction(theme::icon("flatten"), tr("Diese Seite flatten"), this, [this] { flatten(false); });
        m->addAction(theme::icon("flatten"), tr("Alles flatten"), this, [this] { flatten(true); });
        m->addSeparator();
        m->addAction(theme::icon("share"), tr("Geflattete PDF exportieren …"), this, [this] { exportPdf(true); });
        m->addAction(theme::icon("save"), tr("Kopie speichern …"), this, [this] { exportPdf(false); });
        m->addAction(theme::icon("image"), tr("Seite als Bild …"), this, &MainWindow::exportImages);
        m->addAction(theme::icon("print"), tr("Drucken …"), this, &MainWindow::printDocument);
    }
    m->addSeparator();
    m->addAction(theme::icon("moon"), theme::dark() ? tr("Helle Oberfläche") : tr("Dunkle Oberfläche"), this, [this] { setDark(!theme::dark()); });
    m->addAction(theme::icon("settings"), tr("Einstellungen …"), this, &MainWindow::openSettings);
    m->addAction(theme::icon("close"), tr("Beenden"), this, &QWidget::close);
    m->popup(m_menuBtn->mapToGlobal(QPoint(m_menuBtn->width() - m->sizeHint().width(), m_menuBtn->height() + 4)));
}

void MainWindow::pageMenu(const QPoint &g)
{
    Document *d = current();
    if (!d)
        return;
    const QVector<int> p = targetPages();
    auto *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    QMenu *t = m->addMenu(theme::icon("addpage"), tr("Papier ändern"));
    const bool blank = std::any_of(p.begin(), p.end(), [d](int i) { return d->page(i).blank; });
    t->setEnabled(blank);
    for (int k = 0; k < Template::Count; ++k)
        t->addAction(Template::name(Template::Kind(k)), this, [=] {
            Template x;
            x.kind = Template::Kind(k);
            d->setTemplate(p, x);
        });
    m->addAction(theme::icon("pdf"), tr("PDF-Seiten danach einfügen …"), this, [=, this] { insertPdfPages(askOpenPdf(tr("PDF-Seiten einfügen")), p.last() + 1); });
    m->addAction(theme::icon("sidenote"), tr("Notizplatz …"), this, [this] { m_extendPanel->popup(m_extendBtn); });
    m->addSeparator();
    m->addAction(theme::icon("duplicate"), tr("Duplizieren"), this, [=] { d->duplicatePages(p); });
    m->addAction(theme::icon("rotate"), tr("Nach rechts drehen"), this, [=] { d->rotatePages(p, 90); });
    m->addAction(theme::icon("undo"), tr("Nach links drehen"), this, [=] { d->rotatePages(p, 270); });
    m->addAction(theme::icon("flatten"), tr("Flatten"), this, [this] { flatten(false); });
    m->addSeparator();
    QAction *del = m->addAction(theme::icon("trash"), tr("Löschen"), this, [=] { d->removePages(p); });
    del->setEnabled(p.size() < d->pageCount());
    m->popup(g);
}

void MainWindow::contextMenu(const QPoint &pos)
{
    if (!current())
        return;
    auto *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    const bool sel = m_canvas->hasSelection();
    const auto add = [&](const QString &ic, const QString &t, bool on, const std::function<void()> &f) {
        m->addAction(theme::icon(ic), t, this, f)->setEnabled(on);
    };
    add("copy", tr("Kopieren"), sel, [this] { m_canvas->copySelection(); });
    add("snip", tr("Ausschneiden"), sel, [this] { m_canvas->cutSelection(); });
    add("save", tr("Einfügen"), true, [this] { m_canvas->paste(); });
    add("duplicate", tr("Duplizieren"), sel, [this] { m_canvas->duplicateSelection(); });
    add("trash", tr("Löschen"), sel, [this] { m_canvas->deleteSelection(); });
    m->addSeparator();
    add("select", tr("Alles auf der Seite auswählen"), true, [this] { m_canvas->selectAll(); });
    add("addpage", tr("Seite danach einfügen"), true, [this] { quickAddPage(false); });
    m->popup(m_canvas->mapToGlobal(pos));
}

void MainWindow::setDark(bool on)
{
    theme::setDark(on);
    m_canvas->setDark(on);
    refreshTools();
    refreshTabs();
    refreshSaveState();
    update();
}

void MainWindow::toggleFullscreen()
{
    if (isFullScreen())
        showNormal();
    else
        showFullScreen();
}

// ================================================================ Ereignisse

void MainWindow::resizeEvent(QResizeEvent *e)
{
    QMainWindow::resizeEvent(e);
    PopupPanel::closeCurrent();
    // Auf schmalen Fenstern (Hochformat) die Seitenleiste einklappen
    if (e->oldSize().width() > 0 && e->size().width() < 900 && e->oldSize().width() >= 900 && m_side->isVisible()) {
        m_side->hide();
        m_sideBtn->setChecked(false);
    }
}

void MainWindow::changeEvent(QEvent *e)
{
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::ActivationChange && isActiveWindow()) {
        for (Tab &t : m_docs)
            t.doc->checkExternalChange();
        m_sync->syncSoon();
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *e)
{
    for (const QUrl &u : e->mimeData()->urls()) {
        const QString f = u.toLocalFile();
        if (f.endsWith(".pdf", Qt::CaseInsensitive)) {
            openPath(f);
        } else if (current() && m_stack->currentIndex() == 1) {
            QFile file(f);
            if (file.open(QIODevice::ReadOnly))
                m_canvas->insertImage(file.readAll());
        }
    }
    e->acceptProposedAction();
}

bool MainWindow::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_stage && e->type() == QEvent::Resize) {
        m_wheel->keepInside();
        return false;
    }
    if (e->type() == QEvent::TabletLeaveProximity)
        m_canvas->penLeft();
    // Handballen auf Knöpfen: Berührungen ignorieren, solange der Stift schreibt
    if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonDblClick) {
        auto *m = static_cast<QMouseEvent *>(e);
        if (m->pointingDevice() && m->pointingDevice()->type() == QInputDevice::DeviceType::TouchScreen && Canvas::penActive())
            return true;
    }
    return QMainWindow::eventFilter(o, e);
}
