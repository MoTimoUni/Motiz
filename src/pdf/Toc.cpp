#include "Toc.h"

#include "core/Language.h"

#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

QString markName(const PageState &p, int index) { return p.mark.isEmpty() ? lang::t("Seite %1").arg(index + 1) : p.mark; }

static bool isPdf(const PageState &p) { return p.src && !p.blank; }

// Die PDF, mit der das Dokument angefangen hat
static PdfSource *origin(const DocState &st)
{
    if (st.primary && !st.primary->createdByUs())
        return st.primary.get();
    return !st.pages.isEmpty() && isPdf(*st.pages.first()) ? st.pages.first()->src.get() : nullptr;
}

bool toc::startsWithPdf(const DocState &st) { return origin(st); }

bool toc::hasOutline(const DocState &st)
{
    PdfSource *o = origin(st);
    return o && !o->outline().isEmpty();
}

QVector<TocEntry> toc::outline(const DocState &st, bool added)
{
    QVector<QVector<TocEntry>> parts; // je oberstem Eintrag samt Unterpunkten
    QHash<PdfSource *, QHash<int, int>> where;
    QVector<PdfSource *> order;
    for (int i = 0; i < st.pages.size(); ++i) {
        const PageState &p = *st.pages[i];
        if (!isPdf(p) || (added && p.src == st.primary))
            continue;
        if (!where.contains(p.src.get()))
            order << p.src.get();
        if (auto &m = where[p.src.get()]; !m.contains(p.srcPage))
            m.insert(p.srcPage, i);
    }
    for (PdfSource *s : std::as_const(order)) {
        const QHash<int, int> &at = where[s];
        const QVector<OutlineEntry> all = s->outline();
        // Von hinten: Was auf gelöschte Seiten zeigt, fällt weg, außer es hat noch Unterpunkte
        QVector<TocEntry> keep;
        QVector<int> child; // Zielseite des nächsten Unterpunkts je Ebene
        for (int i = int(all.size()) - 1; i >= 0; --i) {
            const OutlineEntry &e = all[i];
            const int below = child.size() > e.level + 1 ? child[e.level + 1] : -1;
            const bool own = at.contains(e.page);
            child.resize(e.level + 1, -1);
            if (e.title.isEmpty() || (!own && below < 0))
                continue;
            const int page = own ? at[e.page] : below;
            keep.prepend({e.title, e.level, page, own && st.pages[page]->rot == 0 ? e.y : 0});
            child[e.level] = page;
        }
        for (const TocEntry &e : std::as_const(keep)) {
            if (e.level == 0 || parts.isEmpty())
                parts << QVector<TocEntry>{};
            parts.last() << e;
        }
    }
    std::stable_sort(parts.begin(), parts.end(), [](const auto &a, const auto &b) { return a.first().page < b.first().page; });
    QVector<TocEntry> out;
    for (const auto &p : std::as_const(parts))
        out += p;
    return out;
}

// ---------------------------------------------------------------- Überschriften

