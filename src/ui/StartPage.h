#pragma once
// Startseite: neue Notiz, PDF öffnen, zuletzt benutzte Dateien und Ordner.

#include <QHash>
#include <QPixmap>
#include <QThreadPool>
#include <QWidget>

class QListView;
class QStandardItemModel;
class QTabBar;
class QLabel;
class QLineEdit;
class QToolButton;

class StartPage : public QWidget {
    Q_OBJECT
public:
    explicit StartPage(QWidget *parent = nullptr);
    ~StartPage() override;
    void refresh();
    // Ordner, in dem neue Notizen landen
    QString targetFolder() const;
    static void addRecent(const QString &path);
    static void replaceRecent(const QString &from, const QString &to);

signals:
    void newNote();
    void newNoteWithTemplate(QWidget *anchor);
    void openPdf();
    void openFile(const QString &path);
    void openSettings();
    void message(const QString &text);

private:
    void fill();
    void thumb(const QString &path);
    void menu(const QPoint &p);
    QToolButton *card(const QString &icon, const QString &text);
    QTabBar *m_tabs;
    QListView *m_list;
    QStandardItemModel *m_model;
    QLabel *m_crumb, *m_empty;
    QToolButton *m_up, *m_newFolder;
    QLineEdit *m_filter;
    QString m_dir[3];                 // [1] eigene Notizen, [2] pCloud
    QHash<QString, QPixmap> m_thumbs; // Pfad|Zeit -> Bild
    QThreadPool m_pool;
};
