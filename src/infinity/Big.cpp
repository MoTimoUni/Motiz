#include "Big.h"

#include <QDataStream>
#include <QIODevice>
#include <algorithm>
#include <cmath>

namespace inf {

static int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

Big::Big(double v)
{
    if (v == 0 || !std::isfinite(v))
        return;
    int e = 0;
    const quint64 m = quint64(std::ldexp(std::frexp(std::abs(v), &e), 53)); // v = m * 2^(e - 53)
    m_neg = v < 0;
    const int at = e - 53;
    m_low = floorDiv(at, 32);
    const int s = at - 32 * m_low;
    const quint64 lo = m << s, hi = s ? m >> (64 - s) : 0;
    m_limbs = {quint32(lo), quint32(lo >> 32), quint32(hi)};
    trim();
}

void Big::trim()
{
    while (!m_limbs.isEmpty() && !m_limbs.last())
        m_limbs.removeLast();
    int n = 0;
    while (n < m_limbs.size() && !m_limbs[n])
        ++n;
    if (n) {
        m_limbs.remove(0, n);
        m_low += n;
    }
    if (m_limbs.isEmpty()) {
        m_low = 0;
        m_neg = false;
    }
}

Big Big::operator-() const
{
    Big r = *this;
    r.m_neg = !m_neg && !isZero();
    return r;
}

int Big::compare(const QVector<quint32> &a, int la, const QVector<quint32> &b, int lb)
{
    const auto at = [](const QVector<quint32> &v, int low, int i) { return i >= low && i - low < v.size() ? v[i - low] : 0u; };
    for (int i = int(std::max(la + a.size(), lb + b.size())) - 1, end = std::min(la, lb); i >= end; --i)
        if (const quint32 x = at(a, la, i), y = at(b, lb, i); x != y)
            return x < y ? -1 : 1;
    return 0;
}

Big Big::operator+(const Big &o) const
{
    if (isZero())
        return o;
    if (o.isZero())
        return *this;
    const Big *a = this, *b = &o;
    const bool same = m_neg == o.m_neg;
    if (!same) {
        const int c = compare(m_limbs, m_low, o.m_limbs, o.m_low);
        if (!c)
            return {};
        if (c < 0)
            std::swap(a, b); // vom Größeren abziehen
    }
    Big r;
    r.m_neg = a->m_neg;
    r.m_low = std::min(a->m_low, b->m_low);
    const int top = int(std::max(a->m_low + a->m_limbs.size(), b->m_low + b->m_limbs.size()));
    r.m_limbs.resize(top - r.m_low + 1);
    const auto at = [](const Big &v, int i) { return i >= v.m_low && i - v.m_low < v.m_limbs.size() ? qint64(v.m_limbs[i - v.m_low]) : 0; };
    qint64 carry = 0;
    for (int i = r.m_low; i <= top; ++i) {
        qint64 v = at(*a, i) + (same ? at(*b, i) : -at(*b, i)) + carry;
        carry = v >> 32; // auch bei negativen Zahlen abgerundet
        r.m_limbs[i - r.m_low] = quint32(v);
    }
    r.trim();
    return r;
}

Big Big::shifted(int bits) const
{
    if (isZero() || !bits)
        return *this;
    Big r = *this;
    const int whole = floorDiv(bits, 32), s = bits - 32 * whole;
    r.m_low += whole;
    if (s) {
        r.m_limbs << 0;
        for (int i = int(r.m_limbs.size()) - 1; i >= 0; --i)
            r.m_limbs[i] = (r.m_limbs[i] << s) | (i ? r.m_limbs[i - 1] >> (32 - s) : 0);
    }
    r.trim();
    return r;
}

Big Big::times(double f) const
{
    if (isZero() || f == 0 || !std::isfinite(f))
        return {};
    int e = 0;
    const quint64 m = quint64(std::ldexp(std::frexp(std::abs(f), &e), 53));
    Big r;
    r.m_low = m_low;
    r.m_neg = m_neg != (f < 0);
    r.m_limbs.resize(m_limbs.size() + 2);
    for (int k = 0; k < 2; ++k) {
        const quint64 d = k ? m >> 32 : m & 0xffffffffu;
        quint64 carry = 0;
        for (int i = 0; i + k < r.m_limbs.size(); ++i) {
            const quint64 v = quint64(r.m_limbs[i + k]) + (i < m_limbs.size() ? d * m_limbs[i] : 0) + carry;
            r.m_limbs[i + k] = quint32(v);
            carry = v >> 32;
        }
    }
    r.trim();
    return r.shifted(e - 53);
}

Big Big::above(int bit) const
{
    Big r = *this;
    r.m_neg = false;
    const int limb = floorDiv(bit, 32), s = bit - 32 * limb;
    const int keep = limb - m_low; // so viele ganze Stellen liegen darunter
    if (keep < 0) {
        r = {};
    } else if (keep < r.m_limbs.size()) {
        r.m_limbs[keep] &= (1u << s) - 1;
        r.m_limbs.resize(keep + 1);
    }
    r.trim();
    if (m_neg && !r.isZero())
        r = Big(1).shifted(bit) - r;
    return r;
}

Big Big::rounded(int bit) const
{
    const Big half = *this + Big(1).shifted(bit - 1);
    return half - half.above(bit);
}

double Big::value(int bits) const
{
    double v = 0;
    const int n = int(m_limbs.size()), from = std::max(0, n - 3);
    for (int i = n - 1; i >= from; --i)
        v = v * 4294967296.0 + m_limbs[i];
    v = std::ldexp(v, 32 * (m_low + from) + bits);
    return m_neg ? -v : v;
}

QByteArray Big::bytes() const
{
    QByteArray b;
    QDataStream s(&b, QIODevice::WriteOnly);
    s << qint32(m_low) << m_neg;
    for (quint32 l : m_limbs)
        s << l;
    return b;
}

Big Big::fromBytes(const QByteArray &b)
{
    Big r;
    QDataStream s(b);
    qint32 low = 0;
    s >> low >> r.m_neg;
    r.m_low = low;
    while (!s.atEnd()) {
        quint32 l = 0;
        s >> l;
        r.m_limbs << l;
    }
    r.trim();
    return r;
}

} // namespace inf
