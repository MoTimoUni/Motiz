#pragma once
// Startseite: Papier antippen und losschreiben, PDF öffnen, zuletzt benutzte Dateien und Ordner.

#include "Files.h"

class FileSearch;
class QBoxLayout;

class StartPage : public QWidget {
    Q_OBJECT
public:
    explicit StartPage(QWidget *parent = nullptr);
    void refresh();
    // Ordner, in dem neue Notizen landen
    QString targetFolder() const;
    int tab() const { return m_tab; }
    void setTab(int t);                   // 0 zuletzt, 1 eigene Notizen, 2 pCloud
    void reveal(const QString &path);     // Ordner einer Datei zeigen
    FileGrid *grid() const { return m_grid; }
    QLineEdit *searchField() const { return m_filter; }
    FileSearch *results() const { return m_find; }
    void setKeyboard(int height);         // die Bildschirmtastatur verdeckt unten so viel
    static constexpr int kNarrow = 900;   // schmaler steht die Leiste oben statt links
    bool railOpen() const { return m_open; }
    void setRailOpen(bool on);            // eingeklappt bleiben die Symbole
    static void addRecent(const QString &path);
    static void replaceRecent(const QString &from, const QString &to);

signals:
    void newNote(int paper);              // Template::Kind
    void newEndless();                    // Infinity
    void newNoteWithTemplate(QWidget *anchor);
    void openPdf();
    void openFile(const QString &path);
    void openHit(const QString &path, int page, int nth, const QString &needle); // Textstelle aus der Suche
    void openSettings(bool cloud);
    void message(const QString &text);

protected:
    void resizeEvent(QResizeEvent *e) override;
    void paintEvent(QPaintEvent *) override;

private:
    void fill();
    bool topOfCloud() const;              // in pCloud, aber noch in keinem eigenen Ordner
    void startSearch();
    void showFolder(const QString &path);
    void endSearch();
    void arrange();
    void menu(const QString &path, const QRect &part);
    QBoxLayout *m_main, *m_railBox;
    QWidget *m_rail, *m_papers, *m_new;
    QVBoxLayout *m_content;
    QLabel *m_brand, *m_title, *m_empty;
    QVector<TextButton *> m_nav;
    TextButton *m_settings, *m_coffee;
    IconButton *m_up, *m_view, *m_newFolder, *m_clear;
    QLineEdit *m_filter;
    FileGrid *m_grid;
    FileSearch *m_find;
    QTimer m_delay;
    QString m_searched;                   // wonach die Liste gerade zeigt
    int m_tab = 0;
    bool m_narrow = false, m_open = true;
    QString m_dir[3];                     // [1] eigene Notizen, [2] pCloud
};
