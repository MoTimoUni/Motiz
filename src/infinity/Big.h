#pragma once
// Beliebig genaue Zahl für die Lage auf der endlosen Fläche. Ein double hat 53 Bit: Nach etwa 50 Verdopplungen
// des Zooms ließe sich damit kein Punkt mehr vom Nachbarn unterscheiden. Hier kommen einfach weitere Stellen dazu.

#include <QByteArray>
#include <QVector>

namespace inf {

class Big {
public:
    Big() = default;
    explicit Big(double v);                 // exakt

    bool isZero() const { return m_limbs.isEmpty(); }
    bool negative() const { return m_neg; }
    Big operator-() const;
    Big operator+(const Big &o) const;
    Big operator-(const Big &o) const { return *this + -o; }
    bool operator==(const Big &) const = default;

    Big times(double f) const;              // exakt
    Big shifted(int bits) const;            // mal 2^bits
    Big rounded(int bit) const;             // auf das nächste Vielfache von 2^bit
    Big above(int bit) const;               // Abstand zum nächstkleineren Vielfachen von 2^bit
    double value(int bits = 0) const;       // gerundet, mal 2^bits

    QByteArray bytes() const;
    static Big fromBytes(const QByteArray &b);

private:
    void trim();
    static int compare(const QVector<quint32> &a, int lowA, const QVector<quint32> &b, int lowB);

    QVector<quint32> m_limbs;               // Betrag, niederwertige Stellen zuerst, außen keine Nullen
    int m_low = 0;                          // m_limbs[0] zählt 2^(32 * m_low)
    bool m_neg = false;
};

} // namespace inf
