#pragma once
// Nachgestellte Eingaben für Oberflächentests: Stift, Finger, Maus.

#include "helpers.h"
#include "core/Platform.h"
#include "ui/Files.h"
#include "ui/Frame.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QtWidgets>
#include <QTemporaryDir>
#include <QTextEdit>

struct Ui {
    Ui(QSize size = {1280, 860}, bool wheel = true)
    {
        QSettings().clear();
        QSettings().setValue("wheel/visible", wheel);
        paths::setLibrary(dir.path() + "/Notizen");
        // Die Tests tippen auch wahllos herum: Sie dürfen nur Ordner sehen, die es allein für sie gibt
        for (const Place &p : places())
            if (!sys::under(p.path, sys::home()) && !sys::under(p.path, dir.path()) && p.path != sys::home())
                qFatal("Echter Ordner im Test erreichbar: %s", qPrintable(p.path));
        w = std::make_unique<MainWindow>();
        w->resize(size);
        w->show();
        QTest::qWait(30);
    }
    ~Ui() { w.reset(); }
    QTemporaryDir dir;
    std::unique_ptr<MainWindow> w;
    Canvas *c() const { return w->canvas(); }
    Document *d() const { return w->current(); }
    ToolState *t() const { return w->tools(); }
    int items(int page = 0) const { return int(d()->page(page).items.size()); }
    ItemPtr last(int page = 0) const { return d()->page(page).items.last(); }

    void note(Template::Kind k = Template::Lined)
    {
        PageState p = *blankPage(k);
        w->newNote(&p);
        QTest::qWait(30);
    }
    bool open(const QByteArray &pdf, const QString &name = "skript.pdf")
    {
        const QString f = dir.path() + "/" + name;
        QFile o(f);
        if (!o.open(QIODevice::WriteOnly))
            return false;
        o.write(pdf);
        o.close();
        const int n = w->documentCount();
        w->openPath(f);
        const bool ok = QTest::qWaitFor([&] { return w->documentCount() == n + 1; }, 5000);
        QTest::qWait(30);
        return ok;
    }
    QPointF at(QPointF pt, int page = 0) const { return c()->mapFromPage(page, pt); }