namespace {

struct Line {
    int page;
    TextLine t;
    int number = 0;     // Tiefe der Nummer: 1 bei „2“, 2 bei „2.3“; 0 ohne
    bool word = false;  // „Kapitel 3“, „Übung 2“
    int level = 0;
};

int letters(const QString &s) { return int(std::count_if(s.begin(), s.end(), [](QChar c) { return c.isLetter(); })); }

bool hasWord(const QString &s)
{
    int run = 0;
    for (const QChar c : s)
        if ((run = c.isLetter() ? run + 1 : 0) >= 3)
            return true;
    return false;
}

// Zum Vergleichen: ohne Zahlen und Satzzeichen, damit „Kapitel 1 … 12“ und „Kapitel 1 … 13“ gleich sind
QString key(const QString &s)
{
    QString k;
    for (const QChar c : s)
        if (c.isLetter())
            k += c.toLower();
    return k;
}

// Wie key, aber „Übung 1“ und „Übung 2“ bleiben verschieden; nur eine Seitenzahl am Ende zählt nicht mit
QString titleKey(const QString &s)
{
    static const QRegularExpression pageNo("(?<=\\S\\s\\S)(.*\\S)\\s+\\d{1,4}$");
    QString k, t = s;
    t.replace(pageNo, "\\1");
    for (const QChar c : std::as_const(t))
        if (c.isLetterOrNumber())
            k += c.toLower();
    return k;
}

double round2(double v) { return std::round(v * 2) / 2; }

void number(Line &l)
{
    static const QRegularExpression num("^(?:(\\d{1,2}(?:\\.\\d{1,2}){0,4})\\.?|([A-Z](?:\\.\\d{1,2}){1,3})\\.?|§\\s*\\d+[a-z]?)\\s+\\S");
    static const QRegularExpression named("^(?:Kapitel|Abschnitt|Teil|Lektion|Vorlesung|Übung|Übungsblatt|Aufgabe|Anhang|Thema|Modul|Einheit|Chapter|Section|Part|Lesson|Lecture|"
                                          "Exercise|Problem|Appendix|Topic|Unit|Module)\\s+(?:\\d+|[IVX]+|[A-Z])\\b");
    if (const auto m = num.match(l.t.text); m.hasMatch())
        l.number = 1 + int((m.captured(1) + m.captured(2)).count(u'.'));
    else if (named.match(l.t.text).hasMatch())
        l.word = true;
}

// Was groß oder fett ist und trotzdem keine Überschrift
bool misleading(const Line &l)
{
    static const QRegularExpression caption("^(?:Abb(?:ildung|\\.)?|Tab(?:elle|\\.)?|Bild|Fig(?:ure|\\.)?|Table|Listing)\\s*\\d", QRegularExpression::CaseInsensitiveOption),
        bullet("^[•◦▪●○■□–—*·➢✓\\-]");
    const QString &t = l.t.text;
    const auto words = t.count(u' ') + 1;
    const bool sign = words == 1 && t.size() <= 5 && t == t.toUpper(); // Beschriftung in einer Zeichnung
    return !hasWord(t) || sign || t.size() > 140 || words > 16 || letters(t) * 2 < t.size() || t.endsWith(u',') || t.endsWith(u';') ||
           (t.endsWith(u'.') && words > 5) || bullet.match(t).hasMatch() || caption.match(t).hasMatch();
}

// Fortsetzung in der nächsten Zeile anhängen
void join(Line &a, const TextLine &b)
{
    if (a.t.text.endsWith(u'-') && !b.text.isEmpty() && b.text[0].isLower())
        a.t.text.chop(1);
    else
        a.t.text += u' ';
    a.t.text += b.text;
    a.t.rect = a.t.rect.united(b.rect);
}

using Pages = QVector<std::shared_ptr<const LinePage>>;

// Kopf- und Fußzeilen, Name der Hochschule auf jeder Folie: steht auf vielen Seiten an derselben Stelle
QSet<QString> decoration(const Pages &pages)
{
    QHash<QString, int> n;
    for (const auto &p : pages) {
        QSet<QString> here;
        if (p)
            for (const TextLine &l : p->lines)
                here << key(l.text) + u'|' + QString::number(qRound(l.rect.center().y() / 6));
        for (const QString &k : std::as_const(here))
            ++n[k];
    }
    QSet<QString> out;
    for (auto it = n.cbegin(); it != n.cend(); ++it)
        if (it.value() >= std::max(3.0, 0.4 * double(pages.size())))
            out << it.key();
    return out;
}
bool isDecoration(const QSet<QString> &d, const TextLine &l) { return d.contains(key(l.text) + u'|' + QString::number(qRound(l.rect.center().y() / 6))); }

QVector<TocEntry> slides(const Pages &pages, double body, const QSet<QString> &deco)
{
    struct Slide {
        Line title;
        QString key;
        double y;
        bool alone; // sonst steht fast nichts auf der Folie
    };
    static const QRegularExpression part("\\s*(?:[(\\[](?:\\d{1,2}|[IVX]{1,4})[)\\]]|[(\\[]?(?:\\d+\\s*/\\s*\\d+|cont(?:\\.|inued|’d|'d)?|Forts(?:\\.|etzung)?)[)\\]]?)$");
    QVector<Slide> all;
    for (int i = 0; i < pages.size(); ++i) {
        if (!pages[i])
            continue;
        const double h = pages[i]->size.height();
        QVector<TextLine> l;
        int chars = 0;
        for (const TextLine &t : pages[i]->lines)
            if (!isDecoration(deco, t)) {
                l << t;
                chars += int(t.text.size());
            }
        double top = 0;
        for (const TextLine &t : std::as_const(l))
            if (hasWord(t.text))
                top = std::max(top, t.size);
        int best = -1;
        for (int k = 0; k < l.size(); ++k)
            if (hasWord(l[k].text) && l[k].size > 0.9 * top && (best < 0 || l[k].rect.top() < l[best].rect.top() - 1))
                best = k;
        if (best < 0)
            continue;
        const bool first = std::none_of(l.begin(), l.end(), [&](const TextLine &t) { return t.rect.bottom() < l[best].rect.top(); });
        if (l[best].size < 1.08 * body && !(first && (l[best].bold || l[best].rect.top() < 0.2 * h)))
            continue;
        Slide s{{i, l[best]}, {}, l[best].rect.center().y() / h, false};
        for (int k = best + 1; k < l.size() && s.title.t.text.size() < 90; ++k) {
            if (std::abs(l[k].size - l[best].size) > 0.05 * l[best].size || l[k].rect.top() - s.title.t.rect.bottom() > 0.7 * l[best].size || l[k].rect.top() < s.title.t.rect.top())
                break;
            join(s.title, l[k]);
        }
        s.alone = chars - s.title.t.text.size() < 25;
        s.title.t.text = s.title.t.text.simplified();
        if (const QString cut = QString(s.title.t.text).remove(part); hasWord(cut)) {
            s.title.t.text = cut;
        }
        s.key = titleKey(s.title.t.text);
        if (s.title.t.text.size() > 140 || (!all.isEmpty() && all.last().key == s.key))
            continue; // dieselbe Überschrift geht auf der nächsten Folie weiter
        all << s;
    }
    // Zwischenfolien („Kapitel 2“ groß in der Mitte) gliedern den Rest
    QVector<double> sizes, ys;
    for (const Slide &s : std::as_const(all)) {
        sizes << s.title.t.size;
        ys << s.y;
    }
    std::sort(sizes.begin(), sizes.end());
    std::sort(ys.begin(), ys.end());
    const double usual = sizes.value(sizes.size() / 2), usualY = ys.value(ys.size() / 2);
    QVector<bool> section;
    for (const Slide &s : std::as_const(all))
        section << (s.alone && s.title.page > 0 && (s.title.t.size > 1.15 * usual || (s.y > 0.33 && usualY < 0.25)));
    const auto n = section.count(true);
    const bool two = n >= 2 && n * 3 <= all.size();
    QVector<TocEntry> out;
    bool inside = false;
    for (int i = 0; i < all.size(); ++i) {
        const bool sec = two && section[i];
        out << TocEntry{all[i].title.t.text, two && inside && !sec ? 1 : 0, all[i].title.page, 0};
        inside |= sec;
    }
    return out;
}

QVector<TocEntry> document(const Pages &pages, double body, const QSet<QString> &deco)
{
    static const QRegularExpression leader("(?:\\.\\s?){4,}|(?:…\\s?){2,}|(?:_\\s?){4,}"), pageNo("\\S\\s+\\d{1,4}$"),
        bare("^\\S+\\s+\\S+$");
    QVector<Line> all;
    bool lonely = false; // zweiter Anlauf: Überschriften sind nur fett, aber nicht größer
    for (int pass = 0; pass < 2; ++pass) {
        all.clear();
        for (int i = 0; i < pages.size(); ++i) {
            if (!pages[i])
                continue;
            const QVector<TextLine> &l = pages[i]->lines;
            // Ein gedrucktes Inhaltsverzeichnis enthält alle Überschriften noch einmal
            int listed = 0;
            for (const TextLine &t : l)
                listed += leader.match(t.text).hasMatch() ? 2 : t.text[0].isDigit() && t.text.contains(u'.') && pageNo.match(t.text).hasMatch() ? 1 : 0;
            int from = -1; // erste Zeile der laufenden Überschrift
            for (int k = 0; k < l.size(); ++k) {
                const TextLine &t = l[k];
                Line x{i, t};
                number(x);
                const bool big = t.size > 1.12 * body && t.size > body + 0.9;
                const bool goOn = from >= 0 && from == k - 1 && !x.number && !x.word;
                if (from >= 0 && from == k - 1 && all.last().word && bare.match(all.last().t.text).hasMatch() && big && !x.number && !x.word) {
                    // „Kapitel 3“ und darunter erst der Titel
                    all.last().t.size = std::max(all.last().t.size, t.size);
                    all.last().t.text += u':';
                    join(all.last(), t);
                    from = k;
                    continue;
                }
                if (goOn) {
                    Line &p = all.last();
                    if (std::abs(p.t.size - t.size) < 0.04 * t.size && p.t.bold == t.bold && t.rect.top() - p.t.rect.bottom() < 0.7 * t.size &&
                        t.rect.top() > p.t.rect.top() + 1 && p.t.text.size() + t.text.size() < 170) {
                        join(p, t);
                        from = k;
                        continue;
                    }
                }
                bool ok = big || (t.bold && t.size > 0.96 * body && (x.number || x.word));
                if (!ok && lonely && t.bold && t.size > 0.96 * body && t.text.size() < 80) {
                    const double up = k ? t.rect.top() - l[k - 1].rect.bottom() : 99;
                    ok = up > 0.35 * t.size && (k + 1 == l.size() || !l[k + 1].bold);
                }
                if (!ok || misleading(x) || leader.match(t.text).hasMatch() || (listed >= 4 && pageNo.match(t.text).hasMatch()) || (!(big && x.word) && isDecoration(deco, t)))
                    continue;
                all << x;
                from = k;
            }
        }
        if (all.size() >= 2)
            break;
        lonely = true;
    }
    // Laufende Kopfzeilen wiederholen die Überschrift auf jeder Seite: nur die größte behalten
    all.removeIf([](const Line &x) { return misleading(x); }); // auch zusammengesetzt noch eine Überschrift?
    QHash<QString, int> times, best;
    for (int i = 0; i < all.size(); ++i) {
        const QString k = titleKey(all[i].t.text);
        ++times[k];
        if (!best.contains(k) || all[i].t.size > all[best[k]].t.size + 0.2)
            best[k] = i;
    }
    QVector<Line> l;
    for (int i = 0; i < all.size(); ++i)
        if (const QString k = titleKey(all[i].t.text); times[k] < 3 ? l.isEmpty() || titleKey(l.last().t.text) != k : best[k] == i)
            l << all[i];

    // „Kennwerte (Fortsetzung)“ steht schon einmal da
    static const QRegularExpression again("\\s*\\((?:continued|cont\\.?|Fortsetzung|Forts\\.)\\)$", QRegularExpression::CaseInsensitiveOption);
    QSet<QString> known;
    l.removeIf([&](const Line &x) {
        const QString k = titleKey(QString(x.t.text).remove(again));
        if (again.match(x.t.text).hasMatch() && known.contains(k))
            return true;
        known << k;
        return false;
    });

    // Ebenen: nach der Nummer, sonst nach der Schriftgröße
    QMap<double, QVector<int>> bySize; // Größe -> Zeilen
    for (int i = 0; i < l.size(); ++i) {
        const double s = round2(l[i].t.size);
        auto it = bySize.lowerBound(s * 0.96);
        bySize[it != bySize.end() && it.key() < s * 1.04 ? it.key() : s] << i;
    }
    // Der Titel auf der ersten Seite steht über allem, zählt aber nicht als eigene Ebene
    const auto onlyTitle = [&](const QVector<int> &v) { return bySize.size() > 1 && std::all_of(v.begin(), v.end(), [&](int i) { return l[i].page == l.first().page && !l[i].number; }) && l.first().page < 2; };
    int level = 0, numbered = 0;
    bool title = true;
    for (auto it = bySize.end(); it != bySize.begin();) {
        --it;
        for (int i : it.value())
            l[i].level = level;
        title = title && onlyTitle(it.value());
        level += title ? 0 : 1;
        numbered += int(std::count_if(it.value().begin(), it.value().end(), [&](int i) { return l[i].number > 0; }));
    }
    if (numbered >= 3 && numbered * 2 >= l.size()) {
        // Beginnt die Zählung mit „1.1“, ist das die oberste Ebene
        int least = 9;
        for (const Line &x : std::as_const(l))
            if (x.number)
                least = std::min(least, x.number);
        bool words = false;
        for (const Line &x : std::as_const(l))
            words |= x.word;
        for (Line &x : l) {
            if (x.number) {
                x.level = x.number - least + (words && least > 1 ? 1 : 0);
            } else if (x.word) {
                x.level = 0;
            } else {
                // Ohne Nummer („Literatur“): wie die nummerierten in dieser Größe
                int same = -1;
                for (const Line &y : std::as_const(l))
                    if (y.number && std::abs(y.t.size - x.t.size) < 0.05 * x.t.size)
                        same = y.number - least;
                x.level = same >= 0 ? same : 0;
            }
        }
    }
    // Zu viele: die feinsten Ebenen weglassen
    for (int deepest = 3; deepest > 0; --deepest) {
        l.removeIf([&](const Line &x) { return x.level > deepest; });
        if (l.size() <= std::max<qsizetype>(40, 4 * pages.size()))
            break;
    }
    QVector<TocEntry> out;
    QVector<int> above; // Ebenen ohne Lücken: Unter einem Titel steht nichts gleich zwei Stufen tiefer
    for (const Line &x : std::as_const(l)) {
        while (!above.isEmpty() && above.last() >= x.level)
            above.removeLast();
        out << TocEntry{x.t.text, int(above.size()), x.page, x.t.rect.top()};
        above << x.level;
    }
    return out;
}

} // namespace

