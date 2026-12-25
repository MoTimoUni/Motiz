#include "MainWindow.h"

#include "Keyboard.h"
#include "Theme.h"
#include "Updater.h"
#ifdef Q_OS_WASM
#include "web/Web.h"
#endif
#include "core/Platform.h"
#include "pdf/Handout.h"
#include "pdf/PdfWriter.h"
#include "pdf/Toc.h"

#include <QApplication>
#include <QBuffer>
#include <QCloseEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QPainter>
#include <QPrintDialog>
#include <QPrinter>
#include <QSettings>
#include <QShortcut>
#include <QStackedWidget>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>
#include <QVersionNumber>

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), m_tools(new ToolState(this)), m_sync(new SyncService(this)), m_updater(new Updater(this))
{
    setWindowTitle("Motiz");
    setAcceptDrops(true);
    resize(1280, 860);
    setMinimumSize(560, 460);

    auto *root = new QWidget;
    root->setObjectName("root");
    setCentralWidget(root);
    auto *v = new QVBoxLayout(root);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    m_canvas = new Canvas(m_tools);
    m_side = new Sidebar(m_canvas);
    m_start = new StartPage;
    m_header = new HeaderBar;
    m_header->setFixedHeight(60);
    connect(m_header, &HeaderBar::doubleTapped, this, &MainWindow::toggleMaximized);
    v->addWidget(m_header);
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

    m_penPanel = new PenPanel(m_tools, root);
    m_pagePanel = new PagePanel(m_tools, root);
    m_extendPanel = new ExtendPanel(root);
    m_paperPanel = new PaperPanel(root);
    m_stretch = new Stretcher(m_canvas);
    m_tablePanel = new TablePanel(root);
    m_jump = new JumpPanel(m_canvas, root);
    m_zoom = new ZoomPanel(m_canvas, root);

    auto *hl = new QHBoxLayout(m_header);
    hl->setContentsMargins(4, 0, 4, 0);
    hl->setSpacing(0);
    buildHeader(hl);
    buildDock();
    buildPill();
    m_wheel = new QuickWheel(m_tools, m_stage);
    m_wheel->setVisible(QSettings().value("wheel/visible", true).toBool());
    m_selBar = new SelectionBar(m_canvas, m_stage, root);
    // Ausgang aus dem Vollbild
    m_leave = new IconButton("fullexit", tr("Vollbild beenden"), m_stage);
    m_leave->setSize(56, 26);
    m_leave->setObjectName("btn-leave");
    m_leave->setBacked(true);
    connect(m_leave, &QAbstractButton::clicked, this, [this] { setFocusMode(false); });
    m_leave->hide();
    m_overview = new Overview(m_canvas, root);
    m_toast = new Toast(root);
    m_keys = new Keyboard(root);
    m_edges = new FrameEdges(root);
    m_stage->installEventFilter(this);
    root->installEventFilter(this);
    showSide(QSettings().value("sidebar", true).toBool());

    // --- Verbindungen
    connect(m_tools, &ToolState::toolChanged, this, &MainWindow::refreshTools);
    connect(m_tools, &ToolState::stateChanged, this, &MainWindow::refreshTools);
    connect(m_canvas, &Canvas::viewChanged, this, &MainWindow::refreshPageInfo);
    connect(m_canvas, &Canvas::currentPageChanged, this, &MainWindow::refreshPageInfo);
    connect(m_canvas, &Canvas::addPageRequested, this, [this] { quickAddPage(true); });
    connect(m_canvas, &Canvas::message, this, [this](const QString &t) { toast(t); });
    connect(m_canvas, &Canvas::fingerOnlyScrolls, this, [this] {
        // Ohne Stift wirkt es sonst, als ließe sich nicht schreiben
        const int n = QSettings().value("hint/finger").toInt();
        if (n >= 2 || m_tools->fingerDraws)
            return;
        QSettings().setValue("hint/finger", n + 1);
        m_toast->say(tr("Der Finger verschiebt das Papier. Ohne Stift schreiben?"), 7000, tr("Mit dem Finger schreiben"), [this] {
            m_tools->fingerDraws = true;
            m_tools->changed();
            toast(tr("Der Finger schreibt jetzt, zwei Finger verschieben. Ändern: Einstellungen, Schreiben."), 5000);
        });
    });
    connect(m_canvas, &Canvas::textCopied, this, [this](const QString &t) { toast(tr("Kopiert: %1").arg(t.simplified().left(60))); });
    connect(m_canvas, &Canvas::contextMenuRequested, this, &MainWindow::contextMenu);
    connect(m_canvas, &Canvas::filesPasted, this, [this](const QStringList &f) { takeFiles(f, {}, true); });
    connect(m_wheel, &QuickWheel::triggered, this, &MainWindow::trigger);
    connect(m_wheel, &QuickWheel::editPen, this, [this](int i, const QPoint &g) {
        m_tools->selectPen(i);
        m_penPanel->edit(i);
        m_penPanel->popupAt(centralWidget()->mapFromGlobal(g));
    });
    connect(m_side, &Sidebar::addPage, this, &MainWindow::showPagePanel);
    connect(m_side, &Sidebar::pageMenu, this, &MainWindow::pageMenu);
    connect(m_side, &Sidebar::removePages, this, &MainWindow::removePages);
    connect(m_side, &Sidebar::overview, this, &MainWindow::showOverview);
    connect(m_overview, &Overview::addPage, this, &MainWindow::showPagePanel);
    connect(m_overview, &Overview::pageMenu, this, &MainWindow::pageMenu);
    connect(m_overview, &Overview::removePages, this, &MainWindow::removePages);
    connect(m_jump, &JumpPanel::overview, this, &MainWindow::showOverview);
    connect(m_jump, &JumpPanel::marks, this, &MainWindow::marksMenu);
    connect(m_pagePanel, &PagePanel::add, this, [this](const PageState &p, int n, int where) {
        if (inDocument())
            addPages(p, n, where);
        else
            newNote(&p, n);
    });
    connect(m_extendPanel, &ExtendPanel::apply, this, &MainWindow::extend);
    connect(m_paperPanel, &PaperPanel::changed, this, &MainWindow::setPaper);
    connect(m_paperPanel, &PaperPanel::started, this, [this] { if (current()) current()->beginGesture(); });
    connect(m_paperPanel, &PaperPanel::finished, this, [this] { if (current()) current()->endGesture(); });
    connect(m_extendPanel, &ExtendPanel::removeAll, this, &MainWindow::removeExtension);
    connect(m_extendPanel, &ExtendPanel::stretch, this, &MainWindow::startStretch);
    connect(m_stretch, &Stretcher::stretched, this, [this](int side, double f, const Template &t) {
        QVector<int> pages;
        for (const quint64 id : std::as_const(m_stretchPages))
            if (const int i = current() ? current()->indexOf(id) : -1; i >= 0)
                pages << i;
        setSpace(pages, side, f, t);
        if (f > 0)
            m_extendPanel->setSize(f * 100);
    });
    // Wer ein Werkzeug nimmt oder woanders hingeht, ist mit dem Ziehen fertig
    connect(m_tools, &ToolState::toolChanged, m_stretch, &Stretcher::finish);
    connect(m_tools, &ToolState::stateChanged, m_stretch, &Stretcher::finish);
    connect(m_stack, &QStackedWidget::currentChanged, m_stretch, &Stretcher::finish);
    connect(m_tablePanel, &TablePanel::chosen, this, &MainWindow::insertTable);
    connect(m_start, &StartPage::newNote, this, [this](int paper) {
        m_tools->newPage.tpl.kind = Template::Kind(paper);
        m_tools->newPage.tpl.spacing = 0;
        m_tools->changed();
        newNote();
    });
    connect(m_start, &StartPage::newEndless, this, [this] { newEndless(); });
    connect(m_start, &StartPage::newNoteWithTemplate, this, [this](QWidget *a) {
        m_pagePanel->prepare(true);
        m_pagePanel->popup(a);
    });
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState s) {
        if (s == Qt::ApplicationActive)
            return;
        // Wer zum Dateimanager wechselt, soll dort schon alles finden, auch Text aus einem offenen Feld
        m_canvas->storeEditing();
        for (Tab &t : m_docs)
            t.doc->flush();
    });
    connect(m_start, &StartPage::openPdf, this, &MainWindow::openDialog);
    connect(m_start, &StartPage::openFile, this, &MainWindow::openPath);
    connect(m_start, &StartPage::openHit, this, [this](const QString &path, int page, int nth, const QString &needle) {
        m_goal = {path, needle, page, nth};
        openPath(path);
    });
    connect(m_start, &StartPage::openSettings, this, [this](bool cloud) { openSettings(cloud ? Settings::Storage : Settings::Writing); });
    connect(m_start, &StartPage::message, this, [this](const QString &t) { toast(t); });
    connect(m_sync, &SyncService::stateChanged, this, [this] {
        refreshSaveState();
        if (m_sync->state() == SyncService::Idle)
            m_syncTold.clear();
        // Von selbst löst sich das nicht: einmal fragen. Fehlt nur die Verbindung, reicht die rote Wolke
        const SyncResult::Problem p = m_sync->last().problem;
        if (m_sync->state() != SyncService::Error || (p != SyncResult::Missing && p != SyncResult::Replaced) || m_syncTold == m_sync->message())
            return;
        m_syncTold = m_sync->message();
        m_toast->say(m_syncTold, 12000, tr("Lösen"), [this] { solveSync(); });
    });
    connect(m_sync, &SyncService::filesChanged, this, [this] {
        for (Tab &t : m_docs)
            t.doc->checkExternalChange();
        m_start->refresh();
    });
    connect(m_sync, &SyncService::conflicts, this, [this](const QStringList &f) {
        toast(tr("Auf zwei Geräten geändert. Beide Fassungen sind da: %1").arg(f.join(", ")), 9000);
    });
    connect(m_keys, &Keyboard::heightChanged, this, [this](int h) {
        placeAll();
        m_start->setKeyboard(h);
        PopupPanel::keyboardMoved();
        if (Sheet::active())
            Sheet::active()->place();
    });
    connect(m_updater, &Updater::ready, this, [this] {
#ifdef Q_OS_WIN
        m_toast->say(tr("Version %1 ist da. Sie wird beim Schließen eingespielt.").arg(m_updater->version()), 12000, tr("Jetzt neu starten"), [this] { m_updater->install(); });
#else
        m_toast->say(tr("Version %1 ist da.").arg(m_updater->version()), 12000, tr("Jetzt installieren"), [this] { m_updater->install(); });
#endif
    });
    connect(m_updater, &Updater::changed, this, [this] {
        if (m_updater->state() == Updater::Installing)
            toast(m_updater->message(), 120000);
        else if (m_updater->state() == Updater::Ready && m_updater->failed())
            toast(m_updater->message(), 8000);
    });
    connect(m_updater, &Updater::installed, this, &MainWindow::restartForUpdate, Qt::QueuedConnection);
    if (const QString last = QSettings().value("version").toString(); last != NB_VERSION) {
        QSettings().setValue("version", NB_VERSION);
        if (!last.isEmpty())
            QTimer::singleShot(1500, this, [this, renamed = QVersionNumber::fromString(last) < QVersionNumber(0, 5)] {
                toast(renamed ? tr("Notizblatt heißt jetzt Motiz. Deine Notizen liegen, wo sie waren.")
                              : tr("Motiz ist jetzt auf Version %1.").arg(NB_VERSION), renamed ? 9000 : 5000);
            });
    }
    m_updater->start();
