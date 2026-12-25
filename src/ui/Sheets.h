#pragma once
// Alles, was sich über dem Papier öffnet: Felder an Knöpfen, Menüs und große Karten mit Rückfragen.
// Es sind Kinder des Hauptfensters statt eigener Fenster: gleich groß bedienbar, gleiches Aussehen,
// und unter Wayland wie X11 an der richtigen Stelle.

#include "Widgets.h"

#include <QColor>
#include <QPointer>

class QHBoxLayout;
class QLineEdit;
class QScrollArea;

// Feld, das an einem Knopf aufgeht und beim Tippen daneben wieder verschwindet
class PopupPanel : public Surface {
    Q_OBJECT
public:
    explicit PopupPanel(QWidget *window, const QString &title = {});
    void popup(QWidget *anchor, const QRect &part = {}); // part: Teil des Ankers, z. B. ein Stift
    void popupAt(const QPoint &windowPos);
    // Möglichst neben diesem Bereich aufgehen, etwa dem Objekt, das man gerade ändert (Koordinaten von w)
    void keepClear(const QWidget *w, const QRect &r);
    void setTitle(const QString &t);
    void reopen();                        // nach hide(): dort weiter, wo es war
    static void closeCurrent();
    static PopupPanel *current();
    static void keyboardMoved();          // Bildschirmtastatur auf oder zu: ausweichen

protected:
    bool eventFilter(QObject *o, QEvent *e) override;
    void hideEvent(QHideEvent *e) override;
    void refit();
    QVBoxLayout *m_box;

private:
    void open();
    void place();
    QPointer<QWidget> m_anchor;
    QRect m_clear;
    QRect m_part, m_at;                   // Anker in Fensterkoordinaten, bis zum Rand seiner Leiste
    int m_side = 0;
    QWidget *m_content;
    QScrollArea *m_scroll;
    QLabel *m_title;
};

struct MenuItem {
    QString icon, text;
    std::function<void()> run;
    bool enabled = true, checked = false, danger = false;
    QVector<MenuItem> children;
    QString sub;
};

class Menu : public PopupPanel {
    Q_OBJECT
public:
    // Leerer Eintrag = Trennlinie. columns > 1 zeigt Kacheln statt Zeilen.
    static Menu *open(QWidget *anchor, const QVector<MenuItem> &items, const QString &title = {}, int columns = 1, const QRect &part = {});
    static Menu *openAt(QWidget *window, const QPoint &pos, const QVector<MenuItem> &items, const QString &title = {}, int columns = 1);
    TouchButton *row(const QString &text) const; // für Tests
private:
    Menu(QWidget *window, const QVector<MenuItem> &items, const QString &title, int columns);
};

// Große Karte in der Mitte, der Rest wird abgedunkelt
class Sheet : public QWidget {
    Q_OBJECT
public:
    // height 0: so hoch wie der Inhalt. scroll: Inhalt wischbar machen
    Sheet(QWidget *window, const QString &title, int width = 460, int height = 0, bool scroll = false);
    QVBoxLayout *body() const { return m_body; }
    QHBoxLayout *head() const { return m_head; }
    TextButton *addButton(const QString &text, TextButton::Kind kind, const std::function<void()> &f);
    void open();
    void done();                          // schließen, das Fenster löscht sich selbst
    void place();
    std::function<void()> dismissed;      // über X, Escape oder Tippen daneben geschlossen
    static Sheet *active();

    static void ask(QWidget *w, const QString &title, const QString &label, const QString &value, const QString &ok,
                    const std::function<void(const QString &)> &f, bool password = false);
    // Auswahl aus großen Zeilen mit Erklärung darunter; Antippen schließt und führt aus. files: worum es geht, wischbar
    static Sheet *choose(QWidget *w, const QString &title, const QString &text, const QVector<MenuItem> &items, const QStringList &files = {});
    // Rückfrage, wartet auf die Antwort
    static bool confirm(QWidget *w, const QString &title, const QString &text, const QString &ok, bool danger = false);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    bool event(QEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void dismiss();
    Surface *m_card;
    QVBoxLayout *m_body;
    QHBoxLayout *m_head, *m_foot;
    int m_w, m_h;
    double m_dim = 1;
    bool m_down = false, m_done = false;
};

void pickColor(QWidget *w, const QColor &start, const std::function<void(const QColor &)> &f);
