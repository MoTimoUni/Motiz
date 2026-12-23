#include "SettingsDialog.h"

#include "Panels.h"
#include "Theme.h"
#include "core/Document.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabWidget>
#include <QVBoxLayout>

static QLabel *dim(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("dim");
    l->setWordWrap(true);
    return l;
}

SettingsDialog::SettingsDialog(ToolState *t, SyncService *sync, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Einstellungen"));
    setMinimumWidth(500);
    auto *v = new QVBoxLayout(this);
    auto *tabs = new QTabWidget;
    tabs->addTab(writingPage(t), tr("Schreiben"));
    tabs->addTab(cloudPage(sync), tr("Ablage und pCloud"));
    v->addWidget(tabs);
    auto *ok = new QPushButton(tr("Fertig"));
    ok->setDefault(true);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    v->addWidget(ok, 0, Qt::AlignRight);
}

QWidget *SettingsDialog::writingPage(ToolState *t)
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setSpacing(12);
    auto *smooth = new ValueSlider(tr("Glättung der Handschrift"), 0, 85, " %", 0, false);
    smooth->setValue(t->smoothing * 100);
    connect(smooth, &ValueSlider::changed, this, [t](double x) { t->smoothing = x / 100; t->changed(); });
    v->addWidget(smooth);
    // 0,4 = leichter Druck genügt ... 2,5 = man muss fest aufdrücken
    auto *press = new ValueSlider(tr("Nötiger Druck (links leicht, rechts fest)"), 0.4, 2.5, "", 1, true);
    press->setValue(t->pressureGamma);
    connect(press, &ValueSlider::changed, this, [t](double x) { t->pressureGamma = x; t->changed(); });
    v->addWidget(press);
    auto *f = new QFormLayout;
    auto *barrel = new QComboBox;
    barrel->addItem(tr("Radieren"), int(Tool::Eraser));
    barrel->addItem(tr("Auswählen"), int(Tool::Select));
    barrel->addItem(tr("Verschieben"), int(Tool::Hand));
    barrel->addItem(tr("PDF-Text markieren"), int(Tool::TextMark));
    barrel->setCurrentIndex(std::max(0, barrel->findData(int(t->barrelTool))));
    connect(barrel, &QComboBox::currentIndexChanged, this, [=] { t->barrelTool = Tool(barrel->currentData().toInt()); t->changed(); });
    f->addRow(tr("Stifttaste"), barrel);
    v->addLayout(f);
    const auto check = [&](const QString &text, bool on, const std::function<void(bool)> &fn) {
        auto *c = new QCheckBox(text);
        c->setChecked(on);
        connect(c, &QCheckBox::toggled, this, fn);
        v->addWidget(c);
    };
    check(tr("Kurz stillhalten macht aus Gezeichnetem eine saubere Form"), t->holdToShape, [t](bool on) { t->holdToShape = on; t->changed(); });
    check(tr("Mit dem Finger zeichnen (sonst scrollt er)"), t->fingerDraws, [t](bool on) { t->fingerDraws = on; t->changed(); });
    check(tr("Schnellkreis anzeigen"), QSettings().value("wheel/visible", true).toBool(), [this](bool on) {
        QSettings().setValue("wheel/visible", on);
        emit wheelVisible(on);
    });
    check(tr("Dunkle Oberfläche"), theme::dark(), [this](bool on) { emit darkChanged(on); });
    v->addWidget(dim(tr("Finger: ein Finger scrollt, zwei zoomen. Mit zwei Fingern tippen macht rückgängig, mit drei wiederholt. Doppeltippen passt die Breite an.")));
    v->addStretch();
    return w;
}