#ifdef Q_OS_WASM
    web::Page page;
    page.hidden = [this] { // auf Tablets beendet der Browser den Tab später ohne weiteres Wort
        m_canvas->storeEditing();
        QStringList open;
        for (Tab &t : m_docs) {
            t.doc->flush();
            if (QFileInfo::exists(t.doc->path()))
                open << t.doc->path();
        }
        QSettings().setValue("session", open);
    };
    page.unsaved = [this] { return std::any_of(m_docs.begin(), m_docs.end(), [](const Tab &t) { return t.doc->hasUnsavedChanges(); }); };
    page.fullscreenChanged = [this] {
        if (m_focus && !web::isFullscreen())
            setFocusMode(false);
    };
    page.linksReady = [this] { askRelink(); };
    page.storeFailed = [this] { toast(tr("Der Browser konnte deine Notizen nicht sichern, vermutlich fehlt Platz. Lade sie herunter, bevor du Motiz schließt."), 15000); };
    page.writeFailed = [this](const QString &name, bool changed) {
        toast(changed ? tr("„%1“ wurde auf deinem Gerät von einem anderen Programm geändert und bleibt so. Deine Notizen sind im Browser gespeichert, du kannst sie herunterladen.").arg(name) : tr("„%1“ auf deinem Gerät lässt sich nicht mehr ändern. Deine Notizen sind im Browser gespeichert, du kannst sie herunterladen.").arg(name), 9000);
    };
    web::watch(page);
#endif
    qApp->installEventFilter(this); // nach dem Wischfilter, damit der Handballenschutz zuerst drankommt
    buildShortcuts();
    refreshTools();
    refreshSaveState();
    showStart();
    applyFrame();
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

void MainWindow::buildHeader(QHBoxLayout *l)
{
    const auto add = [&](const QString &icon, const QString &name, const std::function<void()> &f) {
        auto *b = new IconButton(icon, name);
        b->setSize(52);
        if (f) // eine leere Funktion zu verbinden, beendet beim Antippen das Programm
            connect(b, &QAbstractButton::clicked, this, f);
        l->addWidget(b);
        return b;
    };
    m_home = add("home", tr("Startseite"), [this] { showStart(); });
    // « und »: klappt die Leiste links ein und aus, neben dem Papier wie auf der Startseite
    m_sideBtn = add("collapse", tr("Leiste einklappen"), [this] {
        if (inDocument()) {
            showSide(!m_sideOpen);
            QSettings().setValue("sidebar", m_sideOpen);
        } else {
            m_start->setRailOpen(!m_start->railOpen());
            refreshSideButton();
        }
    });
    m_sideBtn->setObjectName("btn-sidebar");
    m_tabs = new TabStrip;
    l->addWidget(m_tabs, 1);
    connect(m_tabs, &TabStrip::activated, this, &MainWindow::switchTo);
    connect(m_tabs, &TabStrip::closeRequested, this, &MainWindow::closeTab);
    connect(m_tabs, &TabStrip::menuRequested, this, &MainWindow::tabMenu);
    auto *plus = add("plus", tr("Neu oder öffnen"), {});
    plus->setObjectName("btn-plus");
    connect(plus, &QAbstractButton::clicked, this, [this, plus] { newMenu(plus); });
    m_status = add("check", tr("Gespeichert"), [this] { statusMenu(); });
    m_status->setObjectName("btn-status");
    m_searchBtn = add("search", tr("Suchen"), [this] { trigger("search"); });
    m_focusBtn = add("fullscreen", tr("Vollbild"), [this] { setFocusMode(true); });
    m_menuBtn = add("more", tr("Menü"), [this] { mainMenu(); });
    m_menuBtn->setObjectName("btn-menu");
    // Fensterknöpfe, so breit wie ein Finger und bis in die Ecke
    l->addSpacing(10);
    m_winMin = add("winmin", tr("Fenster ablegen"), [this] { showMinimized(); });
    m_winMax = add("winrestore", tr("Fenster verkleinern"), [this] { toggleMaximized(); });
    m_winMax->setObjectName("btn-winmax");
    m_winClose = add("close", tr("Motiz schließen"), [this] { close(); });
    m_winClose->setObjectName("btn-winclose");
}

IconButton *MainWindow::toolButton(const QString &icon, const QString &name, Tool t, PopupPanel *panel)
{
    auto *b = new IconButton(icon, name);
    m_toolButtons.insert(int(t), b);
    // Erstes Antippen wählt das Werkzeug, erneutes oder langes öffnet seine Einstellungen
    connect(b, &QAbstractButton::clicked, this, [=, this] {
        if (m_tools->tool() == t && panel)
            panel->popup(b);
        else
            m_tools->setTool(t);
        refreshTools();
    });
    if (panel)
        connect(b, &TouchButton::held, this, [=, this] {
            m_tools->setTool(t);
            panel->popup(b);
        });
    return b;
}

void MainWindow::buildDock()
{
    QWidget *root = centralWidget();
    m_dock = new Dock(m_tools, m_stage);
    m_undo = m_dock->add(new IconButton("undo", tr("Zurück")));
    m_redo = m_dock->add(new IconButton("redo", tr("Vor")));
    connect(m_undo, &QAbstractButton::clicked, this, [this] { trigger("undo"); });
    connect(m_redo, &QAbstractButton::clicked, this, [this] { trigger("redo"); });
    m_dock->addLine();
    m_dock->add(toolButton("hand", tr("Schieben"), Tool::Hand, nullptr));
    m_dock->add(toolButton("select", tr("Auswahl"), Tool::Select, new SelectPanel(m_tools, root)));
    m_dock->add(toolButton("eraser", tr("Radierer"), Tool::Eraser, new EraserPanel(m_tools, root)));
    m_dock->addLine();
    m_dock->addTray();
    m_dock->addLine();
    m_dock->add(toolButton("shapes", tr("Formen"), Tool::Shape, new ShapePanel(m_tools, root)));
    m_dock->add(toolButton("text", tr("Text"), Tool::Text, new TextPanel(m_tools, root)));
    m_dock->add(toolButton("mark", tr("Marker"), Tool::TextMark, new MarkPanel(m_tools, root)));
    m_dock->addLine();
    m_insert = m_dock->add(new IconButton("addpage", tr("Einfügen")));
    m_insert->setObjectName("btn-insert");
    m_insert->setAccent(true);
    connect(m_insert, &QAbstractButton::clicked, this, &MainWindow::insertMenu);
    connect(m_dock->tray(), &PenTray::edit, this, [this](int i) {
        m_penPanel->edit(i);
        m_penPanel->popup(m_dock->tray(), m_dock->tray()->penRect(i));
    });
    connect(m_dock, &Dock::moved, this, &MainWindow::placeAll);
    connect(m_dock, &Dock::menuRequested, this, [this](QWidget *grip) {
        QVector<MenuItem> l;
        const QPair<const char *, QString> e[] = {{"docktop", tr("Oben")}, {"dockbottom", tr("Unten")}, {"dockleft", tr("Links")}, {"dockright", tr("Rechts")}};
        for (int i = 0; i < 4; ++i) {
            MenuItem m{e[i].first, e[i].second, [this, i] { m_dock->setEdge(Dock::Edge(i)); }};
            m.checked = m_dock->edge() == i;
            l << m;
        }
        MenuItem c{"text", tr("Beschriftung"), [this] { m_dock->setCaptions(!Dock::captions()); }};
        c.checked = Dock::captions();
        l << MenuItem{} << c;
        Menu::open(grip, l, tr("Werkzeugleiste"));
    });
}

void MainWindow::buildPill()
{
    m_pill = new Surface(m_stage, 25, 2);
    m_pill->setObjectName("pill");
    m_pill->setProperty("popupSide", 1);
    auto *l = new QHBoxLayout(m_pill);
    l->setContentsMargins(4, 3, 4, 3);
    l->setSpacing(0);
    const auto icon = [&](const QString &ic, const QString &name, const std::function<void()> &f) {
        auto *b = new IconButton(ic, name);
        b->setSize(52, 24);
        connect(b, &QAbstractButton::clicked, this, f);
        l->addWidget(b);
        return b;
    };
    const auto text = [&](const std::function<void()> &f, const char *name) {
        auto *b = new TextButton("0", TextButton::Plain);
        b->setHeightPx(52);
        b->setObjectName(name);
        b->setBare();
        connect(b, &QAbstractButton::clicked, this, f);
        l->addWidget(b);
        return b;
    };
    m_pageParts << icon("grid", tr("Seitenübersicht"), [this] { showOverview(); });
    m_pageParts << icon("left", tr("Vorige Seite"), [this] { m_canvas->goToPage(m_canvas->currentPage() - 1); });
    m_pageBtn = text([this] {
        m_jump->prepare();
        m_jump->popup(m_pageBtn);
    }, "pill-page");
    m_pageParts << m_pageBtn << icon("right", tr("Nächste Seite"), [this] { m_canvas->goToPage(m_canvas->currentPage() + 1); });
    m_fitAll = icon("fitall", tr("Alles zeigen"), [this] { m_canvas->showAll(); });
    m_fitAll->setObjectName("pill-all");
    m_fitAll->hide();
    m_zoomBtn = text([this] {
        if (endless())
            return placesMenu();
        m_zoom->prepare();
        m_zoom->popup(m_zoomBtn);
    }, "pill-zoom");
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
    key(QKeySequence(Qt::Key_Escape), [this] {
        if (PopupPanel::current())
            PopupPanel::closeCurrent();
        else if (m_overview->isVisible())
            m_overview->hide();
        else if (m_canvas->isCropping())
            m_canvas->endCrop();
        else if (m_canvas->hasSelection())
            m_canvas->clearSelection();
        else if (m_focus && !m_canvas->isEditing())
            setFocusMode(false);
    });
    key(QKeySequence::ZoomIn, [this] { m_canvas->zoomBy(1.2); });
    key(QKeySequence("Ctrl+="), [this] { m_canvas->zoomBy(1.2); });
    key(QKeySequence::ZoomOut, [this] { m_canvas->zoomBy(1 / 1.2); });
    key(QKeySequence("Ctrl+0"), [this] { m_canvas->fitWidth(); });
    key(QKeySequence(Qt::Key_PageDown), [this] { m_canvas->goToPage(m_canvas->currentPage() + 1); }, true);
    key(QKeySequence(Qt::Key_PageUp), [this] { m_canvas->goToPage(m_canvas->currentPage() - 1); }, true);
    key(QKeySequence("Ctrl+Home"), [this] { endless() ? m_canvas->flyTo(inf::Frame()) : m_canvas->goToPage(0); }, true);
    key(QKeySequence("Ctrl+End"), [this] { if (current()) m_canvas->goToPage(current()->pageCount() - 1); }, true);
    const QPair<const char *, Tool> tools[] = {{"P", Tool::Pen}, {"E", Tool::Eraser}, {"L", Tool::Select}, {"H", Tool::Hand},
                                               {"F", Tool::Shape}, {"T", Tool::Text}, {"M", Tool::TextMark}, {"A", Tool::Snip}};
    for (const auto &t : tools)
        key(QKeySequence(t.first), [this, x = t.second] {
            if (!endless() || (x != Tool::TextMark && x != Tool::Snip)) // die brauchen gedruckte Seiten
                m_tools->setTool(x);
        }, true);
    for (int i = 0; i < 9; ++i)
        key(QKeySequence(Qt::Key_1 + i), [this, i] { m_tools->selectPen(i); }, true);
}

