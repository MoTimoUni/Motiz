#pragma once
// Bildschirmtastatur für Textfelder. Erscheint, wenn ein Feld mit Stift oder Finger angetippt wird,
// und verschwindet, sobald eine echte Tastatur benutzt wird.

#include <QBasicTimer>
#include <QHash>
#include <QWidget>

class Keyboard : public QWidget {
    Q_OBJECT
public:
    explicit Keyboard(QWidget *root);
    ~Keyboard() override;
    static Keyboard *widget();
    static int height();                  // sichtbare Höhe, sonst 0
    static bool enabled();
    static void setEnabled(bool on);
    void popup();
    void dismiss();
    QPointF keyCenter(const QString &text) const; // für Tests

signals:
    void heightChanged(int h);

protected:
    bool event(QEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void timerEvent(QTimerEvent *e) override;

private:
    enum Code { Char, Back, Enter, Shift, Left, Right, Space, Symbols, Math, Hide };
    struct Key {
        QRectF r;
        Code code;
        QString text;
    };
    void build();
    void place();
    int keyAt(const QPointF &p) const;
    void press(int id, const QPointF &p);
    void release(int id);
    void fire(const Key &k);
    void send(int key, const QString &text);
    void focusMoved(QWidget *w);
    static bool wantsText(QWidget *w);

    QVector<Key> m_keys;
    QHash<int, int> m_down;               // Finger -> Taste
    int m_page = 0, m_shift = 0;          // Shift: 1 einmal, 2 fest
    qint64 m_shiftTime = 0;
    bool m_touch = false;                 // zuletzt mit Stift oder Finger bedient
    QBasicTimer m_repeat;
    int m_repeatKey = -1;
};
