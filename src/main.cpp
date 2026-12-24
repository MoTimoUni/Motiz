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
#ifdef Q_OS_WIN
#include <QSessionManager>
#include <qt_windows.h>
#else
#include <QSocketNotifier>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#endif

#ifndef Q_OS_WIN
// Beim Abmelden oder Herunterfahren schickt das System SIGTERM: dann ordentlich speichern statt sterben.
static int g_sig[2];
static void onSignal(int)
{
    const char c = 1;
    [[maybe_unused]] const auto n = ::write(g_sig[0], &c, 1);
}
#endif

// Läuft Notizblatt schon, werden die Dateien dort als Tab geöffnet.
static bool handOver(const QString &name, const QStringList &files)
{
    QLocalSocket s;
    s.connectToServer(name);
    if (!s.waitForConnected(300))
        return false;
#ifdef Q_OS_WIN
    AllowSetForegroundWindow(ASFW_ANY); // sonst blinkt das offene Fenster nur in der Taskleiste
#endif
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
    const QString words = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
    if (qt.load(QLocale(QLocale::German), "qtbase", "_", words) || qt.load(QLocale(QLocale::German), "qt", "_", words))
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

    const QString name = "notizblatt-" + qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME", "user"));
    if (handOver(name, files))
        return 0;
    QLocalServer::removeServer(name);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    server.listen(name);

    theme::load();
    MainWindow w;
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
#ifdef Q_OS_WIN
    // Abmelden oder Herunterfahren: Windows fragt vorher, dann sichern. Beendet wird erst, wenn es dabei bleibt.
    QObject::connect(&app, &QGuiApplication::commitDataRequest, &w, [&w](QSessionManager &) { w.closeAll(); }, Qt::DirectConnection);
#else
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, g_sig) == 0) {
        auto *n = new QSocketNotifier(g_sig[1], QSocketNotifier::Read, &w);
        QObject::connect(n, &QSocketNotifier::activated, &w, [&w, n] {
            n->setEnabled(false);
            w.closeAll();
            QApplication::exit(0);
        });
        for (int s : {SIGTERM, SIGINT, SIGHUP})
            std::signal(s, onSignal);
    }
#endif
    // Auf dem Tablet zählt jeder Zentimeter: beim ersten Start gleich die ganze Fläche nehmen
    if (QSettings().contains("geometry"))
        w.show();
    else
        w.showMaximized();
    w.restoreSession();
    for (const QString &f : files)
        w.openPath(f);
    return app.exec();
}
