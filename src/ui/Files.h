#pragma once
// Dateien zum Antippen: Vorschaukarten für die Startseite und die eigene Dateiauswahl
// (die des Systems ist für die Maus gemacht).

#include "Sheets.h"

#include <QFileInfo>
#include <QListView>
#include <QPixmap>
#include <QThreadPool>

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
signals:
    void picked(const QString &path, bool dir);
    void menuRequested(const QString &path, const QRect &part);
protected:
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
private:
    bool m_menu;
    QStandardItemModel *m_model;
};

// Übliche Orte
struct Place {
    QString icon, name, path;
};
QVector<Place> places();
QString shortPath(const QString &path);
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
    void accept(const QString &path);
    Mode m_mode;
    std::function<void(const QString &)> m_f;
    QString m_dir;
    FileGrid *m_grid;
    QLabel *m_crumb, *m_empty;
    IconButton *m_up, *m_mk;
    QLineEdit *m_name = nullptr;
    QVector<QPair<QString, TextButton *>> m_places;
};
