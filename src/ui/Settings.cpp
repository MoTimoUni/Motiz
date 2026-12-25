#include "Settings.h"

#include "Bars.h"
#include "Files.h"
#include "Frame.h"
#include "Keyboard.h"
#include "Theme.h"
#include "Updater.h"
#include "core/Language.h"
#include "core/Document.h"
#include "core/Platform.h"

#include <QDesktopServices>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QProcess>
#include <QScrollArea>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QUrl>

namespace {
// Zeile mit Symbol, Überschrift und Erklärung
class InfoRow : public QWidget {
public:
    InfoRow(const QString &icon, const QString &title, const QString &sub) : m_icon(icon)
    {
        auto *l = new QVBoxLayout(this);
        l->setContentsMargins(60, 6, 0, 6);
        l->setSpacing(1);
        auto *t = new QLabel(title);
        t->setFont(theme::font(15, 600));
        t->setWordWrap(true);
        l->addWidget(t);
        l->addWidget(dimLabel(sub));
        setMinimumHeight(54);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::colors().soft);
        const QPointF c(24, height() / 2.0);
        p.drawEllipse(c, 21, 21);
        theme::icon(p, m_icon, c, 22, theme::colors().accent);
    }
private:
    QString m_icon;
};
} // namespace

Settings::Settings(ToolState *t, SyncService *sync, Updater *updates, QWidget *window, Page start) : Sheet(window, tr("Einstellungen"), 640, 760)
{
    setObjectName("settings");
    m_tabs = new Segments({tr("Schreiben"), tr("Aussehen"), tr("Ablage"), tr("Hilfe")});
    body()->addWidget(m_tabs);
    m_stack = new QStackedWidget;
    body()->addWidget(m_stack, 1);
    m_stack->addWidget(page([=, this](QVBoxLayout *v) { writing(v, t); }));
    m_stack->addWidget(page([=, this](QVBoxLayout *v) { look(v); }));
    m_stack->addWidget(page([=, this](QVBoxLayout *v) { storage(v, sync); }));
    m_stack->addWidget(page([=, this](QVBoxLayout *v) { help(v, updates); }));
    connect(m_tabs, &Segments::changed, m_stack, &QStackedWidget::setCurrentIndex);
    showPage(start);
}

void Settings::showPage(Page p)
{
    m_tabs->setValue(p);
    m_stack->setCurrentIndex(p);
}

QWidget *Settings::page(const std::function<void(QVBoxLayout *)> &fill)
{
    auto *a = new QScrollArea;
    a->setFrameShape(QFrame::NoFrame);
    a->setWidgetResizable(true);
    a->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    a->viewport()->setAutoFillBackground(false);
    auto *w = new QWidget;
    w->setObjectName("clear");
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 6, 10, 6);
    v->setSpacing(10);
    fill(v);
    v->addStretch(1);
    a->setWidget(w);
    w->setAutoFillBackground(false);
    Flick::on(a);
    return a;
}

void Settings::writing(QVBoxLayout *v, ToolState *t)
{
    const auto sw = [&](const QString &text, const QString &sub, bool on, const std::function<void(bool)> &f) {
        auto *s = new SwitchRow(text, sub, on);
        connect(s, &QAbstractButton::toggled, this, f);
        v->addWidget(s);
    };
    v->addWidget(heading(tr("Stifttaste gedrückt halten")));
    static const Tool barrel[] = {Tool::Eraser, Tool::Select, Tool::Hand, Tool::TextMark};
    auto *b = new Segments({tr("Radieren"), tr("Auswählen"), tr("Schieben"), tr("Markieren")}, std::max<int>(0, int(std::find(barrel, barrel + 4, t->barrelTool) - barrel) % 4));
    connect(b, &Segments::changed, this, [t](int i) { t->barrelTool = barrel[i]; t->changed(); });
    v->addWidget(b);
    auto *smooth = new ValueSlider(tr("Glättung der Handschrift"), 0, 85, tr(" %"), 0, false);
    smooth->setValue(t->smoothing * 100);
    connect(smooth, &ValueSlider::changed, this, [t](double x) { t->smoothing = x / 100; t->changed(); });
    v->addWidget(smooth);
    // 0,4 = leichter Druck genügt ... 2,5 = man muss fest aufdrücken
    auto *press = new ValueSlider(tr("Nötiger Druck (links leicht, rechts fest)"), 0.4, 2.5, "", 1, true);
    press->setValue(t->pressureGamma);
    connect(press, &ValueSlider::changed, this, [t](double x) { t->pressureGamma = x; t->changed(); });
    v->addWidget(press);
    sw(tr("Formen begradigen"), tr("Am Ende eines Strichs kurz stillhalten macht daraus eine saubere Form."), t->holdToShape, [t](bool on) { t->holdToShape = on; t->changed(); });
    sw(tr("Hilfslinien"), tr("Formen, Texte und Bilder rasten beim Schieben an der Seite und an anderen Kästen ein."), t->snap, [t](bool on) { t->snap = on; t->changed(); });
    v->addWidget(heading(tr("Papier verschieben mit")));
    auto *pan = new Segments({tr("Einem Finger"), tr("Zwei Fingern")}, t->twoFingerPan);
    pan->setObjectName("pan-fingers");
    connect(pan, &Segments::changed, this, [t](int i) { t->twoFingerPan = i == 1; t->changed(); });
    v->addWidget(pan);
    v->addWidget(dimLabel(tr("Mit zwei Fingern kann der aufgelegte Handballen nichts mehr verschieben.")));
    sw(tr("Mit dem Finger zeichnen"), tr("Sonst rollt ein Finger das Papier und nur der Stift schreibt."), t->fingerDraws, [t](bool on) { t->fingerDraws = on; t->changed(); });
    sw(tr("Bildschirmtastatur"), tr("Erscheint, wenn du ein Textfeld mit Stift oder Finger antippst."), Keyboard::enabled(), [](bool on) { Keyboard::setEnabled(on); });
}