QWidget *SettingsDialog::cloudPage(SyncService *sync)
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setSpacing(12);
    const auto pathRow = [&](const QString &value) {
        auto *r = new QHBoxLayout;
        auto *e = new QLineEdit(value);
        auto *b = new QPushButton(tr("Ändern …"));
        b->setAutoDefault(false);
        r->addWidget(e, 1);
        r->addWidget(b);
        v->addLayout(r);
        return qMakePair(e, b);
    };
    v->addWidget(new QLabel(tr("Ordner für eigene Notizen")));
    const auto lib = pathRow(paths::library());
    lib.first->setReadOnly(true);
    connect(lib.second, &QPushButton::clicked, this, [=, this] {
        const QString d = QFileDialog::getExistingDirectory(this, tr("Ordner für eigene Notizen"), paths::library());
        if (d.isEmpty())
            return;
        paths::setLibrary(d);
        lib.first->setText(d);
        sync->reload();
        emit libraryChanged();
    });

    SyncConfig cfg = SyncConfig::load();
    v->addWidget(new QLabel(tr("Abgleich mit pCloud")));
    auto *mode = new QComboBox;
    mode->addItem(tr("Aus"));
    mode->addItem(tr("Über pCloud Drive (pCloud-Programm läuft)"));
    mode->addItem(tr("Direkt anmelden (ohne pCloud-Programm)"));
    mode->setCurrentIndex(int(cfg.mode));
    v->addWidget(mode);

    auto *stack = new QStackedWidget;
    stack->addWidget(dim(tr("Deine Notizen bleiben nur auf diesem Gerät. PDFs aus pCloud Drive kannst du trotzdem direkt öffnen.")));
    // Ordner
    auto *fw = new QWidget;
    auto *fl = new QVBoxLayout(fw);
    fl->setContentsMargins(0, 0, 0, 0);
    auto *fr = new QHBoxLayout;
    const QString drive = findPCloudDrive();
    auto *folder = new QLineEdit(cfg.folder.isEmpty() && !drive.isEmpty() ? drive + "/Notizblatt" : cfg.folder);
    folder->setPlaceholderText("~/pCloudDrive/Notizblatt");
    auto *fb = new QPushButton(tr("Wählen …"));
    fb->setAutoDefault(false);
    fr->addWidget(folder, 1);
    fr->addWidget(fb);
    fl->addLayout(fr);
    fl->addWidget(dim(drive.isEmpty() ? tr("pCloud Drive wurde nicht gefunden. Ist das pCloud-Programm gestartet?")
                                      : tr("Alle PDFs im Notizordner werden in diesem Ordner gespiegelt, in beide Richtungen.")));
    stack->addWidget(fw);
    // rclone
    auto *rw = new QWidget;
    auto *rl = new QVBoxLayout(rw);
    rl->setContentsMargins(0, 0, 0, 0);
    auto *rr = new QHBoxLayout;
    auto *remote = new QLineEdit(cfg.remote.isEmpty() ? "Notizblatt" : cfg.remote.section(':', 1));
    remote->setToolTip(tr("Ordner in deiner pCloud"));
    auto *login = new QPushButton(tr("Bei pCloud anmelden"));
    login->setAutoDefault(false);
    rr->addWidget(remote, 1);
    rr->addWidget(login);
    rl->addLayout(rr);
    auto *info = dim(QStandardPaths::findExecutable("rclone").isEmpty()
                         ? tr("Dafür wird das Paket „rclone“ gebraucht: sudo apt install rclone")
                         : tr("Beim Anmelden öffnet sich dein Browser. Notizblatt sieht dein Passwort nicht."));
    rl->addWidget(info);
    stack->addWidget(rw);
    stack->setCurrentIndex(int(cfg.mode));
    v->addWidget(stack);

    auto *row = new QHBoxLayout;
    auto *state = dim(sync->message());
    auto *now = new QPushButton(tr("Jetzt abgleichen"));
    now->setAutoDefault(false);
    row->addWidget(state, 1);
    row->addWidget(now);
    v->addLayout(row);
    v->addWidget(dim(tr("Wird eine Datei an zwei Stellen geändert, bleiben beide Fassungen erhalten. Gelöschtes landet im Ordner „Papierkorb“.")));
    v->addStretch();
    connect(sync, &SyncService::stateChanged, state, [=] { state->setText(sync->message()); });

    const auto store = [=] {
        SyncConfig c;
        c.mode = SyncConfig::Mode(mode->currentIndex());
        c.folder = folder->text().trimmed();
        if (c.folder.startsWith("~"))
            c.folder.replace(0, 1, QDir::homePath());
        c.remote = "notizblatt-pcloud:" + remote->text().trimmed();
        if (c.mode == SyncConfig::Folder && c.folder.isEmpty())
            c.mode = SyncConfig::Off;
        c.save();
    };
    connect(mode, &QComboBox::activated, this, [=](int i) {
        stack->setCurrentIndex(i);
        store();
        // Beim direkten Weg erst nach der Anmeldung loslegen
        if (i != SyncConfig::Rclone)
            sync->reload();
    });
    connect(now, &QPushButton::clicked, this, [=] {
        store();
        sync->reload();
    });
    connect(folder, &QLineEdit::editingFinished, this, store);
    connect(remote, &QLineEdit::editingFinished, this, store);
    connect(fb, &QPushButton::clicked, this, [=, this] {
        const QString d = QFileDialog::getExistingDirectory(this, tr("pCloud-Ordner wählen"), drive.isEmpty() ? QDir::homePath() : drive);
        if (!d.isEmpty()) {
            folder->setText(d);
            store();
            sync->reload();
        }
    });
    connect(login, &QPushButton::clicked, this, [=, this] {
        if (m_login)
            return;
        m_login = new QProcess(this);
        login->setEnabled(false);
        info->setText(tr("Warte auf die Anmeldung im Browser …"));
        connect(m_login, &QProcess::finished, this, [=, this](int code) {
            login->setEnabled(true);
            m_login->deleteLater();
            m_login = nullptr;
            if (code == 0) {
                info->setText(tr("Angemeldet."));
                store();
                sync->reload();
            } else {
                info->setText(tr("Anmeldung nicht abgeschlossen. Bitte noch einmal versuchen."));
            }
        });
        connect(m_login, &QProcess::errorOccurred, this, [=, this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                m_login->deleteLater();
                m_login = nullptr;
                login->setEnabled(true);
                info->setText(tr("rclone fehlt. Installieren mit: sudo apt install rclone"));
            }
        });
        // rclone öffnet den Browser selbst und legt den Zugang in seiner eigenen Konfiguration ab
        m_login->start("rclone", {"config", "create", "notizblatt-pcloud", "pcloud"});
    });
    return w;
}