// ================================================================ Anordnung

bool MainWindow::inDocument() const { return m_stack->currentIndex() == 1 && current(); }

void MainWindow::placeAll()
{
    if (!m_pill || !m_wheel || !m_keys)
        return;
    const QSize st = m_stage->size();
    const int keys = Keyboard::height();
    // Seitenfeld unten in der Mitte; liegt dort die Werkzeugleiste, wandert es nach oben
    m_pill->adjustSize();
    const bool up = m_dock->isVisibleTo(m_stage) && m_dock->edge() == Dock::Bottom;
    m_pill->setProperty("popupSide", up ? 0 : 1);
    m_pill->move((st.width() - m_pill->width()) / 2, up ? 10 : st.height() - m_pill->height() - 10);
    m_leave->resize(m_leave->sizeHint());
    // Ausgang in die erste Ecke, die Werkzeugleiste und Papier freilassen
    const QPoint far(st.width() - m_leave->width() - 12, st.height() - m_leave->height() - 12);
    for (const QPoint &c : {QPoint(far.x(), 12), QPoint(far.x(), far.y()), QPoint(12, 12), QPoint(12, far.y())}) {
        m_leave->move(c);
        if (!m_dock->geometry().adjusted(-6, -6, 6, 6).intersects(m_leave->geometry()))
            break;
    }
    QMargins in;
    if (!m_focus) {
        in = m_dock->reserve();
        const int ph = m_pill->height() + 20;
        up ? in.setTop(std::max(in.top(), ph)) : in.setBottom(std::max(in.bottom(), ph));
    } else {
        in = m_dock->reserve();
        in.setTop(std::max(in.top(), 12));
        in.setBottom(std::max(in.bottom(), 12));
    }
    in.setBottom(std::max(in.bottom(), keys + (keys ? 10 : 0)));
    m_canvas->setInsets(in);
    m_wheel->setAvoid(m_focus ? QVector<QRect>{m_leave->geometry(), m_dock->geometry()} : QVector<QRect>{m_dock->geometry(), m_pill->geometry()});
    m_toast->setBottom(std::max(keys, inDocument() && !m_focus && !up ? m_pill->height() + 10 : 0) + 18);
    m_overview->setGeometry(centralWidget()->rect());
}

void MainWindow::setFocusMode(bool on)
{
    if (m_focus == on || (on && !inDocument()))
        return;
    PopupPanel::closeCurrent();
    m_focus = on;
    if (on) {
        m_wasFull = fullNow();
        goFull(true);
    } else if (!m_wasFull && fullNow()) {
        toggleFullscreen();
    }
    m_header->setVisible(!on);
    m_side->setVisible(!on && (endless() ? m_seek : m_sideOpen));
    m_pill->setVisible(!on);
    m_leave->setVisible(on);
    m_leave->raise();
    centralWidget()->layout()->activate();
    placeAll();
    if (on)
        toast(tr("Vollbild. Der Knopf in der Ecke holt alles zurück."), 2600);
}

void MainWindow::applyFrame()
{
#ifdef Q_OS_WASM
    // Das Fenster gehört dem Browser
    for (IconButton *b : {m_winMin, m_winMax, m_winClose})
        b->hide();
    setWindowFlag(Qt::FramelessWindowHint);
    return;
#endif
    const bool own = frame::own();
    for (IconButton *b : {m_winMin, m_winMax, m_winClose})
        b->setVisible(own);
    if (bool(windowFlags() & Qt::FramelessWindowHint) != own) {
        const bool shown = isVisible();
        const Qt::WindowStates state = windowState();
        setWindowFlag(Qt::FramelessWindowHint, own); // blendet das Fenster aus
        if (shown) {
            setWindowState(state);
            show();
        }
    }
    refreshWindowButtons();
}

void MainWindow::toggleMaximized()
{
    if (isFullScreen() || !isMaximized())
        showMaximized();
    else
        showNormal();
}

void MainWindow::refreshWindowButtons()
{
    if (!m_edges)
        return;
    const bool big = isMaximized() && !isFullScreen();
    m_winMax->setIconName(big ? "winrestore" : "winmax");
    m_winMax->setName(big ? tr("Fenster verkleinern") : tr("Ganze Fläche"));
    m_edges->refresh();
}

bool MainWindow::fullNow() const
{
#ifdef Q_OS_WASM
    return web::isFullscreen();
#else
    return isFullScreen();
#endif
}

void MainWindow::toggleFullscreen() { goFull(!fullNow()); }

void MainWindow::goFull(bool on)
{
#ifdef Q_OS_WASM
    web::setFullscreen(on);
    return;
#endif
    if (on)
        showFullScreen();
    else if (QSettings().value("window/max", true).toBool())
        showMaximized();
    else
        showNormal();
}

void MainWindow::showOverview()
{
    if (!inDocument() || endless())
        return;
    m_canvas->finishEditing();
    m_overview->setGeometry(centralWidget()->rect());
    m_overview->open();
    m_toast->raise();
}

// ================================================================ Anzeigen auffrischen

void MainWindow::refreshTools()
{
    const Tool t = m_tools->tool();
    for (auto it = m_toolButtons.cbegin(); it != m_toolButtons.cend(); ++it)
        it.value()->setOn(int(t) == it.key());
    m_insert->setOn(t == Tool::Snip);
}

void MainWindow::refreshPageInfo()
{
    Document *d = current();
    const int n = d ? d->pageCount() : 0, p = m_canvas->currentPage();
    const QString page = n ? tr("%1 / %2").arg(p + 1).arg(n) : QString(), zoom = endless() ? m_canvas->zoomText() : tr("%1 %").arg(qRound(m_canvas->zoomPercent()));
    if (page != m_pageBtn->text() || zoom != m_zoomBtn->text()) {
        const bool wider = page.size() != m_pageBtn->text().size() || zoom.size() != m_zoomBtn->text().size();
        m_pageBtn->setText(page);
        m_zoomBtn->setText(zoom);
        if (wider)
            QTimer::singleShot(0, this, &MainWindow::placeAll);
    }
}

void MainWindow::refreshSaveState()
{
    Document *d = inDocument() ? current() : nullptr;
    const bool failed = d && d->saveState() == Document::Failed, busy = d && (d->saveState() == Document::Saving || d->saveState() == Document::Dirty);
    const SyncService::State s = m_sync->state();
    // Ein Knopf für beides: erst zählt das Speichern, dann der Abgleich
    m_status->setIconName(failed ? "warn" : busy ? "save" : s == SyncService::Error ? "cloudbad" : s == SyncService::NeedLogin ? "cloudoff" : s == SyncService::Running ? "sync" : s == SyncService::Idle ? "cloudok" : "check");
    m_status->setName(failed ? tr("Nicht gespeichert!") : busy ? tr("Speichert …") : s == SyncService::Off ? tr("Gespeichert") : m_sync->message());
    m_status->setAlert(failed || s == SyncService::Error);
    m_status->setVisible(d || s != SyncService::Off);
    const bool can = d && d->canUndo(), re = d && d->canRedo();
    m_undo->setEnabled(can);
    m_redo->setEnabled(re);
    m_wheel->setUndoState(can, re);
}

void MainWindow::refreshTabs()
{
    QStringList l;
    for (const Tab &t : m_docs)
        l << t.doc->title();
    m_tabs->setTabs(l, inDocument() ? m_cur : -1);
}

void MainWindow::toast(const QString &t, int ms) { m_toast->say(t, ms); }

void MainWindow::toastUndo(const QString &t)
{
    QPointer<Document> d = current();
    m_toast->say(t, 6000, tr("Rückgängig"), [this, d] {
        if (d && d == current())
            d->undo();
    });
}

// ================================================================ Dokumente

Document *MainWindow::current() const { return m_cur >= 0 && m_cur < int(m_docs.size()) ? m_docs[m_cur].doc.get() : nullptr; }

void MainWindow::showStart()
{
    m_canvas->finishEditing();
    if (Document *d = current(); d && d->hasUnsavedChanges())
        d->saveNow();
    setFocusMode(false);
    m_overview->hide();
    m_start->refresh();
    m_stack->setCurrentIndex(0);
    arrangeHeader();
    m_home->setOn(true);
    PopupPanel::closeCurrent();
    refreshTabs();
    refreshSaveState();
    placeAll();
}

void MainWindow::switchTo(int i)
{
    if (i < 0 || i >= int(m_docs.size()))
        return;
    PopupPanel::closeCurrent();
    m_overview->hide();
    const bool same = i == m_cur && m_canvas->document() == m_docs[i].doc.get();
    if (!same) {
        if (current() && m_canvas->document() == current()) {
            m_docs[m_cur].view = m_canvas->view();
            m_docs[m_cur].page = m_canvas->currentPage();
        }
        m_cur = i;
    }
    m_stack->setCurrentIndex(1);
    arrangeKind();
    m_home->setOn(false);
    refreshTabs();
    if (!same) {
        m_canvas->setDocument(m_docs[i].doc.get());
        m_side->setDocument(m_docs[i].doc.get());
        if (m_docs[i].view.scale > 0 && !endless()) // die endlose Fläche merkt sich ihre Stelle selbst
            m_canvas->setView(m_docs[i].view);
    }
    m_docs[i].doc->checkExternalChange();
    m_canvas->setFocus();
    refreshPageInfo();
    refreshSaveState();
    placeAll();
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
#ifdef Q_OS_WASM
        web::stored(p);
#endif
        if (sys::under(p, paths::library()))
            m_sync->syncSoon();
    });
    m_docs.push_back({std::move(doc), {}, 0});
    switchTo(int(m_docs.size()) - 1);
    // Startansicht immer auf Seitenbreite
    centralWidget()->layout()->activate();
    if (!d->endless()) { // dort geht es an der letzten Stelle weiter
        m_canvas->fitWidth();
        m_canvas->goToPage(0);
    }