    // --- Stift
    static QPointingDevice *pen(bool eraser = false)
    {
        using D = QInputDevice;
        static QPointingDevice p("Stift", 71, D::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
                                 D::Capability::Position | D::Capability::Pressure, 1, 3);
        static QPointingDevice e("Radierer", 72, D::DeviceType::Stylus, QPointingDevice::PointerType::Eraser,
                                 D::Capability::Position | D::Capability::Pressure, 1, 3);
        return eraser ? &e : &p;
    }
    void penEvent(QEvent::Type t, QPointF pos, double pressure, bool eraser = false, Qt::MouseButtons extra = {}, QWidget *target = nullptr)
    {
        static quint64 time = 1000;
        QWidget *to = target ? target : c();
        const bool up = t == QEvent::TabletRelease;
        QTabletEvent e(t, pen(eraser), pos, to->mapToGlobal(pos), up ? 0 : pressure, 0, 0, 0, 0, 0, Qt::NoModifier,
                       t == QEvent::TabletMove ? Qt::NoButton : Qt::LeftButton,
                       (up ? Qt::MouseButtons() : Qt::MouseButtons(Qt::LeftButton)) | extra);
        e.setTimestamp(time += 7);
        QApplication::sendEvent(to, &e);
    }
    // Pfad in Seitenkoordinaten mit dem Stift abfahren
    void draw(const QVector<QPointF> &path, int page = 0, bool eraser = false, Qt::MouseButtons extra = {}, bool lift = true)
    {
        QVector<QPointF> dense;
        for (int i = 0; i + 1 < path.size(); ++i) {
            const int n = std::max(1, int(QLineF(path[i], path[i + 1]).length() / 3));
            for (int k = 0; k < n; ++k)
                dense << path[i] + (path[i + 1] - path[i]) * k / n;
        }
        dense << path.last();
        penEvent(QEvent::TabletPress, at(dense[0], page), 0.5, eraser, extra);
        for (int i = 1; i < dense.size(); ++i)
            penEvent(QEvent::TabletMove, at(dense[i], page), 0.35 + 0.3 * std::sin(i * 0.2), eraser, extra);
        if (lift)
            penEvent(QEvent::TabletRelease, at(dense.last(), page), 0, eraser, extra);
    }
    // --- Maus
    void drag(QPointF a, QPointF b, int page = 0)
    {
        const QPoint p = at(a, page).toPoint(), q = at(b, page).toPoint();
        QTest::mousePress(c(), Qt::LeftButton, {}, p);
        for (int i = 1; i <= 8; ++i)
            QTest::mouseMove(c(), p + (q - p) * i / 8);
        QTest::mouseRelease(c(), Qt::LeftButton, {}, q);
    }
    void click(QPointF a, int page = 0) { QTest::mouseClick(c(), Qt::LeftButton, {}, at(a, page).toPoint()); }
    QTextEdit *editor() const
    {
        for (QTextEdit *e : c()->findChildren<QTextEdit *>())
            if (e->isVisible())
                return e;
        return nullptr;
    }
    // --- Finger
    static QPointingDevice *finger()
    {
        static QPointingDevice *d = QTest::createTouchDevice();
        return d;
    }
    // Finger wie vom System: antippen, halten, ziehen (Fensterkoordinaten)
    void touchDrag(const QPoint &from, const QPoint &to, int holdMs = 0)
    {
        QWindow *win = w->windowHandle();
        QTest::touchEvent(win, finger()).press(1, from);
        if (holdMs)
            QTest::qWait(holdMs);
        for (int i = 1; i <= 10 && from != to; ++i) {
            QTest::touchEvent(win, finger()).move(1, from + (to - from) * i / 10);
            QTest::qWait(8);
        }
        QTest::touchEvent(win, finger()).release(1, to);
        QCoreApplication::processEvents();
    }
    void touchTap(const QPoint &p, int holdMs = 0) { touchDrag(p, p, holdMs); }
    // Freie Stelle in der Kopfzeile, ohne Knopf und nicht auf dem Fensterrand
    QPoint headerGrip() const
    {
        const auto *bar = w->findChild<HeaderBar *>();
        for (int x = bar->width() - 1; x > 0; --x)
            if (const QPoint p = bar->mapTo(w.get(), QPoint(x, bar->height() / 2)); w->childAt(p) == bar)
                return p;
        return {};
    }
    QPoint mid(const QWidget *x) const { return x->mapTo(w.get(), x->rect().center()); }
    template <class T = QWidget> T *find(const char *name) const { return w->findChild<T *>(name); }
    void shot(const QString &name, QWidget *what = nullptr)
    {
        static const QString dirName = qEnvironmentVariable("NB_KEEP");
        if (dirName.isEmpty())
            return;
        QTest::qWait(350); // Kacheln und Vorschaubilder fertig werden lassen
        (what ? what : w.get())->grab().save(dirName + "/ui-" + name + ".png");
    }
};

inline QByteArray fileBytes(const QString &p)
{
    QFile f(p);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// Fremdes Programm nachstellen: unter Linux ein Shellskript, unter Windows eine Stapeldatei
inline QString fakeProgram(const QString &path, const QByteArray &sh, const QByteArray &bat)
{
#ifdef Q_OS_WIN
    const QString p = path + ".bat";
    const QByteArray text = "@echo off\r\n" + bat;
    Q_UNUSED(sh)
#else
    const QString p = path;
    const QByteArray text = "#!/bin/sh\n" + sh;
    Q_UNUSED(bat)
#endif
    QFile f(p);
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size())
        return {};
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return p;
}

inline QString ownName()
{
#ifdef Q_OS_WIN
    QSettings::setDefaultFormat(QSettings::IniFormat); // nicht in die Registrierung
    return QString::number(QCoreApplication::applicationPid());
#else
    return {};
#endif
}

inline void waitPenIdle() { QTest::qWait(480); }

#define UI_TEST_MAIN(Class)                                                                  \
    int main(int argc, char **argv)                                                          \
    {                                                                                        \
        static QTemporaryDir home;                                                           \
        for (const char *v : {"HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_DATA_HOME", "NB_HOME"}) \
            qputenv(v, home.path().toUtf8());                                                \
        QCoreApplication::setOrganizationName("MotizTest");                             \
        /* Windows kennt die XDG-Pfade nicht: dort trennt der Name die gleichzeitigen Läufe */ \
        QCoreApplication::setApplicationName("MotizTest" + ownName());                  \
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, home.path());      \
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, home.path());         \
        QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough); \
        QApplication app(argc, argv);                                                        \
        app.setStyle("Fusion");                                                              \
        theme::load();                                                                       \
        QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));                     \
        Class t;                                                                             \
        return QTest::qExec(&t, argc, argv);                                                 \
    }