QVector<TocEntry> toc::findHeadings(const Pages &pages)
{
    // Grundschrift: in dieser Größe steht der meiste Text
    QMap<double, int> chars;
    int printed = 0, wide = 0;
    for (const auto &p : pages) {
        if (!p)
            continue;
        int n = 0;
        for (const TextLine &l : p->lines) {
            // Fließtext zählt mehr als kleine Tabellen
            chars[round2(l.size)] += int(l.text.size()) * (l.text.size() > 45 ? 4 : 1);
            n += int(l.text.size());
        }
        printed += n >= 15;
        wide += p->size.width() > 1.05 * p->size.height();
    }
    if (printed < std::max(1.0, 0.3 * double(pages.size()))) // Bilder und Eingescanntes
        return {};
    double body = 0;
    int most = 0;
    for (auto it = chars.cbegin(); it != chars.cend(); ++it)
        if (it.value() > most) {
            most = it.value();
            body = it.key();
        }
    const QSet<QString> deco = decoration(pages);
    const QVector<TocEntry> l = wide * 2 > pages.size() ? slides(pages, body, deco) : document(pages, body, deco);
    return l.size() < 2 ? QVector<TocEntry>{} : l;
}

QVector<TocEntry> toc::headings(const DocState &st, const std::function<bool()> &stop)
{
    if (!startsWithPdf(st))
        return {};
    QHash<PdfSource *, QVector<int>> need;
    QVector<int> docPage;
    for (int i = 0; i < st.pages.size(); ++i)
        if (isPdf(*st.pages[i])) {
            need[st.pages[i]->src.get()] << st.pages[i]->srcPage;
            docPage << i;
        }
    QHash<PdfSource *, QHash<int, std::shared_ptr<const LinePage>>> read;
    for (auto it = need.cbegin(); it != need.cend(); ++it) {
        const auto l = it.key()->lines(it.value(), stop);
        if (stop && stop())
            return {};
        for (int i = 0; i < l.size(); ++i)
            read[it.key()].insert(it.value()[i], l[i]);
    }
    Pages pages;
    for (int i : std::as_const(docPage))
        pages << read[st.pages[i]->src.get()].value(st.pages[i]->srcPage);
    QVector<TocEntry> out = findHeadings(pages);
    for (TocEntry &e : out) {
        e.page = docPage[e.page];
        if (st.pages[e.page]->rot)
            e.y = 0;
    }
    return out;
}