#ifdef Q_OS_WASM
    askRelink();
#endif
    emit opened(d);
}

// Wohin mit den eigenen Notizen? Gilt danach für alle
void MainWindow::askLibrary(const std::function<void()> &then)
{
    const QString here = paths::library(), drive = findPCloudDrive();
    const bool synced = SyncConfig::load().mode != SyncConfig::Off;
    const auto take = [this, then, here](const QString &dir) {
        paths::setLibrary(dir);
        // Der voreingestellte Ordner entsteht schon beim Start. Bleibt er leer zurück, weg damit
        if (dir != here && here == sys::home() + "/Motiz")
            QDir().rmdir(here);
        m_sync->reload();
        m_start->refresh();
        then();
    };
    QVector<MenuItem> l;
    MenuItem device{"device", tr("Auf diesem Gerät"), [=] { take(here); }};
    device.sub = synced ? tr("%1, wird mit pCloud abgeglichen").arg(shortPath(here)) : shortPath(here);
    l << device;
    if (!synced && !drive.isEmpty()) {
        MenuItem cloud{"cloud", tr("Auf diesem Gerät und in pCloud"), [=] {
            SyncConfig c = SyncConfig::load();
            c.mode = SyncConfig::Folder;
            c.folder = SyncConfig::folderFor({}, drive);
            c.save();
            take(here);
        }};
        cloud.sub = tr("Auf allen Geräten mit deiner pCloud dieselben Notizen");
        l << cloud;
    }
    MenuItem other{"folder", tr("Anderer Ordner"), [=, this] {
        FilePicker::choose(this, FilePicker::Folder, tr("Ordner für eigene Notizen"), here, take);
    }};
    other.sub = tr("Du suchst ihn selbst aus");
    l << other;
    Sheet::choose(this, tr("Wohin mit deinen Notizen?"), tr("Neue Notizen landen ab jetzt dort. Ändern kannst du das in den Einstellungen unter „Ablage“."), l)
        ->setObjectName("ask-library");
}

void MainWindow::newNote(const PageState *tpl, int count, const QString &wanted, bool endless)
{
    if (!paths::libraryChosen()) {
        const auto copy = tpl ? std::make_shared<PageState>(*tpl) : nullptr;
        return askLibrary([=, this] { newNote(copy.get(), count, paths::library(), endless); });
    }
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
    for (int i = 0; !endless && i < std::max(1, count); ++i) {
        p.id = newPageId();
        st.pages << std::make_shared<const PageState>(p);
    }
    if (endless) {
        auto w = std::make_shared<inf::World>();
        w->created = QDateTime::currentSecsSinceEpoch();
        const QByteArray last = QSettings().value("infinity/paper").toByteArray();
        if (!last.isEmpty())
            w->paper = Template::fromJson(last);
        else
            w->paper.kind = Template::Dots; // so sieht man, wie schnell es hinein und hinaus geht
        st.world = w;
    }
    // Aus einem Dokument heraus sieht man nicht, was auf der Startseite offen war: dann nicht nach pCloud
    const bool cloud = m_start->tab() == 2 && !inDocument();
    const QString folder = !wanted.isEmpty() ? wanted : cloud || m_start->tab() == 1 ? m_start->targetFolder() : paths::library();
    QString path;
    // Name darf auch mit noch nicht gespeicherten Notizen nicht kollidieren
    for (int k = 1;; ++k) {
        path = paths::freeName(folder + "/" + (endless ? QStringLiteral("Infinity %1") : tr("Notiz %1")).arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm")) +
                               (k > 1 ? QStringLiteral(" (%1)").arg(k) : QString()) + ".pdf");
        if (std::none_of(m_docs.begin(), m_docs.end(), [&](const Tab &t) { return t.doc->path() == path; }))
            break;
    }
    addTab(std::make_unique<Document>(st, path));
    if (cloud && wanted.isEmpty())
        toast(tr("Diese Notiz liegt in: %1").arg(shortPath(folder)));
    if (m_tools->tool() != Tool::Pen)
        m_tools->setTool(Tool::Pen);
    if (const int n = QSettings().value("hint/endless").toInt(); endless && n < 2) {
        QSettings().setValue("hint/endless", n + 1);
        toast(tr("Hier gibt es keinen Rand: Zoome mit zwei Fingern oder dem Mausrad so weit hinein und hinaus, wie du willst."), 7000);
    }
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
#ifdef Q_OS_WASM
    const QString path = web::adopt(QFileInfo(pathIn).absoluteFilePath());
#else
    const QString path = QFileInfo(pathIn).absoluteFilePath();
#endif
    for (int i = 0; i < int(m_docs.size()); ++i)
        if (m_docs[i].doc->path() == path) {
            switchTo(i);
            return showHit();
        }
    if (QFileInfo(path).size() > 5 << 20)
        toast(tr("Öffne %1 …").arg(QFileInfo(path).fileName()), 20000);
    loadAsync(path, {}, [=, this](std::shared_ptr<PdfSource> s, int st, const QString &e) { openFinished(path, s, st, e); });
}

void MainWindow::openFinished(const QString &path, const std::shared_ptr<PdfSource> &src, int status, const QString &err)
{
    m_toast->hide();
    if (status == PdfSource::NeedsPassword) {
        Sheet::ask(this, tr("Geschützte PDF"), tr("Passwort für %1").arg(QFileInfo(path).fileName()), {}, tr("Öffnen"), [=, this](const QString &pw) {
            loadAsync(path, pw, [=, this](std::shared_ptr<PdfSource> s, int st, const QString &e) { openFinished(path, s, st, e); });
        }, true);
        return;
    }
    if (!src) {
        toast(tr("%1 lässt sich nicht öffnen. %2").arg(QFileInfo(path).fileName(), err), 6000);
        return;
    }
    for (int i = 0; i < int(m_docs.size()); ++i) // doppelt angetippt
        if (m_docs[i].doc->path() == path) {
            switchTo(i);
            return showHit();
        }
    StartPage::addRecent(path);
    addTab(std::make_unique<Document>(PdfSource::stateFor(src), path));
    showHit();
}

void MainWindow::showHit()
{
    if (m_goal.needle.isEmpty() || !current() || current()->path() != m_goal.path)
        return;
    const auto g = std::exchange(m_goal, {});
    if (endless()) {
        showSide(true);
        return m_side->find(g.needle, 0, g.nth);
    }
    m_canvas->goToPage(std::min(g.page, current()->pageCount() - 1));
    showSide(true);
    m_side->find(g.needle, g.page, g.nth);
}

