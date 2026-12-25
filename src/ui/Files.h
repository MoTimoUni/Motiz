#pragma once
// Dateien zum Antippen: Vorschaukarten für die Startseite und die eigene Dateiauswahl
// (die des Systems ist für die Maus gemacht).

#include "Sheets.h"

#include <QFileInfo>
#include <QListView>
#include <QPixmap>
#include <QPointer>
#include <QThreadPool>

class PdfSource;
class QStandardItemModel;

// Vorschaubilder im Hintergrund, auf der Platte gemerkt
class Thumbs : public QObject {
    Q_OBJECT
public:
    static Thumbs *get();
    ~Thumbs() override;
    QPixmap of(const QFileInfo &f);       // leer: kommt noch (ready) oder geht nicht
signals:
    void ready(const QString &path);
private:
    explicit Thumbs(QObject *p) : QObject(p) { m_pool.setMaxThreadCount(2); }
    QHash<QString, QPixmap> m_map;
    QSet<QString> m_asked;
    QThreadPool m_pool;
};

class FileGrid : public QListView {
    Q_OBJECT
public:
    // menu: jede Karte bekommt „⋯“
    explicit FileGrid(bool menu, QWidget *parent = nullptr);
    void setFiles(const QVector<QFileInfo> &files);
    int count() const;
    QRect cardRect(int row) const;        // in Koordinaten dieses Widgets
    QRect menuRect(int row) const;
    QString path(int row) const;
    // Zeilen statt Karten. Gilt für alle Dateilisten und bleibt gemerkt
    void setList(bool on);
    bool isList() const { return m_list; }
    static bool wantsList();
    IconButton *viewButton();             // schaltet zwischen beiden um
signals:
    void picked(const QString &path, bool dir);
    void menuRequested(const QString &path, const QRect &part);
protected:
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
private:
    void fit();
    bool m_menu, m_list = wantsList();
    QStandardItemModel *m_model;
    QPointer<IconButton> m_button;
};

// Übliche Orte
struct Place {
    QString icon, name, path;
};
QVector<Place> places();
QString shortPath(const QString &path);
QString friendlyTime(const QDateTime &t); // „Heute, 16:39“
QVector<QFileInfo> listFolder(const QString &dir, const QStringList &patterns);
QStringList recentFiles();

class FilePicker : public Sheet {
    Q_OBJECT
public:
    enum Mode { Pdf, Image, Folder, Save };
    // done bekommt den Pfad; bei Abbruch wird es nicht aufgerufen. start: Ordner, beim Speichern Pfad samt Namen
    static FilePicker *choose(QWidget *w, Mode m, const QString &title, const QString &start, const std::function<void(const QString &)> &done);
    void enter(const QString &dir);       // leer: zuletzt benutzt
    FileGrid *grid() const { return m_grid; }
    QString folder() const { return m_dir; }
private:
    FilePicker(QWidget *w, Mode m, const QString &title, const QString &start, const std::function<void(const QString &)> &done);
    void fill();
    void showPath();
    bool eventFilter(QObject *o, QEvent *e) override;
    void openSystemDialog();              // Explorer unter Windows
    void accept(const QString &path, bool replace = false);
    Mode m_mode;
    std::function<void(const QString &)> m_f;
    QString m_dir;
    FileGrid *m_grid;
    QLabel *m_crumb, *m_empty;
    IconButton *m_up, *m_mk;
    QLineEdit *m_name = nullptr;
    QVector<QPair<QString, TextButton *>> m_places;
};

// Seiten einer PDF aussuchen: Vorschaubilder antippen oder „1-3, 8“ eintippen
class PagePicker : public Sheet {
    Q_OBJECT
public:
    // done bekommt die Seiten in der Reihenfolge der Datei, bei Abbruch wird es nicht aufgerufen
    using Done = std::function<void(const QVector<int> &pages, int perSheet)>;
    // sheets: auch „2, 3 oder 4 pro Blatt“ anbieten, sonst ist perSheet immer 1
    static PagePicker *choose(QWidget *w, const QString &title, const std::shared_ptr<PdfSource> &src, bool sheets, const Done &done);
    QVector<int> chosen() const;
    QRect cardRect(int page) const;      // Vorschaubild samt Nummer, in Koordinaten der Liste
    QListView *list() const { return m_list; }
    static QVector<int> parse(const QString &text, int count);
    static QString text(const QVector<int> &pages);
private:
    PagePicker(QWidget *w, const QString &title, const std::shared_ptr<PdfSource> &src, bool sheets, const Done &done);
    int perSheet() const { return m_sheets && m_sheets->value() > 0 ? m_sheets->value() + 1 : 1; }
    void refresh();                      // Beschriftung der Knöpfe
    void setChosen(const QVector<int> &pages, bool typed);
    bool eventFilter(QObject *o, QEvent *e) override;
    QListView *m_list;
    QLineEdit *m_edit;
    TextButton *m_all, *m_ok;
    Segments *m_sheets = nullptr;
    int m_last = -1;
};