void Settings::look(QVBoxLayout *v)
{
    auto *mode = new Segments({tr("Hell"), tr("Dunkel")}, theme::dark());
    mode->setIcons({"sun", "moon"});
    connect(mode, &Segments::changed, this, [this](int i) {
        theme::setDark(i == 1);
        emit themeChanged();
    });
    v->addWidget(mode);
    v->addWidget(heading(tr("Akzentfarbe")));
    auto *row = new QHBoxLayout;
    row->setSpacing(4);
    auto *g = new TileGroup(this);
    for (int i = 0; i < theme::accents().size(); ++i) {
        auto *b = new Tile(lang::t(theme::accents()[i].name), {84, 78}, [i](QPainter &p, const QRectF &r, bool) {
            p.setPen(Qt::NoPen);
            p.setBrush(theme::dark() ? theme::accents()[i].dark : theme::accents()[i].light);
            p.drawEllipse(r.center(), 16, 16);
        });
        g->add(b, i);
        row->addWidget(b, 1);
    }
    g->select(theme::accent());
    connect(g, &TileGroup::picked, this, [this](int i) {
        theme::setAccent(i);
        emit themeChanged();
    });
    v->addLayout(row);
    v->addWidget(heading(tr("Werkzeugleiste")));
    auto *edge = new Segments({tr("Oben"), tr("Unten"), tr("Links"), tr("Rechts")}, QSettings().value("dock/edge", 0).toInt() & 3);
    edge->setIcons({"docktop", "dockbottom", "dockleft", "dockright"});
    connect(edge, &Segments::changed, this, &Settings::dockEdge);
    v->addWidget(edge);
    const auto sw = [&](const QString &text, const QString &sub, bool on, const std::function<void(bool)> &f) {
        auto *s = new SwitchRow(text, sub, on);
        connect(s, &QAbstractButton::toggled, this, f);
        v->addWidget(s);
    };
    sw(tr("Werkzeuge beschriften"), tr("Zeigt die Namen unter den Symbolen."), Dock::captions(), [this](bool on) { emit captions(on); });
    sw(tr("Schnellkreis"), tr("Der runde Knopf auf dem Papier mit Stiften und Aktionen."), QSettings().value("wheel/visible", true).toBool(), [this](bool on) {
        QSettings().setValue("wheel/visible", on);
        emit wheelVisible(on);
    });
#ifndef Q_OS_WASM
    sw(tr("Große Fensterknöpfe"), tr("Fenster ablegen, verkleinern und schließen direkt in der Kopfzeile. Aus: Rahmen des Systems."), frame::own(), [this](bool on) {
        frame::setOwn(on);
        emit frameChanged();
    });
#endif
    v->addWidget(heading(tr("Sprache")));
    static const QStringList languages = {"", "de", "en"};
    auto *words = new Segments({tr("Automatisch"), "Deutsch", "English"}, std::max<int>(0, int(languages.indexOf(lang::chosen()))));
    words->setObjectName("language");
    v->addWidget(words);
    auto *later = dimLabel(tr("Gilt nach dem nächsten Start."));
    later->hide();
    v->addWidget(later);
    connect(words, &Segments::changed, this, [later](int i) {
        lang::choose(languages[i]);
        later->show();
    });
    sw(tr("Bewegungen"), tr("Menüs und Karten gleiten herein."), QSettings().value("animations", true).toBool(), [](bool on) { QSettings().setValue("animations", on); });
}