void MainWindow::closeTab(int i)
{
    if (i < 0 || i >= int(m_docs.size()))
        return;
    m_canvas->finishEditing();
    Document *d = m_docs[i].doc.get();
    if (!d->saveNow() &&
        !Sheet::confirm(this, tr("Nicht gespeichert"),
                        tr("%1 konnte nicht gespeichert werden:\n%2\n\nEine Sicherung liegt in\n%3").arg(d->title(), d->saveError(), paths::recovery()),
                        tr("Trotzdem schließen"), true))
        return;
    const bool wasCurrent = i == m_cur;
    if (wasCurrent) {
        m_canvas->setDocument(nullptr);
        m_side->setDocument(nullptr);
    }
    const bool atStart = m_stack->currentIndex() == 0;
    m_docs.erase(m_docs.begin() + i);
    if (wasCurrent)
        m_cur = -1;
    else if (m_cur > i)
        --m_cur;
    refreshTabs();
    if (wasCurrent) {
        if (m_docs.empty() || atStart)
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
    if (!failed.isEmpty() && !Sheet::confirm(this, tr("Nicht gespeichert"), tr("Nicht gespeichert: %1\n\nSicherungen liegen in\n%2").arg(failed.join(", "), paths::recovery()),
                                             tr("Trotzdem beenden"), true))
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
    QSettings().setValue("window/max", isMaximized() || isFullScreen());
    if (!closeAll())
        return e->ignore();
    e->accept();
    if (!qApp->isSavingSession()) // beim Herunterfahren bleibt keine Zeit, dann eben beim nächsten Mal
        m_updater->closing(m_restart);
}

void MainWindow::restartForUpdate()
{
    if (Sheet::active())
        Sheet::active()->done();
    m_restart = true;
    if (!close())
        m_restart = false;
}

// ================================================================ Befehle

void MainWindow::trigger(const QString &a)
{
    Document *d = current();
    if (a == "fullscreen") return toggleFullscreen();
    if (!d || m_stack->currentIndex() == 0) return;
    if (d->endless()) {
        if (a == "overview") return m_canvas->showAll();
        if (a == "bookmark") return rememberPlace();
        if (a == "search" && m_seek) return showSide(false);
        if (a == "addpage" || a == "extend" || a == "snip" || a == "mark")
            return toast(tr("Infinity hat keine Seiten: Die Fläche geht in jede Richtung weiter."));
    }
    // Felder gehen an der Leiste auf; ist sie ausgeblendet, am Schnellkreis
    const auto at = [this](PopupPanel *p) {
        if (m_dock->isVisible())
            p->popup(m_insert);
        else
            p->popupAt(m_wheel->isVisible() ? m_wheel->mapTo(centralWidget(), m_wheel->rect().center()) : centralWidget()->rect().center());
    };
    if (a == "undo") { m_canvas->finishEditing(); d->undo(); }
    else if (a == "redo") d->redo();
    else if (a == "eraser") m_tools->setTool(m_tools->tool() == Tool::Eraser ? Tool::Pen : Tool::Eraser);
    else if (a == "select") m_tools->setTool(Tool::Select);
    else if (a == "hand") m_tools->setTool(Tool::Hand);
    else if (a == "text") m_tools->setTool(Tool::Text);
    else if (a == "shape") m_tools->setTool(Tool::Shape);
    else if (a == "mark") m_tools->setTool(Tool::TextMark);
    else if (a == "snip") {
        m_tools->setTool(Tool::Snip);
        toast(tr("Rahmen um den Ausschnitt ziehen"));
    }
    else if (a == "addpage") quickAddPage(false);
    else if (a == "extend") at(m_extendPanel);
    else if (a == "table") at(m_tablePanel);
    else if (a == "image") insertImageDialog();
    else if (a == "paste") m_canvas->paste();
    else if (a == "fit") m_canvas->fitWidth();
    else if (a == "focus") setFocusMode(!m_focus);
    else if (a == "overview") showOverview();
    else if (a == "bookmark") toggleMark({m_canvas->currentPage()});
    else if (a == "search") {
        setFocusMode(false);
        showSide(true);
        m_side->showSearch();
    }
}

void MainWindow::openDialog()
{
    FilePicker::choose(this, FilePicker::Pdf, tr("PDF öffnen"), {}, [this](const QString &f) { openPath(f); });
}

QVector<int> MainWindow::targetPages() const
{
    const QVector<int> s = m_overview->isVisible() ? m_overview->grid()->selected() : m_side->isVisible() ? m_side->selectedPages() : QVector<int>{};
    return s.isEmpty() ? QVector<int>{m_canvas->currentPage()} : s;
}

void MainWindow::showPagePanel(QWidget *a)
{
    m_pagePanel->prepare(false, current() ? current()->page(m_canvas->currentPage()).size : QSizeF());
    m_pagePanel->popup(a);
}

void MainWindow::removePages(const QVector<int> &p)
{
    Document *d = current();
    if (!d || p.isEmpty())
        return;
    if (p.size() >= d->pageCount())
        return toast(tr("Eine Seite muss bleiben."));
    d->removePages(p);
    toastUndo(p.size() == 1 ? tr("Seite gelöscht") : tr("%1 Seiten gelöscht").arg(p.size()));
}

void MainWindow::addPages(const PageState &tpl, int count, int where)
{
    Document *d = current();
    if (!d || d->endless())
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
    addPages(paperLike(atEnd ? d->pageCount() - 1 : m_canvas->currentPage()), 1, atEnd ? PagePanel::End : PagePanel::After);
}

PageState MainWindow::paperLike(int page) const
{
    const PageState &ref = current()->page(page);
    PageState p;
    p.blank = true;
    if (ref.blank) {
        p.tpl = ref.tpl;
        p.size = ref.size;
    } else {
        p.tpl = m_tools->newPage.tpl;
        p.size = m_tools->newPage.paper == -2 ? ref.size : m_tools->newPage.sizePt();
    }
    return p;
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

bool MainWindow::preparePaper(const QVector<int> &pages)
{
    const Document *d = current();
    m_paperPages.clear();
    if (endless()) {
        m_paperPanel->prepare(d->world().paper, false, true);
        return true;
    }
    int blank = 0;
    for (int i = 0; d && i < d->pageCount(); ++i)
        blank += d->page(i).blank;
    for (int i : pages)
        if (d && i >= 0 && i < d->pageCount() && d->page(i).blank)
            m_paperPages << d->page(i).id;
    if (m_paperPages.isEmpty())
        return false;
    m_paperPanel->prepare(d->page(d->indexOf(m_paperPages.first())).tpl, blank > m_paperPages.size());
    return true;
}

void MainWindow::setPaper(const Template &t, bool everywhere)
{
    Document *d = current();
    if (endless()) {
        d->setPaper(t);
        return QSettings().setValue("infinity/paper", t.toJson());
    }
    QVector<int> pages;
    for (int i = 0; d && i < d->pageCount(); ++i)
        if (d->page(i).blank && (everywhere || m_paperPages.contains(d->page(i).id)))
            pages << i;
    if (!pages.isEmpty())
        d->setTemplate(pages, t);
}

void MainWindow::setSpace(const QVector<int> &pages, int side, double f, const Template &t)
{
    Document *d = current();
    if (!d || pages.isEmpty())
        return;
    DocState n = d->state();
    bool covered = false;
    for (int i : pages) {
        PageState p = *n.pages[i];
        const QRectF before = p.rect();
        p.ext.tpl = t;
        double &v = side == 0 ? p.ext.r : side == 1 ? p.ext.l : side == 2 ? p.ext.b : p.ext.t;
        v = (side < 2 ? p.size.width() : p.size.height()) * f;
        if (!p.ext.any())
            p.ext = {};
        for (const ItemPtr &it : p.items)
            covered |= before.contains(it->bounds.center()) && !p.rect().contains(it->bounds.center());
        n.pages[i] = std::make_shared<const PageState>(std::move(p));
    }
    d->apply(std::move(n));
    if (covered)
        toastUndo(tr("Notizen auf dem entfernten Platz sind jetzt verdeckt."));
}

void MainWindow::extend(int side, double f, const Template &t, int scope)
{
    if (!current())
        return;
    const int page = m_canvas->currentPage();
    setSpace(scopePages(scope), side, f, t);
    m_canvas->fitWidth();
    m_canvas->goToPage(page);
}

void MainWindow::startStretch(int side, const Template &t, int scope)
{
    if (!inDocument())
        return;
    const QVector<int> pages = scopePages(scope);
    m_stretchPages.clear();
    for (int i : pages)
        m_stretchPages << current()->page(i).id;
    if (!pages.isEmpty() && !pages.contains(m_canvas->currentPage()))
        m_canvas->goToPage(pages.first());
    m_stretch->start(side, t);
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
        toastUndo(tr("Notizen auf dem entfernten Platz sind jetzt verdeckt."));
}

void MainWindow::insertImageDialog()
{
    if (!current())
        return;
    FilePicker::choose(this, FilePicker::Image, tr("Bild einfügen"), {}, [this](const QString &f) {
        QFile file(f);
        if (!file.open(QIODevice::ReadOnly) || !m_canvas->insertImage(file.readAll()))
            toast(tr("Das Bild lässt sich nicht öffnen."));
    });
}

void MainWindow::choosePdfPages(int at)
{
    FilePicker::choose(this, FilePicker::Pdf, tr("PDF-Seiten einfügen"), {}, [=, this](const QString &f) { insertPdfPages(f, at); });
}

void MainWindow::loadToInsert(const QString &file, bool sheets, const std::function<void(std::shared_ptr<PdfSource>, QVector<int>, int)> &f)
{
    if (file.isEmpty() || !current())
        return;
    QPointer<Document> d = current();
    loadAsync(file, {}, [=, this](std::shared_ptr<PdfSource> s, int, const QString &err) {
        if (!d || current() != d)
            return;
        if (!s)
            return toast(tr("Einfügen nicht möglich. %1").arg(err));
        if (s->pageCount() == 1)
            return f(s, {0}, 1);
        PagePicker::choose(this, tr("Welche Seiten?"), s, sheets, [=, this](const QVector<int> &pages, int perSheet) {
            if (d && current() == d)
                f(s, pages, perSheet);
        });
    });
}

// Enthält eine Seite Notizen, werden sie fest eingerechnet: Ein Objekt zeigt nur den Seiteninhalt
static std::shared_ptr<PdfSource> withNotesInside(const std::shared_ptr<PdfSource> &s, const QVector<int> &pages)
{
    if (std::none_of(pages.begin(), pages.end(), [&](int i) { return !s->info(i).items.isEmpty() || s->info(i).ext.any(); }))
        return s;
    WriteOptions o;
    o.flattenAll = true;
    const auto flat = PdfSource::open(writePdf(PdfSource::stateFor(s), o));
    return flat ? flat : s;
}

void MainWindow::insertPdfPages(const QString &file, int at)
{
    loadToInsert(file, true, [=, this](const std::shared_ptr<PdfSource> &s, const QVector<int> &pages, int perSheet) {
        QVector<PagePtr> l;
        if (perSheet > 1) {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            QString err;
            const auto sheets = makeHandout(withNotesInside(s, pages), pages, perSheet, paperLike(std::clamp(at - 1, 0, current()->pageCount() - 1)), &err);
            QApplication::restoreOverrideCursor();
            if (!sheets)
                return toast(tr("Einfügen nicht möglich. %1").arg(err));
            l = PdfSource::stateFor(sheets).pages;
        } else {
            const QVector<PagePtr> all = PdfSource::stateFor(s).pages;
            for (int i : pages)
                l << all[i];
        }
        current()->insertPages(at, l);
        m_canvas->goToPage(at);
    });
}

void MainWindow::insertPdfObjectDialog()
{
    if (!current())
        return;
    FilePicker::choose(this, FilePicker::Pdf, tr("PDF-Seite als Objekt einfügen"), {}, [this](const QString &f) { placePdf(f); });
}

void MainWindow::placePdf(const QString &file, std::optional<QPointF> at)
{
    loadToInsert(file, false, [=, this](const std::shared_ptr<PdfSource> &s, const QVector<int> &pages, int) {
        m_canvas->insertPdfObjects(withNotesInside(s, pages), pages, at);
    });
}

// Dateien aus dem Dateimanager. at: Stelle auf dem Papier (Canvas-Koordinaten)
void MainWindow::takeFiles(const QStringList &files, std::optional<QPointF> at, bool onPaper)
{
    QStringList pdfs, others;
    for (const QString &f : files)
        (f.endsWith(".pdf", Qt::CaseInsensitive) ? pdfs : others) << f;
    onPaper &= inDocument();
    if (!others.isEmpty() && !onPaper) {
        toast(inDocument() ? tr("Zieh Bilder auf das Papier.") : tr("Öffne zuerst eine Notiz, dann kannst du Bilder einfügen."));
    } else if (!others.isEmpty()) {
        QList<QByteArray> data;
        for (const QString &f : others)
            if (QFile file(f); !QFileInfo(f).isDir() && file.open(QIODevice::ReadOnly))
                data << file.readAll();
        m_canvas->finishEditing();
        if (const int bad = others.size() - m_canvas->insertImages(data, at); bad > 0)
            toast(others.size() == 1 ? tr("%1 ist kein Bild, das sich einfügen lässt.").arg(QFileInfo(others.first()).fileName())
                                     : tr("%1 von %2 Dateien sind keine Bilder, die sich einfügen lassen.").arg(bad).arg(others.size()));
    }
    if (pdfs.size() == 1 && onPaper)
        return askPdf(pdfs.first(), at);
    for (const QString &f : pdfs)
        openPath(f);
}

void MainWindow::askPdf(const QString &file, std::optional<QPointF> at)
{
    const QString name = QFileInfo(file).completeBaseName();
    const int page = at ? m_canvas->pageUnder(*at) : m_canvas->currentPage();
    const QPoint pos = m_canvas->mapTo(centralWidget(), at ? at->toPoint() : m_canvas->rect().center());
    QVector<MenuItem> l{{"external", tr("Öffnen"), [=, this] { openPath(file); }},
                        {"pages", tr("Seiten einfügen"), [=, this] { insertPdfPages(file, page + 1); }},
                        {"pdf", endless() ? tr("Als Bild einfügen") : tr("Als Bild auf die Seite"), [=, this] { placePdf(file, at); }}};
    if (endless())
        l.removeAt(1);
    Menu::openAt(this, pos, l,
                 name.size() > 34 ? name.left(32) + QStringLiteral(" …") : name);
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
    const QString start = QFileInfo(d->path()).path() + "/" + d->title() + (flat ? tr(" (flach)") : tr(" (Kopie)")) + ".pdf", own = d->path();
    const DocState st = d->state();
#ifdef Q_OS_WASM
    // Die Notiz selbst liegt nur im Browser: Auf dem Gerät ist es keine Kopie, sondern die Datei
    web::askWhere(flat ? QFileInfo(start).fileName() : d->title() + ".pdf", "application/pdf", false, [=, self = QPointer<MainWindow>(this)](int place, const QString &name) {
        if (self)
            self->toast(tr("Exportiere …"), 60000);
        QThreadPool::globalInstance()->start([=] {
            WriteOptions o;
            o.flattenAll = flat;
            QString err;
            const QByteArray b = writePdf(st, o, &err);
            QMetaObject::invokeMethod(qApp, [=] {
                if (b.isEmpty()) {
                    if (self)
                        self->toast(tr("Export fehlgeschlagen: %1").arg(err), 5000);
                    return;
                }
                web::put(place, name, b, "application/pdf", [=](bool ok) {
                    if (!self)
                        return;
                    if (!ok)
                        return self->toast(tr("„%1“ ließ sich nicht schreiben. Ist die Datei woanders offen?").arg(name), 6000);
                    if (!place)
                        return self->toast(tr("Heruntergeladen: %1").arg(name), 5000);
                    // Eine bearbeitbare Kopie kann ab jetzt die Datei auf dem Gerät sein
                    const Document *d = self->current();
                    if (flat || !d || d->path() != own || !web::linkedName(own).isEmpty())
                        return self->toast(tr("Gespeichert: %1").arg(name), 5000);
                    self->m_toast->say(tr("Gespeichert: %1. Weitere Änderungen auch dorthin schreiben?").arg(name), 12000, tr("Ja"), [=] { web::follow(place, own); });
                });
            });
        });
    });
    return;
#endif
    FilePicker::choose(this, FilePicker::Save, flat ? tr("Geflattete PDF speichern") : tr("Kopie speichern"), start, [=, this](const QString &f) {
        if (f == own)
            return toast(tr("Bitte einen anderen Namen wählen, damit deine bearbeitbare Fassung erhalten bleibt."), 6000);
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
    });
}

void MainWindow::exportImages()
{
    Document *d = current();
    if (!d)
        return;
    QVector<QPair<int, PagePtr>> pages;
    for (int i : targetPages())
        pages << qMakePair(i, sheet(i));
    const bool single = d->endless(); // ohne Seitenzahl im Namen
    const double res = single ? 5 : 200 / 72.0; // in der endlosen Fläche stecken mehr Einzelheiten
    const QString title = d->title();
#ifdef Q_OS_WASM
    const auto fileName = [title, single](int page) { return (single ? title : tr("%1 Seite %2").arg(title).arg(page + 1)) + ".png"; };
    const bool many = pages.size() > 1;
    return web::askWhere(fileName(pages.first().first), "image/png", many, [=, self = QPointer<MainWindow>(this)](int place, const QString &chosen) {
        const auto failed = std::make_shared<int>(0), left = std::make_shared<int>(int(pages.size()));
        for (const auto &p : pages) {
            QByteArray png;
            QBuffer b(&png);
            b.open(QIODevice::WriteOnly);
            TileRenderer::renderPage(*p.second, res).save(&b, "PNG");
            web::put(place, many ? fileName(p.first) : chosen, png, "image/png", [=](bool ok) {
                *failed += !ok;
                if (--*left == 0 && self)
                    self->toast(*failed ? tr("%1 Bilder ließen sich nicht speichern").arg(*failed) : many ? tr("%1 Bilder gespeichert").arg(pages.size()) : tr("Bild gespeichert"));
            });
        }
    });
#endif
    FilePicker::choose(this, FilePicker::Folder, tr("Als Bild speichern in"), QFileInfo(d->path()).path(), [=, this](const QString &dir) {
        int n = 0;
        for (const auto &p : pages)
            n += TileRenderer::renderPage(*p.second, res).save(paths::freeName(dir + "/" + (single ? title : tr("%1 Seite %2").arg(title).arg(p.first + 1)) + ".png"));
        toast(n == 1 ? tr("Bild gespeichert") : tr("%1 Bilder gespeichert").arg(n));
    });
}

PagePtr MainWindow::sheet(int page) const { return endless() ? inf::overviewPage(current()->world()) : current()->state().pages[page]; }

void MainWindow::printDocument()
{
    Document *d = current();
    if (!d)
        return;
#ifdef Q_OS_WASM
    // Die flache Fassung in einem neuen Tab, drucken kann der Browser
    m_canvas->finishEditing();
    QThreadPool::globalInstance()->start([st = d->state()] {
        WriteOptions o;
        o.flattenAll = true;
        const QByteArray b = writePdf(st, o, nullptr);
        QMetaObject::invokeMethod(qApp, [b] {
            if (!b.isEmpty())
                web::show(b);
        });
    });
    return;
#endif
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
        const PagePtr page = sheet(i);
        const QSizeF s = page->rect().size();
        pr.setPageOrientation(s.width() > s.height() ? QPageLayout::Landscape : QPageLayout::Portrait);
        if (i == a - 1 ? !p.begin(&pr) : !pr.newPage())
            break;
        const QRectF full = pr.pageLayout().fullRectPixels(pr.resolution());
        const QImage img = TileRenderer::renderPage(*page, 300 / 72.0);
        const QSizeF t = QSizeF(img.size()).scaled(full.size(), Qt::KeepAspectRatio);
        p.drawImage(QRectF(QPointF((full.width() - t.width()) / 2, (full.height() - t.height()) / 2), t), img);
    }
    p.end();
}

void MainWindow::renameDialog()
{
    if (!current())
        return;
    QPointer<Document> d = current();
    Sheet::ask(this, tr("Umbenennen"), {}, d->title(), tr("Umbenennen"), [=, this](const QString &n) {
        if (!d)
            return;
        const QString old = d->path();
        QString err;
        if (!d->rename(n, &err))
            toast(err);
        else
            StartPage::replaceRecent(old, d->path());
#ifdef Q_OS_WASM
        web::moved(old, d->path());
#endif
    });
}

void MainWindow::openSettings(int page)
{
    auto *s = new Settings(m_tools, m_sync, m_updater, this, Settings::Page(page));
    connect(s, &Settings::themeChanged, this, [this] {
        refreshTools();
        refreshSaveState();
        m_canvas->update();
    });
    connect(s, &Settings::wheelVisible, m_wheel, &QWidget::setVisible);
    connect(s, &Settings::dockEdge, this, [this](int e) { m_dock->setEdge(Dock::Edge(e)); });
    connect(s, &Settings::captions, m_dock, &Dock::setCaptions);
    connect(s, &Settings::frameChanged, this, &MainWindow::applyFrame, Qt::QueuedConnection);
    connect(s, &Settings::libraryChanged, m_start, &StartPage::refresh);
    connect(s, &Settings::solveSync, this, [this, s] {
        s->done();
        solveSync();
    });
    connect(s, &QObject::destroyed, m_start, &StartPage::refresh);
    s->open();
}

// ================================================================ Menüs

void MainWindow::newMenu(QWidget *a)
{
    MenuItem endless{"infinity", "Infinity", [this] { newEndless(); }};
    endless.sub = tr("Endlose Fläche ohne Seiten");
    Menu::open(a, {{"addpage", tr("Neue Notiz"), [this] { newNote(); }},
                   endless,
                   {"template", tr("Neue Notiz mit Vorlage"), [this, a] {
                        // auch aus einem offenen Dokument heraus eine eigene Notiz
                        showStart();
                        m_pagePanel->prepare(true);
                        m_pagePanel->popup(a);
                    }},
                   {"folder", tr("PDF öffnen"), [this] { openDialog(); }}});
}

void MainWindow::insertMenu()
{
    if (endless()) {
        Menu::open(m_insert, {{"image", tr("Bild"), [this] { insertImageDialog(); }},
                              {"table", tr("Tabelle"), [this] { m_tablePanel->popup(m_insert); }},
                              {"pdf", tr("PDF als Bild"), [this] { insertPdfObjectDialog(); }},
                              {"template", tr("Papier"), [this] {
                                   preparePaper({});
                                   m_paperPanel->popup(m_insert);
                               }},
                              {"bookmark", tr("Stelle merken"), [this] { rememberPlace(); }},
                              {"paste", tr("Einfügen"), [this] { m_canvas->paste(); }}},
                   tr("Einfügen"), 3);
        return;
    }
    Menu::open(m_insert, {{"addpage", tr("Neue Seite"), [this] { showPagePanel(m_insert); }},
                          {"sidenote", tr("Notizplatz"), [this] { m_extendPanel->popup(m_insert); }},
                          {"table", tr("Tabelle"), [this] { m_tablePanel->popup(m_insert); }},
                          {"image", tr("Bild"), [this] { insertImageDialog(); }},
                          {"pages", tr("PDF-Seiten"), [this] { choosePdfPages(m_canvas->currentPage() + 1); }},
                          {"pdf", tr("PDF-Objekt"), [this] { insertPdfObjectDialog(); }},
                          {"snip", tr("Ausschnitt"), [this] { trigger("snip"); }},
                          {"paste", tr("Einfügen"), [this] { m_canvas->paste(); }}},
               tr("Einfügen"), m_dock->vertical() || width() > 700 ? 4 : 3);
}

#ifdef Q_OS_WASM
void MainWindow::askRelink()
{
    Document *d = inDocument() ? current() : nullptr;
    const QString file = d ? web::linkedName(d->path(), true) : QString();
    if (file.isEmpty() || m_relinkAsked == d->path())
        return;
    m_relinkAsked = d->path();
    m_toast->say(tr("Auch die Datei „%1“ auf deinem Gerät wieder mitschreiben?").arg(file), 15000, tr("Ja"), [path = d->path()] { web::relink(path); });
}
#endif

void MainWindow::statusMenu()
{
    QVector<MenuItem> l;
    if (Document *d = inDocument() ? current() : nullptr) {
        const bool failed = d->saveState() == Document::Failed;
        MenuItem m{failed ? "warn" : "check", failed ? tr("Nicht gespeichert") : tr("Gespeichert"), [this, d] {
                       m_canvas->finishEditing();
                       toast(d->saveNow() ? tr("Gespeichert") : tr("Speichern fehlgeschlagen: %1").arg(d->saveError()));
                   }};
        m.danger = failed;
        m.sub = failed ? d->saveError() : shortPath(d->path());
#ifdef Q_OS_WASM
        const QString file = web::linkedName(d->path());
        if (!failed)
            m.sub = file.isEmpty() ? tr("In diesem Browser, auf diesem Gerät") : tr("In „%1“ auf deinem Gerät").arg(file);
#endif
        if (m.sub.size() > 52)
            m.sub = "…" + m.sub.right(51);
        l << m;
#ifdef Q_OS_WASM
        if (const QString file = web::linkedName(d->path(), true); !file.isEmpty())
            l << MenuItem{"device", tr("Auf dem Gerät weiter mitschreiben"), [path = d->path()] { web::relink(path); }, true, false, false, {}, file};
#endif
    }
#ifdef Q_OS_WASM
    l << MenuItem{"download", web::canAskWhere() ? tr("Auf dem Gerät speichern") : tr("Herunterladen"), [this] { exportPdf(false); }, true, false, false, {}, tr("Notizen bleiben bearbeitbar")};
    return Menu::open(m_status, l), void();
#endif
    const SyncService::State st = m_sync->state();
    if (st == SyncService::Error) {
        const SyncResult::Problem p = m_sync->last().problem;
        MenuItem c{"cloudbad", p == SyncResult::Missing ? tr("Fehlende Dateien klären") : tr("Abgleich klappt nicht"), [this] { solveSync(); }};
        c.danger = true;
        c.sub = m_sync->message();
        if (c.sub.size() > 70) // ganz steht es auf der Karte
            c.sub = c.sub.left(69) + "…";
        l << c;
        Menu::open(m_status, l);
        return;
    }
    const bool open = st == SyncService::Off || st == SyncService::NeedLogin;
    MenuItem c{open ? "cloudoff" : "sync", st == SyncService::Off ? tr("pCloud verbinden") : open ? tr("Bei pCloud anmelden") : tr("Mit pCloud abgleichen"), [this, open] {
                   if (open)
                       return openSettings(Settings::Storage);
                   m_sync->syncNow();
                   toast(m_sync->message());
               }};
    c.sub = m_sync->message();
    l << c;
    Menu::open(m_status, l);
}

void MainWindow::solveSync()
{
    const SyncResult r = m_sync->last();
    if (r.ok) // hat sich inzwischen erledigt
        return toast(m_sync->message());
    const auto row = [](const QString &icon, const QString &text, const QString &sub, const std::function<void()> &f, bool danger = false) {
        MenuItem i{icon, text, f, true, false, danger};
        i.sub = sub;
        return i;
    };
    const auto answer = [this](SyncAnswer::Kind kind, const QStringList &files = {}) {
        return [=, this] {
            m_sync->answer({kind, files});
            toast(m_sync->message());
        };
    };
    const auto names = [](QStringList files) {
        for (QString &f : files)
            if (f.endsWith(".pdf", Qt::CaseInsensitive))
                f.chop(4);
        return files;
    };
    const MenuItem again = row("sync", tr("Noch einmal versuchen"), {}, [this] {
        m_sync->syncNow();
        toast(m_sync->message());
    });
    const MenuItem setup = row("settings", tr("Einstellungen öffnen"), tr("Anderer Ordner, neu anmelden oder ausschalten"), [this] { openSettings(Settings::Storage); });
    Sheet *s = nullptr;
    if (r.problem == SyncResult::Missing) {
        const QStringList files = r.missingHere + r.missingThere;
        QVector<MenuItem> l;
        QString title, text;
        if (r.missingHere.isEmpty()) {
            title = tr("In pCloud fehlen Dateien");
            text = tr("Sie wurden dort gelöscht oder verschoben. Auf diesem Gerät sind sie noch da.");
            l << row("trash", tr("Hier auch löschen"), tr("Kommt in den Papierkorb von Motiz"), answer(SyncAnswer::Remove, files), true)
              << row("cloud", tr("Wieder hochladen"), tr("Dann sind sie auf allen Geräten wieder da"), answer(SyncAnswer::Restore, files))
              << row("check", tr("So lassen"), tr("Bleibt nur auf diesem Gerät, bis du etwas daran änderst"), answer(SyncAnswer::Leave, files));
        } else if (r.missingThere.isEmpty()) {
            title = tr("Auf diesem Gerät fehlen Dateien");
            text = tr("Sie wurden hier gelöscht oder verschoben. In pCloud sind sie noch da.");
            l << row("trash", tr("In pCloud auch löschen"), tr("Kommt dort in den Ordner „Papierkorb“"), answer(SyncAnswer::Remove, files), true)
              << row("download", tr("Wieder herunterladen"), tr("Dann sind sie auch hier wieder da"), answer(SyncAnswer::Restore, files))
              << row("check", tr("So lassen"), tr("Bleibt nur in pCloud, bis sich dort etwas daran ändert"), answer(SyncAnswer::Leave, files));
        } else {
            title = tr("Hier und in pCloud fehlen Dateien");
            text = tr("Manche wurden hier gelöscht oder verschoben, andere in pCloud. Auf der anderen Seite sind sie noch da.");
            l << row("trash", tr("Überall löschen"), tr("Kommt in den Papierkorb"), answer(SyncAnswer::Remove, files), true)
              << row("sync", tr("Überall wiederherstellen"), tr("Dann sind sie auf allen Geräten wieder da"), answer(SyncAnswer::Restore, files))
              << row("check", tr("So lassen"), tr("Bleibt, wo es ist, bis sich etwas daran ändert"), answer(SyncAnswer::Leave, files));
        }
        s = Sheet::choose(this, title, text, l, names(files));
    } else if (r.problem == SyncResult::Replaced) {
        const SyncConfig cfg = SyncConfig::load();
        s = Sheet::choose(this, tr("Der pCloud-Ordner ist weg oder neu"),
                          tr("Motiz erkennt „%1“ nicht wieder. Vielleicht wurde der Ordner gelöscht oder umbenannt, oder pCloud ist noch nicht fertig gestartet. Die Notizen auf diesem Gerät sind noch da.")
                              .arg(cfg.mode == SyncConfig::Folder ? shortPath(cfg.folder) : cfg.remotePath()),
                          {again, row("cloud", tr("Alle Notizen wieder hochladen"), tr("Richtet den Ordner neu ein und löscht nichts"), answer(SyncAnswer::Renew)), setup});
    } else {
        QVector<MenuItem> l{again};
        // Klemmt nur eine Datei, soll sie nicht für immer stören
        const QStringList files = m_sync->stuck();
        if (!files.isEmpty())
            l << row("check", tr("Diese Dateien auslassen"), tr("Motiz versucht es wieder, sobald sich etwas daran ändert"), answer(SyncAnswer::Leave, files));
        l << setup;
        s = Sheet::choose(this, tr("Der Abgleich klappt nicht"), m_sync->message(), l, files.size() > 1 ? names(files) : QStringList()); // eine allein steht schon in der Meldung
    }
    s->setObjectName("solve-sync-card");
}

void MainWindow::mainMenu()
{
    const bool doc = inDocument();
    QVector<MenuItem> l;
    if (doc && endless())
        l << MenuItem{"rename", tr("Umbenennen"), [this] { renameDialog(); }}
          << MenuItem{"share", tr("Teilen und drucken"), {}, true, false, false,
                      {{"exportpdf", tr("Überblick als PDF speichern"), [this] { exportPdf(true); }, true, false, false, {}, tr("Eine Seite, die alles zeigt")},
                       {"copy", tr("Kopie speichern"), [this] { exportPdf(false); }, true, false, false, {}, tr("Bleibt bearbeitbar und endlos")},
                       {"image", tr("Als Bild speichern"), [this] { exportImages(); }},
                       {"print", tr("Drucken"), [this] { printDocument(); }}}}
          << MenuItem{"template", tr("Papier ändern"), [this] {
                 preparePaper({});
                 m_paperPanel->popup(m_menuBtn);
             }}
          << MenuItem{};
    else if (doc)
        l << MenuItem{"rename", tr("Umbenennen"), [this] { renameDialog(); }}
          << MenuItem{"share", tr("Teilen und drucken"), {}, true, false, false,
                      {{"exportpdf", tr("Geflattete PDF speichern"), [this] { exportPdf(true); }, true, false, false, {}, tr("Notizen fest eingerechnet, zum Abgeben")},
                       {"copy", tr("Kopie speichern"), [this] { exportPdf(false); }, true, false, false, {}, tr("Notizen bleiben bearbeitbar")},
                       {"image", tr("Seite als Bild"), [this] { exportImages(); }},
                       {"print", tr("Drucken"), [this] { printDocument(); }}}}
          << MenuItem{"flatten", tr("Flatten"), {}, true, false, false,
                      {{"page", tr("Diese Seite"), [this] { flatten(false); }, true, false, false, {}, tr("Notizen fest mit dem Papier verbinden")},
                       {"pages", tr("Alle Seiten"), [this] { flatten(true); }}}}
          << MenuItem{};
    l << MenuItem{theme::dark() ? "sun" : "moon", theme::dark() ? tr("Helle Oberfläche") : tr("Dunkle Oberfläche"), [this] {
             theme::setDark(!theme::dark());
             refreshTools();
             refreshSaveState();
         }}
      << MenuItem{fullNow() ? "fullexit" : "fullscreen", fullNow() ? tr("Vollbild beenden") : tr("Vollbild"), [this] { inDocument() && !fullNow() ? setFocusMode(true) : toggleFullscreen(); }}
      << MenuItem{"settings", tr("Einstellungen"), [this] { openSettings(); }}
      << MenuItem{"help", tr("Hilfe zur Bedienung"), [this] { openSettings(Settings::Help); }};
#ifndef Q_OS_WASM
    l << MenuItem{} << MenuItem{"close", tr("Beenden"), [this] { close(); }};
#endif
    Menu::open(m_menuBtn, l);
}

void MainWindow::tabMenu(int i, const QRect &part)
{
    if (i < 0 || i >= int(m_docs.size()))
        return;
    QVector<MenuItem> l{{"rename", tr("Umbenennen"), [=, this] {
                             switchTo(i);
                             renameDialog();
                         }},
                        {"folder", tr("Im Ordner zeigen"), [=, this] {
                             const QString p = m_docs[i].doc->path();
                             showStart();
                             m_start->reveal(p);
                         }},
                        {"close", tr("Schließen"), [=, this] { closeTab(i); }}};
    if (m_docs.size() > 1)
        l << MenuItem{"close", tr("Alle anderen schließen"), [this, keep = m_docs[i].doc.get()] {
            for (int k = int(m_docs.size()) - 1; k >= 0; --k)
                if (m_docs[k].doc.get() != keep)
                    closeTab(k);
        }};
    Menu::open(m_tabs, l, {}, 1, part);
}

void MainWindow::toggleMark(const QVector<int> &pages)
{
    Document *d = current();
    if (!d || pages.isEmpty())
        return;
    // Sind schon alle gemerkt, ist Entfernen gemeint
    const bool on = !std::all_of(pages.begin(), pages.end(), [d](int i) { return d->page(i).marked; });
    d->beginGesture();
    for (int i : pages)
        if (d->page(i).marked != on)
            d->setMark(i, on);
    d->endGesture();
    if (pages.size() > 1)
        toast(on ? tr("%n Seiten gemerkt", nullptr, int(pages.size())) : tr("Lesezeichen entfernt"));
    else
        toast(on ? tr("Seite %1 gemerkt. Alle Lesezeichen: Seitenleiste, „Inhalt“").arg(pages.first() + 1) : tr("Lesezeichen entfernt"));
}

void MainWindow::marksMenu()
{
    Document *d = current();
    QVector<MenuItem> l;
    for (int i = 0; d && i < d->pageCount(); ++i)
        if (d->page(i).marked) {
            MenuItem m{"bookmarked", markName(d->page(i), i), [this, id = d->page(i).id] {
                if (Document *d = current())
                    m_canvas->goToPage(d->indexOf(id));
            }};
            if (!d->page(i).mark.isEmpty())
                m.sub = tr("Seite %1").arg(i + 1);
            l << m;
        }
    if (!l.isEmpty())
        Menu::open(m_pageBtn, l, tr("Lesezeichen"));
}

void MainWindow::pageMenu(QWidget *anchor)
{
    Document *d = current();
    if (!d)
        return;
    const QVector<int> p = targetPages();
    MenuItem paper{"template", tr("Papier ändern"), [=, this] {
                       if (preparePaper(p))
                           m_paperPanel->popup(anchor);
                   }};
    paper.enabled = std::any_of(p.begin(), p.end(), [d](int i) { return d->page(i).blank; });
    const bool marked = std::all_of(p.begin(), p.end(), [d](int i) { return d->page(i).marked; });
    Menu::open(anchor, {{marked ? "bookmarked" : "bookmark", marked ? tr("Lesezeichen entfernen") : tr("Lesezeichen setzen"), [=, this] { toggleMark(p); }},
                        paper,
                        {"pages", tr("PDF-Seiten danach einfügen"), [=, this] { choosePdfPages(p.last() + 1); }},
                        {"sidenote", tr("Notizplatz"), [=, this] { m_extendPanel->popup(anchor); }},
                        {"rotateleft", tr("Nach links drehen"), [=] { d->rotatePages(p, 270); }},
                        {"flatten", tr("Flatten"), [this] { flatten(false); }},
                        {"image", tr("Als Bild speichern"), [this] { exportImages(); }},
                        {"grid", tr("Alle Seiten zeigen"), [this] { showOverview(); }, !m_overview->isVisible()}},
               p.size() == 1 ? tr("Seite %1").arg(p.first() + 1) : tr("%1 Seiten").arg(p.size()));
}

void MainWindow::contextMenu(const QPoint &pos)
{
    if (!current())
        return;
    const QPoint at = m_canvas->mapTo(centralWidget(), pos);
    QVector<MenuItem> l;
    if (m_canvas->canCropSelection() && !m_canvas->isCropping())
        l << MenuItem{"snip", tr("Zuschneiden"), [this] { m_canvas->startCrop(); }};
    if (m_canvas->hasSelection())
        l << MenuItem{"copy", tr("Kopieren"), [this] { m_canvas->copySelection(); }}
          << MenuItem{"cut", tr("Ausschneiden"), [this] { m_canvas->cutSelection(); }}
          << MenuItem{"duplicate", tr("Duplizieren"), [this] { m_canvas->duplicateSelection(); }}
          << MenuItem{"trash", tr("Löschen"), [this] { m_canvas->deleteSelection(); }};
    else if (endless())
        l << MenuItem{"paste", tr("Einfügen"), [this] { m_canvas->paste(); }}
          << MenuItem{"selectall", tr("Alles auswählen"), [this] { m_canvas->selectAll(); }}
          << MenuItem{"image", tr("Bild"), [this] { insertImageDialog(); }}
          << MenuItem{"template", tr("Papier"), [this, at] {
                 preparePaper({});
                 m_paperPanel->popupAt(at);
             }}
          << MenuItem{"bookmark", tr("Stelle merken"), [this] { rememberPlace(); }}
          << MenuItem{"fitall", m_canvas->showsAll() ? tr("Zurück zur Stelle") : tr("Alles zeigen"), [this] { m_canvas->showAll(); }};
    else
        l << MenuItem{"paste", tr("Einfügen"), [this] { m_canvas->paste(); }}
          << MenuItem{"selectall", tr("Alles auswählen"), [this] {
                 m_tools->setTool(Tool::Select);
                 m_canvas->selectAll();
             }}
          << MenuItem{"addpage", tr("Seite danach"), [this] { quickAddPage(false); }}
          << MenuItem{"sidenote", tr("Notizplatz"), [this, at] { m_extendPanel->popupAt(at); }}
          << MenuItem{"template", tr("Papier"), [this, at, page = m_canvas->pageUnder(pos)] {
                 if (preparePaper({page}))
                     m_paperPanel->popupAt(at);
             }, current()->page(std::clamp(m_canvas->pageUnder(pos), 0, current()->pageCount() - 1)).blank}
          << MenuItem{"image", tr("Bild"), [this] { insertImageDialog(); }}
          << MenuItem{"fitwidth", tr("Seitenbreite"), [this] { m_canvas->fitWidth(); }}
          << MenuItem{current()->page(m_canvas->currentPage()).marked ? "bookmarked" : "bookmark", tr("Lesezeichen"), [this] { trigger("bookmark"); }}
          << MenuItem{"trash", tr("Seite löschen"), [this, page = m_canvas->pageUnder(pos)] { removePages({page}); }};
    Menu::openAt(this, at, l, {}, l.size() == 5 || l.size() == 6 ? 3 : 4);
}

// ================================================================ Ereignisse

void MainWindow::resizeEvent(QResizeEvent *e)
{
    QMainWindow::resizeEvent(e);
    PopupPanel::closeCurrent();
    // Auf schmalen Fenstern (Hochformat) die Seitenleiste einklappen
    if (e->oldSize().width() > 0 && e->size().width() < 900 && e->oldSize().width() >= 900 && (endless() ? m_seek : m_sideOpen))
        showSide(false);
    arrangeHeader();
}

void MainWindow::showSide(bool on)
{
    (endless() ? m_seek : m_sideOpen) = on;
    m_side->setVisible(on && !m_focus);
    refreshSideButton();
}

void MainWindow::refreshSideButton()
{
    const bool open = m_stack->currentIndex() == 1 ? m_sideOpen : m_start->railOpen();
    m_sideBtn->setIconName(open ? "collapse" : "expand");
    m_sideBtn->setName(open ? tr("Leiste einklappen") : tr("Leiste ausklappen"));
}

void MainWindow::arrangeHeader()
{
    const bool doc = m_stack->currentIndex() == 1, room = width() >= 800; // beides steht auch im Menü und in der Seitenleiste
    m_sideBtn->setVisible(doc ? !endless() : width() >= StartPage::kNarrow); // im Hochformat steht die Leiste der Startseite oben
    refreshSideButton();
    m_searchBtn->setVisible(doc && room);
    m_focusBtn->setVisible(doc && room);
}

void MainWindow::arrangeKind()
{
    const bool e = endless();
    for (QWidget *w : std::as_const(m_pageParts))
        w->setVisible(!e);
    m_fitAll->setVisible(e);
    m_seek = false;
    m_side->setEndless(e);
    m_side->setVisible(!e && m_sideOpen && !m_focus);
    m_dock->setShown(m_toolButtons[int(Tool::TextMark)], !e);
    if (e && (m_tools->tool() == Tool::TextMark || m_tools->tool() == Tool::Snip))
        m_tools->setTool(Tool::Pen);
    arrangeHeader();
}

void MainWindow::placesMenu()
{
    const QVector<inf::Place> places = current()->world().places;
    QVector<MenuItem> l{{"fitall", m_canvas->showsAll() ? tr("Zurück zur Stelle") : tr("Alles zeigen"), [this] { m_canvas->showAll(); }},
                        {"home", tr("Zum Anfang"), [this] { m_canvas->flyTo(inf::Frame()); }},
                        {"bookmark", tr("Stelle merken"), [this] { rememberPlace(); }}};
    if (!places.isEmpty())
        l << MenuItem{};
    QVector<MenuItem> gone;
    for (int i = 0; i < places.size(); ++i) {
        l << MenuItem{"bookmarked", places[i].name, [this, at = places[i].at] { m_canvas->flyTo(at); }};
        gone << MenuItem{"trash", places[i].name, [this, p = places[i]] {
            Document *d = current();
            QVector<inf::Place> rest = d->world().places;
            rest.removeOne(p);
            d->setPlaces(rest);
            toastUndo(tr("Stelle vergessen: %1").arg(p.name));
        }};
    }
    if (!gone.isEmpty())
        l << MenuItem{} << MenuItem{"trash", tr("Stelle vergessen"), {}, true, false, false, gone};
    Menu::open(m_zoomBtn, l);
}

void MainWindow::rememberPlace()
{
    if (!endless())
        return;
    QPointer<Document> d = current();
    const inf::Frame at = m_canvas->viewFrame();
    Sheet::ask(this, tr("Stelle merken"), tr("Über die Zoom-Anzeige unten kommst du jederzeit wieder hierher."), tr("Stelle %1").arg(d->world().places.size() + 1), tr("Merken"),
               [=, this](const QString &name) {
                   if (!d || name.trimmed().isEmpty())
                       return;
                   d->setPlaces(d->world().places + QVector<inf::Place>{{name.trimmed().left(60), at}});
                   toast(tr("Gemerkt: %1").arg(name.trimmed().left(60)));
               });
}

void MainWindow::changeEvent(QEvent *e)
{
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::WindowStateChange)
        refreshWindowButtons();
    if (e->type() == QEvent::ActivationChange && isActiveWindow()) {
        for (Tab &t : m_docs)
            t.doc->checkExternalChange();
        m_sync->syncSoon();
    }
}

