#pragma once
// Einstellungen als Karte über dem Papier.

#include "Sheets.h"
#include "core/Sync.h"
#include "core/ToolState.h"

class QStackedWidget;
class Updater;

class Settings : public Sheet {
    Q_OBJECT
public:
    enum Page { Writing, Look, Storage, Help };
    Settings(ToolState *t, SyncService *sync, Updater *updates, QWidget *window, Page page = Writing);
    void showPage(Page p);
signals:
    void themeChanged();
    void wheelVisible(bool on);
    void dockEdge(int edge);
    void captions(bool on);
    void frameChanged();
    void libraryChanged();
    void solveSync();
private:
    QWidget *page(const std::function<void(QVBoxLayout *)> &fill);
    void writing(QVBoxLayout *v, ToolState *t);
    void look(QVBoxLayout *v);
    void storage(QVBoxLayout *v, SyncService *sync);
    void help(QVBoxLayout *v, Updater *updates);
    Segments *m_tabs;
    QStackedWidget *m_stack;
};