void Settings::storage(QVBoxLayout *v, SyncService *sync)
{
#ifdef Q_OS_WASM
    Q_UNUSED(sync)
    v->addWidget(heading(tr("Wo deine Notizen liegen")));
    v->addWidget(dimLabel(tr("In diesem Browser auf diesem Gerät. Nichts davon geht an einen Server. Löschst du die Browserdaten, sind auch die Notizen weg.")));
    v->addWidget(dimLabel(tr("Mit Chrome oder Edge schreibt Motiz auch in die PDF, die du von deinem Gerät geöffnet hast. Mit anderen Browsern lädst du sie über das Menü herunter.")));
    return;
#endif
    v->addWidget(heading(tr("Ordner für eigene Notizen")));
    auto *lib = new TextButton(shortPath(paths::library()), TextButton::Tonal, "folder");
    lib->setLeft(true);
    v->addWidget(lib);
    connect(lib, &QAbstractButton::clicked, this, [=, this] {
        FilePicker::choose(this, FilePicker::Folder, tr("Ordner für eigene Notizen"), paths::library(), [=, this](const QString &d) {
            paths::setLibrary(d);
            lib->setText(shortPath(d));
            sync->reload();
            emit libraryChanged();
        });
    });

    const SyncConfig cfg = SyncConfig::load();
    const QString drive = findPCloudDrive();
    v->addWidget(heading(tr("Abgleich mit pCloud")));
    auto *mode = new Segments({tr("Aus"), tr("pCloud Drive"), tr("Direkt anmelden")}, int(cfg.mode));
    v->addWidget(mode);

    auto *off = dimLabel(tr("Deine Notizen bleiben nur auf diesem Gerät. PDFs aus pCloud Drive kannst du trotzdem direkt öffnen."));
    v->addWidget(off);
    // Ordner
    auto *fw = new QWidget;
    auto *fl = new QVBoxLayout(fw);
    fl->setContentsMargins(0, 0, 0, 0);
    const auto folder = std::make_shared<QString>(SyncConfig::folderFor(cfg.folder, drive));
    auto *fb = new TextButton(folder->isEmpty() ? tr("Ordner wählen") : shortPath(*folder), TextButton::Tonal, "cloud");
    fb->setLeft(true);
    fl->addWidget(fb);
    fl->addWidget(dimLabel(drive.isEmpty() ? tr("pCloud Drive wurde nicht gefunden. Ist das pCloud-Programm gestartet?")
                                           : tr("Alle PDFs im Notizordner werden in diesem Ordner gespiegelt, in beide Richtungen.")));
    v->addWidget(fw);
    // rclone
    auto *rw = new QWidget;
    auto *rl = new QVBoxLayout(rw);
    rl->setContentsMargins(0, 0, 0, 0);
    auto *rr = new QHBoxLayout;
    auto *remote = new QLineEdit(cfg.remotePath());
    remote->setObjectName("cloud-path");
    remote->setPlaceholderText(SyncConfig::defaultPath());
    auto *login = new TextButton(tr("Bei pCloud anmelden"), TextButton::Primary);
    rr->addWidget(remote, 1);
    rr->addWidget(login);
    rl->addLayout(rr);
    auto *info = dimLabel(QStandardPaths::findExecutable(sync->program).isEmpty()
                              ? sys::rcloneMissing()
                              : tr("Beim Anmelden öffnet sich dein Browser. Motiz sieht dein Passwort nicht."));
    rl->addWidget(dimLabel(tr("Ordner in deiner pCloud. Leer heißt: %1").arg(SyncConfig::defaultPath())));
    rl->addWidget(info);
    v->addWidget(rw);
    auto *sw = new QWidget;
    auto *row = new QHBoxLayout(sw);
    row->setContentsMargins(0, 0, 0, 0);
    auto *state = dimLabel(sync->message());
    auto *now = new TextButton(tr("Jetzt abgleichen"), TextButton::Tonal, "sync");
    auto *solve = new TextButton(tr("Lösen"), TextButton::Primary);
    solve->setObjectName("solve-sync");
    const auto stateText = [=] {
        state->setText(sync->message());
        solve->setVisible(sync->state() == SyncService::Error);
    };
    row->addWidget(state, 1);
    row->addWidget(solve);
    row->addWidget(now);
    stateText();
    connect(solve, &QAbstractButton::clicked, this, &Settings::solveSync);
    v->addWidget(sw);
    v->addWidget(dimLabel(tr("Wird eine Datei an zwei Stellen geändert, bleiben beide Fassungen erhalten. Gelöschtes landet im Ordner „Papierkorb“.")));
    const auto show = [=](int m) {
        sw->setVisible(m != SyncConfig::Off);
        off->setVisible(m == SyncConfig::Off);
        fw->setVisible(m == SyncConfig::Folder);
        rw->setVisible(m == SyncConfig::Rclone);
    };
    show(int(cfg.mode));
    connect(sync, &SyncService::stateChanged, state, stateText);

    const auto store = [=] {
        SyncConfig c;
        c.mode = SyncConfig::Mode(mode->value());
        c.folder = *folder;
        c.remote = SyncConfig::remoteFor(remote->text());
        remote->setText(c.remotePath());
        if (c.mode == SyncConfig::Folder && c.folder.isEmpty())
            c.mode = SyncConfig::Off;
        c.save();
    };
    const auto pickFolder = [=, this] {
        FilePicker::choose(this, FilePicker::Folder, tr("pCloud-Ordner wählen"), QFileInfo(*folder).isDir() ? *folder : drive, [=](const QString &d) {
            *folder = SyncConfig::folderFor(d, drive); // das ganze Laufwerk gewählt: eigener Ordner darin
            fb->setText(shortPath(*folder));
            store();
            sync->reload();
        });
    };
    connect(fb, &QAbstractButton::clicked, this, pickFolder);
    connect(mode, &Segments::changed, this, [=](int i) {
        show(i);
        store();
        sync->reload(); // fehlt die Anmeldung noch, sagt der Dienst das
    });
    connect(now, &QAbstractButton::clicked, this, [=] {
        store();
        sync->reload();
    });
    connect(remote, &QLineEdit::editingFinished, this, store);
    const auto loginText = [=] { login->setText(sync->loggingIn() ? tr("Abbrechen") : tr("Bei pCloud anmelden")); };
    loginText();
    if (sync->loggingIn())
        info->setText(tr("Warte auf die Anmeldung im Browser …"));
    connect(sync, &SyncService::loginChanged, info, [=](const QString &t) {
        info->setText(t);
        loginText();
    });
    connect(login, &QAbstractButton::clicked, this, [=] {
        if (sync->loggingIn())
            return sync->cancelLogin();
        store();
        sync->login();
    });
}