static QStringList localFiles(const QMimeData *m)
{
    QStringList l;
    for (const QUrl &u : m->urls())
        if (u.isLocalFile())
            l << u.toLocalFile();
    return l;
}

void MainWindow::dragEnterEvent(QDragEnterEvent *e)
{
    if (!Sheet::active() && (!localFiles(e->mimeData()).isEmpty() || (e->mimeData()->hasImage() && inDocument())))
        e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *e)
{
    const QPointF at = m_canvas->mapFrom(this, e->position());
    const bool onPaper = inDocument() && m_canvas->rect().contains(at.toPoint()); // auch unter Leiste und Schnellkreis
    const QStringList files = localFiles(e->mimeData());
    QByteArray png;
    if (files.isEmpty() && onPaper) { // Bild direkt aus einem anderen Programm, etwa dem Browser
        QBuffer b(&png);
        b.open(QIODevice::WriteOnly);
        qvariant_cast<QImage>(e->mimeData()->imageData()).save(&b, "PNG");
    }
    e->acceptProposedAction();
    // Erst nach dem Loslassen: Das andere Programm wartet, bis dieses Ereignis fertig ist
    QTimer::singleShot(0, this, [=, this] {
        activateWindow();
        if (!files.isEmpty())
            takeFiles(files, onPaper ? std::optional(at) : std::nullopt, onPaper);
        else if (!png.isEmpty())
            m_canvas->insertImages({png}, at);
    });
}

bool MainWindow::eventFilter(QObject *o, QEvent *e)
{
    if ((o == m_stage || o == centralWidget()) && e->type() == QEvent::Resize) {
        if (o == m_stage)
            m_dock->place();
        else
            m_edges->refresh();
        placeAll();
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
