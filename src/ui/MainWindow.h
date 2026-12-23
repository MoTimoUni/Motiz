#pragma once
#include "Canvas.h"
#include "Panels.h"
#include "QuickWheel.h"
#include "SelectionBar.h"
#include "Sidebar.h"
#include "StartPage.h"
#include "core/Sync.h"

#include <QMainWindow>
#include <memory>

class QHBoxLayout;
class QLabel;
class QSlider;
class QStackedWidget;
class QTabBar;
class QToolButton;
class QMenu;

class MainWindow : public QMainWindow {
    Q_OBJECT
    friend class TestUiMore;
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    void openPath(const QString &path);     // lädt im Hintergrund
    void newNote(const PageState *page = nullptr, int count = 1);
    void showStart();
    bool closeAll();                        // speichert alles; false = Abbruch
    void restoreSession();

    Canvas *canvas() { return m_canvas; }
    ToolState *tools() { return m_tools; }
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
    QToolButton *button(const QString &icon, const QString &tip, const std::function<void()> &f, bool checkable = false);
    QToolButton *toolButton(const QString &icon, const QString &tip, Tool t, PopupPanel *panel);
    void buildTop(QHBoxLayout *l);
    void buildTools(QHBoxLayout *l);
    void buildBottom(QHBoxLayout *l);
    void buildShortcuts();
    void rebuildPens();
    void refreshTools();
    void refreshPageInfo();
    void refreshSaveState();
    void refreshTabs();
    void addTab(std::unique_ptr<Document> doc);
    void switchTo(int i);
    void closeTab(int i);
    void openFinished(const QString &path, const std::shared_ptr<PdfSource> &src, int status, const QString &err);
    void loadAsync(const QString &path, const QString &password, const std::function<void(std::shared_ptr<PdfSource>, int, QString)> &done);

    void openDialog();
    void addPages(const PageState &tpl, int count, int where);
    void quickAddPage(bool atEnd);
    void extend(int side, double frac, const Template &t, int scope);
    void removeExtension(int scope);
    QVector<int> scopePages(int scope) const;
    void insertImageDialog();
    void insertPdfPages(const QString &file, int at);
    void insertPdfObjectDialog();
    void insertTable(int rows, int cols);
    void flatten(bool all);
    void exportPdf(bool flat);
    void exportImages();
    void printDocument();
    void renameDialog();
    void openSettings();
    void mainMenu();
    void pageMenu(const QPoint &global);
    void contextMenu(const QPoint &pos);
    void setDark(bool on);
    void toggleFullscreen();
    QVector<int> targetPages() const;
    QString askOpenPdf(const QString &title);

    ToolState *m_tools;
    SyncService *m_sync;
    std::vector<Tab> m_docs;
    int m_cur = -1;

    QTabBar *m_tabs;
    QStackedWidget *m_stack;
    QWidget *m_stage, *m_toolbar, *m_bottom;
    Canvas *m_canvas;
    Sidebar *m_side;
    StartPage *m_start;
    QuickWheel *m_wheel;
    SelectionBar *m_selBar;
    QLabel *m_save, *m_toast, *m_pageLabel;
    QToolButton *m_home, *m_undo, *m_redo, *m_sideBtn, *m_cloud, *m_zoom, *m_addPage, *m_extendBtn, *m_menuBtn, *m_searchBtn;
    QHBoxLayout *m_penRow;
    QVector<QToolButton *> m_penButtons;
    QHash<int, QToolButton *> m_toolButtons;
    QSlider *m_slider;
    QTimer m_toastTimer;

    PenPanel *m_penPanel;
    PagePanel *m_pagePanel;
    ExtendPanel *m_extendPanel;
    TablePanel *m_tablePanel;
    QPointer<QWidget> m_newAnchor;
};