void Settings::help(QVBoxLayout *v, Updater *updates)
{
    v->setSpacing(4);
    const struct { const char *icon; QString title, sub; } rows[] = {
        {"pen", tr("Der Stift schreibt"), tr("Das hintere Ende radiert, die Taste am Stift schaltet kurz auf ein anderes Werkzeug.")},
        {"finger", tr("Ein Finger rollt das Papier"), tr("Zwei Finger vergrößern und verkleinern. Doppelt tippen passt die Seitenbreite an.")},
        {"undo", tr("Mit zwei Fingern tippen: rückgängig"), tr("Mit drei Fingern: wiederholen.")},
        {"clock", tr("Halten statt Rechtsklick"), tr("Auf dem Papier, auf Dateien, Tabs und Seiten öffnet langes Drücken weitere Aktionen. Auf Knöpfen zeigt es den Namen.")},
        {"palette", tr("Zweimal antippen stellt ein"), tr("Ein gewählter Stift oder ein gewähltes Werkzeug öffnet beim nächsten Antippen seine Einstellungen.")},
        {"dotsgrip", tr("Leiste verschieben"), tr("Am Griff an einen anderen Rand ziehen. Stifte lassen sich halten und umsortieren.")},
        {"wheel", tr("Schnellkreis"), tr("Ziehen verschiebt ihn, antippen klappt ihn auf, eine Aktion darin gedrückt halten tauscht sie aus.")},
        {"shapes", tr("Saubere Formen"), tr("Kreis, Linie oder Rechteck zeichnen und am Ende kurz stillhalten. Lostippen auf der Tastatur schreibt direkt hinein.")},
        {"hand", tr("Objekte antippen"), tr("Beim Schieben und mit dem Formwerkzeug wählt ein Tipp aus: dann verschieben oder an den Griffen vergrößern. Ein Doppelklick ändert den Text.")},
        {"textbigger", tr("Schrift ändern"), tr("Text oder beschriftete Form antippen, dann „Kleiner“ und „Größer“. Das geht auch beim Tippen. Passt der Text nicht mehr hinein, wächst die Form mit.")},
        {"image", tr("Bilder und PDFs einfügen"), tr("Aus dem Dateimanager auf das Papier ziehen oder kopieren und mit Strg+V einfügen. Nach dem Antippen blendet „Zuschneiden“ die Ränder aus.")},
        {"infinity", "Infinity", tr("Endlose Fläche ohne Seiten: Mit zwei Fingern oder dem Mausrad geht es beliebig weit hinein und hinaus. Unten holt „Alles zeigen“ dich zurück.")},
        {"grid", tr("Seiten sortieren"), tr("In der Seitenleiste oder Übersicht eine Seite halten und an ihren neuen Platz ziehen.")},
    };
    for (const auto &r : rows)
        v->addWidget(new InfoRow(r.icon, r.title, r.sub));
    if (Updater::possible()) {
        v->addSpacing(8);
        v->addWidget(heading(tr("Neue Versionen")));
        auto *state = dimLabel({});
        state->setObjectName("update-state");
        state->setWordWrap(true);
        auto *go = new TextButton({}, TextButton::Tonal, "sync");
        go->setObjectName("update-go");
        const auto show = [=] {
            const Updater::State s = updates->state();
            const bool there = s == Updater::Ready || s == Updater::Installed;
            const QString text = updates->message();
            state->setText(text.isEmpty() ? tr("Installiert ist Version %1.").arg(NB_VERSION) : text);
#ifdef Q_OS_WIN
            go->setText(there ? tr("Jetzt neu starten") : tr("Jetzt nachsehen"));
#else
            go->setText(s == Updater::Installed ? tr("Jetzt neu starten") : there ? tr("Jetzt installieren") : tr("Jetzt nachsehen"));
#endif
            go->setKind(there ? TextButton::Primary : TextButton::Tonal);
            go->setEnabled(s != Updater::Checking && s != Updater::Loading && s != Updater::Installing);
        };
        show();
        connect(updates, &Updater::changed, state, show);
        connect(go, &QAbstractButton::clicked, updates, [=] {
            if (updates->state() == Updater::Installed)
                emit updates->installed();
            else if (updates->state() == Updater::Ready)
                updates->install();
            else
                updates->check(true);
        });
        auto *row = new QHBoxLayout;
        row->addWidget(state, 1);
        row->addWidget(go);
        v->addLayout(row);
        auto *sw = new SwitchRow(tr("Neue Versionen selbst holen"),
#ifdef Q_OS_WIN
                                 tr("Einmal am Tag nachsehen. Eingespielt wird beim Schließen, deine Notizen bleiben unberührt."),
#else
                                 tr("Einmal am Tag nachsehen und Bescheid geben. Deine Notizen bleiben unberührt."),
#endif
                                 Updater::automatic());
        connect(sw, &QAbstractButton::toggled, this, [](bool on) { Updater::setAutomatic(on); });
        v->addWidget(sw);
    }
    v->addSpacing(8);
    v->addWidget(heading(tr("Gefällt dir Motiz?")));
    auto *tip = new QHBoxLayout;
    auto *words = dimLabel(tr("Dann gib mir gern einen Kaffee aus. Das ist freiwillig und schaltet nichts frei. Bezahlt wird im Browser über Ko-fi."));
    words->setWordWrap(true);
    tip->addWidget(words, 1);
    tip->addWidget(coffeeButton());
    v->addLayout(tip);
    v->addSpacing(8);
    v->addWidget(heading(tr("Freie Software")));
    auto *free = new QHBoxLayout;
    auto *about = dimLabel(tr("Motiz %1 steht unter der AGPL: Den Quelltext darf jeder ansehen, ändern und weitergeben. PDF: MuPDF (AGPL). Symbole: Lucide (ISC).").arg(NB_VERSION));
    about->setWordWrap(true);
    free->addWidget(about, 1);
    auto *source = new TextButton(tr("Quelltext"), TextButton::Tonal, "link");
    source->setObjectName("btn-source");
    connect(source, &QAbstractButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(NB_SOURCE_URL)); });
    free->addWidget(source);
    v->addLayout(free);
}
