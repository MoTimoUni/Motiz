#pragma once
#include "core/Sync.h"
#include "core/ToolState.h"

#include <QDialog>

class QProcess;

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(ToolState *t, SyncService *sync, QWidget *parent);
signals:
    void darkChanged(bool on);
    void wheelVisible(bool on);
    void libraryChanged();
private:
    QWidget *writingPage(ToolState *t);
    QWidget *cloudPage(SyncService *s);
    QProcess *m_login = nullptr;
};
