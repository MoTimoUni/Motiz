#pragma once
#include "Bars.h"
#include "Canvas.h"
#include "Frame.h"
#include "Panels.h"
#include "QuickWheel.h"
#include "SelectionBar.h"
#include "Settings.h"
#include "Sidebar.h"
#include "Stage.h"
#include "StartPage.h"
#include "Stretcher.h"
#include "core/Sync.h"

#include <QMainWindow>
#include <optional>
#include <memory>

class QHBoxLayout;
class QStackedWidget;
class Keyboard;
class Updater;

class MainWindow : public QMainWindow {
    Q_OBJECT
    friend class TestUiMore;
    friend class TestUiText;
    friend class TestUiCrawl;
    friend class TestUiTouch;
    friend class TestUiSize;
    friend class TestUiColor;
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    void openPath(const QString &path);     // lädt im Hintergrund
    // Fragt beim ersten Mal, wohin. folder leer: dorthin, wo man gerade ist
    void newNote(const PageState *page = nullptr, int count = 1, const QString &folder = {}, bool endless = false);
    void newEndless() { newNote(nullptr, 1, {}, true); } // Infinity
    void showStart();
    bool closeAll();                        // speichert alles; false = Abbruch
    void restoreSession();
    void openSettings(int page = 0);

    Canvas *canvas() { return m_canvas; }
    ToolState *tools() { return m_tools; }
    Updater *updater() { return m_updater; }
    QuickWheel *wheel() { return m_wheel; }
    Document *current() const;
    int documentCount() const { return int(m_docs.size()); }
    void toast(const QString &text, int ms = 3200);
    void trigger(const QString &action);    // Befehle aus Schnellkreis und Tastatur

signals:
    void opened(Document *doc);

protected:
    void closeEvent(QCloseEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void changeEvent(QEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    struct Tab {
        std::unique_ptr<Document> doc;
        Canvas::View view;
        int page = 0;
    };
    IconButton *toolButton(const QString &icon, const QString &name, Tool t, PopupPanel *panel);
    void buildHeader(QHBoxLayout *l);
    void buildDock();
    void buildPill();
    void buildShortcuts();
    void placeAll();                        // schwebende Teile und Randstreifen des Papiers
    void refreshTools();
    void refreshPageInfo();
    void refreshSaveState();
    void refreshTabs();
    bool inDocument() const;
    bool endless() const { return current() && current()->endless(); } // Infinity: kennt keine Seiten
    void arrangeKind();                     // zeigt nur, was zu dieser Art von Dokument passt
    void placesMenu();                      // Zoom und gemerkte Stellen auf der endlosen Fläche
    void rememberPlace();
    PagePtr sheet(int page) const;          // zum Drucken und als Bild; die endlose Fläche als Überblick
    bool fullNow() const;                   // Vollbild, im Browser dessen Vollbild
    void goFull(bool on);
#ifdef Q_OS_WASM
    void askRelink();                       // Datei auf dem Gerät weiter mitschreiben?
    QString m_relinkAsked;
#endif
    void addTab(std::unique_ptr<Document> doc);
    void switchTo(int i);
    void closeTab(int i);
    void showHit();                         // nach dem Öffnen zu der gesuchten Textstelle
    void toggleMark(const QVector<int> &pages);
    void marksMenu();
    void openFinished(const QString &path, const std::shared_ptr<PdfSource> &src, int status, const QString &err);
    void loadAsync(const QString &path, const QString &password, const std::function<void(std::shared_ptr<PdfSource>, int, QString)> &done);

    void openDialog();
    void addPages(const PageState &tpl, int count, int where);
    void quickAddPage(bool atEnd);
    void removePages(const QVector<int> &pages);
    void showPagePanel(QWidget *anchor);
    void extend(int side, double frac, const Template &t, int scope);
    void startStretch(int side, const Template &t, int scope);
    bool preparePaper(const QVector<int> &pages);  // Feld „Papier ändern“ für diese Seiten; false: keine hat Papier von Motiz
    void setPaper(const Template &t, bool everywhere);
    void setSpace(const QVector<int> &pages, int side, double frac, const Template &t);
    void askLibrary(const std::function<void()> &then);
    void removeExtension(int scope);
    QVector<int> scopePages(int scope) const;
    void insertImageDialog();
    void insertPdfPages(const QString &file, int at);
    void choosePdfPages(int at);
    void insertPdfObjectDialog();
    // Fragt nach den Seiten. sheets: mehrere Seiten pro Blatt anbieten
    void loadToInsert(const QString &file, bool sheets, const std::function<void(std::shared_ptr<PdfSource>, QVector<int>, int perSheet)> &f);
    PageState paperLike(int page) const;                   // leeres Blatt, das zu dieser Seite passt
    void placePdf(const QString &file, std::optional<QPointF> at = {}); // Seiten als verschiebbare Bilder aufs Papier
    void takeFiles(const QStringList &files, std::optional<QPointF> at, bool onPaper); // hineingezogen oder eingefügt
    void askPdf(const QString &file, std::optional<QPointF> at);
    void insertTable(int rows, int cols);
    void flatten(bool all);
    void exportPdf(bool flat);
    void exportImages();
    void printDocument();
    void renameDialog();
    void restartForUpdate();                // speichern, schließen, neue Fassung öffnen
    void newMenu(QWidget *anchor);
    void insertMenu();
    void statusMenu();
    void solveSync();                     // Abgleich gestört: was ist los, was soll geschehen?
    void mainMenu();
    void tabMenu(int i, const QRect &part);
    void pageMenu(QWidget *anchor);
    void contextMenu(const QPoint &pos);
    void toggleFullscreen();
    void setFocusMode(bool on);             // Vollbild: nur Papier und Werkzeuge
    void applyFrame();                      // eigener Fensterrahmen oder der des Systems
    void toggleMaximized();
    void refreshWindowButtons();
    void showSide(bool on);                 // Leiste links neben dem Papier
    void refreshSideButton();
    void arrangeHeader();                   // auf schmalen Fenstern weniger Knöpfe
    void showOverview();
    void toastUndo(const QString &text);
    QVector<int> targetPages() const;

    ToolState *m_tools;
    SyncService *m_sync;
    QString m_syncTold;                   // Störung, auf die schon hingewiesen wurde
    Updater *m_updater;
    bool m_restart = false;
    std::vector<Tab> m_docs;
    struct {
        QString path, needle;
        int page = 0, nth = 0;
    } m_goal;
    int m_cur = -1;

    HeaderBar *m_header;
    QWidget *m_stage;
    FrameEdges *m_edges = nullptr;
    TabStrip *m_tabs;
    QStackedWidget *m_stack;
    Canvas *m_canvas;
    Sidebar *m_side;
    StartPage *m_start;
    QuickWheel *m_wheel;
    SelectionBar *m_selBar;
    Dock *m_dock;
    Surface *m_pill;
    Overview *m_overview;
    Toast *m_toast;
    Keyboard *m_keys;
    IconButton *m_home, *m_undo, *m_redo, *m_sideBtn, *m_status, *m_searchBtn, *m_focusBtn, *m_menuBtn, *m_insert, *m_leave, *m_winMin, *m_winMax, *m_winClose;
    TextButton *m_pageBtn, *m_zoomBtn;
    QHash<int, IconButton *> m_toolButtons;
    bool m_focus = false, m_wasFull = false, m_sideOpen = true, m_seek = false; // m_seek: Suche auf der endlosen Fläche
    QVector<QWidget *> m_pageParts;        // im Feld unten
    QWidget *m_fitAll = nullptr;

    PenPanel *m_penPanel;
    PagePanel *m_pagePanel;
    ExtendPanel *m_extendPanel;
    Stretcher *m_stretch;
    QVector<quint64> m_stretchPages, m_paperPages;
    PaperPanel *m_paperPanel;
    TablePanel *m_tablePanel;
    JumpPanel *m_jump;
    ZoomPanel *m_zoom;
};
