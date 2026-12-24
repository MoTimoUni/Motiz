#pragma once
// Startseite: Papier antippen und losschreiben, PDF öffnen, zuletzt benutzte Dateien und Ordner.

#include "Files.h"

class QBoxLayout;

class StartPage : public QWidget {
    Q_OBJECT
public:
    explicit StartPage(QWidget *parent = nullptr);
    void refresh();
    // Ordner, in dem neue Notizen landen
    QString targetFolder() const;
    void setTab(int t);                   // 0 zuletzt, 1 eigene Notizen, 2 pCloud
    void reveal(const QString &path);     // Ordner einer Datei zeigen
    FileGrid *grid() const { return m_grid; }
    static void addRecent(const QString &path);
    static void replaceRecent(const QString &from, const QString &to);

signals:
    void newNote(int paper);              // Template::Kind
    void newNoteWithTemplate(QWidget *anchor);
    void openPdf();
    void openFile(const QString &path);
    void openSettings(bool cloud);
    void message(const QString &text);

protected:
    void resizeEvent(QResizeEvent *e) override;
    void paintEvent(QPaintEvent *) override;

private:
    void fill();
    void arrange();
    void menu(const QString &path, const QRect &part);
    QBoxLayout *m_main, *m_railBox;
    QWidget *m_rail, *m_papers;
    QLabel *m_brand, *m_title, *m_empty;
    QVector<TextButton *> m_nav;
    TextButton *m_settings, *m_coffee;
    IconButton *m_up, *m_newFolder;
    QLineEdit *m_filter;
    FileGrid *m_grid;
    int m_tab = 0;
    bool m_narrow = false;
    QString m_dir[3];                     // [1] eigene Notizen, [2] pCloud
};
