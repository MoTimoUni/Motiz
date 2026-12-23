#pragma once
// Einstellungen als Karte über dem Papier.

#include "Sheets.h"
#include "core/Sync.h"
#include "core/ToolState.h"

class QProcess;
class QStackedWidget;

class Settings : public Sheet {
    Q_OBJECT
public:
    enum Page { Writing, Look, Storage, Help };
    Settings(ToolState *t, SyncService *sync, QWidget *window, Page page = Writing);
    void showPage(Page p);
signals:
    void themeChanged();
    void wheelVisible(bool on);
    void dockEdge(int edge);
    void captions(bool on);
    void libraryChanged();
private:
    QWidget *page(const std::function<void(QVBoxLayout *)> &fill);
    void writing(QVBoxLayout *v, ToolState *t);
    void look(QVBoxLayout *v);
    void storage(QVBoxLayout *v, SyncService *sync);
    void help(QVBoxLayout *v);
    Segments *m_tabs;
    QStackedWidget *m_stack;
    QProcess *m_login = nullptr;
};
