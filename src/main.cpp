#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSettings>
#include <QTranslator>

// Läuft Notizblatt schon, werden die Dateien dort als Tab geöffnet.
static bool handOver(const QString &name, const QStringList &files)
{
    QLocalSocket s;
    s.connectToServer(name);
    if (!s.waitForConnected(300))
        return false;
    s.write(files.join('\n').toUtf8() + '\0');
    s.waitForBytesWritten(1000);
    s.disconnectFromServer();
    return true;
}

int main(int argc, char **argv)
{
    QCoreApplication::setOrganizationName("Notizblatt");
    QCoreApplication::setApplicationName("Notizblatt");
    QCoreApplication::setApplicationVersion(NB_VERSION);
    QGuiApplication::setDesktopFileName("notizblatt");
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    app.setWindowIcon(QIcon::fromTheme("notizblatt"));
    QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany)); // Kommazahlen passend zur deutschen Oberfläche
    QTranslator qt;
    if (qt.load(QLocale(QLocale::German), "qtbase", "_", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&qt);

    QCommandLineParser cl;
    cl.setApplicationDescription("PDF-Notizen mit dem Stift");
    cl.addHelpOption();
    cl.addVersionOption();
    cl.addPositionalArgument("dateien", "PDF-Dateien", "[dateien...]");
    cl.process(app);
    QStringList files;
    for (const QString &f : cl.positionalArguments())
        files << QFileInfo(f).absoluteFilePath();

    const QString name = "notizblatt-" + qEnvironmentVariable("USER", "user");
    if (handOver(name, files))
        return 0;
    QLocalServer::removeServer(name);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    server.listen(name);

    theme::setDark(QSettings().value("dark", false).toBool());
    MainWindow w;
    w.canvas()->setDark(theme::dark());
    QObject::connect(&server, &QLocalServer::newConnection, &w, [&] {
        QLocalSocket *s = server.nextPendingConnection();
        QObject::connect(s, &QLocalSocket::readyRead, &w, [&w, s] {
            for (const QString &f : QString::fromUtf8(s->readAll()).remove(QChar(0)).split('\n', Qt::SkipEmptyParts))
                w.openPath(f);
            w.show();
            w.raise();
            w.activateWindow();
        });
        QObject::connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
    });
    w.show();
    w.restoreSession();
    for (const QString &f : files)
        w.openPath(f);
    return app.exec();
}
