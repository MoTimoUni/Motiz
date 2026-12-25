#include "core/Language.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char **argv)
{
    QCoreApplication::setOrganizationName("Motiz");
    QCoreApplication::setApplicationName("Motiz");
    QCoreApplication::setApplicationVersion(NB_VERSION);
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    // Beide leben, bis der Tab zu ist: exec() kehrt im Browser nicht zurück
    auto *app = new QApplication(argc, argv);
    app->setStyle("Fusion");
    lang::start();
    theme::load();
    auto *w = new MainWindow;
    w->showMaximized();
    w->restoreSession();
    return app->exec();
}
