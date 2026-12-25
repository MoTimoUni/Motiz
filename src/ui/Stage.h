#pragma once
// Teile, die über dem Papier schweben: Seiten- und Zoomfeld, Seitenübersicht, kurze Meldungen.

#include "Sheets.h"
#include "Sidebar.h"

class Toast : public QWidget {
    Q_OBJECT
public:
    explicit Toast(QWidget *root);
    void say(const QString &text, int ms, const QString &action = {}, const std::function<void()> &f = {});
    void place();
    void setBottom(int px) { m_bottom = px; place(); }
    QString text() const { return m_text; }
    TextButton *button() const { return m_btn; }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QString m_text;
    TextButton *m_btn;
    std::function<void()> m_f;
    QTimer m_timer;
    int m_bottom = 20;
};

class JumpPanel : public PopupPanel {
    Q_OBJECT
public:
    JumpPanel(Canvas *c, QWidget *window);
    void prepare();
signals:
    void overview();
    void marks();                         // Liste der Lesezeichen
private:
    void refreshMarks();
    Canvas *m_c;
    ValueSlider *m_s;
    TextButton *m_mark, *m_marks;
};

class ZoomPanel : public PopupPanel {
    Q_OBJECT
public:
    ZoomPanel(Canvas *c, QWidget *window);
    void prepare();
private:
    Canvas *m_c;
    ValueSlider *m_s;
    SwitchRow *m_two;
};

// Alle Seiten auf einen Blick, über die ganze Fläche
class Overview : public QWidget {
    Q_OBJECT
public:
    Overview(Canvas *c, QWidget *parent);
    void open();
    PageGrid *grid() const { return m_grid; }
signals:
    void removePages(const QVector<int> &pages);
    void addPage(QWidget *anchor);
    void pageMenu(QWidget *anchor);
    void closed();
protected:
    void paintEvent(QPaintEvent *) override;
    void hideEvent(QHideEvent *) override;
private:
    void refresh();
    Canvas *m_c;
    PageGrid *m_grid;
    QLabel *m_title;
    TextButton *m_select, *m_all;
    QVector<IconButton *> m_tools;
};
