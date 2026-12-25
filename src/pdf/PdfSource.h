#pragma once
// Eine geöffnete PDF (nur lesend). Alle Methoden sind threadsicher.
// "Kanonische" Koordinaten: Punkte, Ursprung oben links auf der ursprünglichen Seite.

#include "model/DocState.h"

#include <QHash>
#include <QImage>
#include <QMutex>
#include <atomic>
#include <functional>
#include <list>
#include <memory>
#include <optional>

// Bildformat der gerechneten Seiten: das der Zeichenfläche, damit sie sich ohne Umrechnen kopieren lassen
#ifdef Q_OS_WASM
constexpr QImage::Format kPaperFormat = QImage::Format_RGBX8888;
#else
constexpr QImage::Format kPaperFormat = QImage::Format_RGB32;
#endif

// Gedruckter Text zum Suchen: Umbrüche wie Leerzeichen, Trennstriche am Zeilenende weg. index: Stelle im Original
QString searchable(const QString &text, QVector<int> *index = nullptr);

struct TextPage {
    QString text;              // Zeilen mit '\n' getrennt
    QVector<QRectF> rects;     // pro Zeichen; leer bei '\n'
    QVector<int> line;         // Zeilennummer pro Zeichen

    int nearestChar(const QPointF &p, double maxDist = 1e9) const;
    QVector<QRectF> quads(int from, int to) const; // Rechtecke pro Zeile, Grenzen inklusive
    QVector<QPair<int, int>> find(const QString &needle) const; // inklusive Grenzen
    QPair<int, int> wordAt(int idx) const;
};

struct OutlineEntry {
    QString title;
    int level = 0;
    int page = -1;
    double y = 0;
};

struct PageLink {
    QRectF rect;
    QString uri;   // extern
    int page = -1; // intern
    double y = 0;
};

// Textzeile mit Schriftgröße, daran erkennt Toc die Überschriften
struct TextLine {
    QString text;
    double size = 0;
    bool bold = false;
    QRectF rect;
};
struct LinePage {
    QSizeF size;
    QVector<TextLine> lines;
};

struct PdfPageInfo {
    QSizeF size;
    bool blank = false;
    Template tpl;
    Extension ext;
    ItemList items;
    bool marked = false;             // Lesezeichen und sein Name
    QString mark;
    QHash<int, ItemList> annotItems; // PDF-Objektnummer der Annotation -> daraus gelesene Objekte
    QVector<int> takenAnnots;        // Positionen in /Annots, die als Items übernommen wurden
};

struct fz_display_list;
struct pdf_document;
struct pdf_obj;

class PdfSource {
public:
    enum Status { Ok, NeedsPassword, Broken };

    static std::shared_ptr<PdfSource> open(const QByteArray &data, const QString &password = {},
                                           Status *status = nullptr, QString *error = nullptr);
    ~PdfSource();

    int pageCount() const { return m_pages.size(); }
    const PdfPageInfo &info(int i) const { return m_pages[i]; }
    const QByteArray &data() const { return m_data; }
    const QString &password() const { return m_password; }
    bool createdByUs() const { return m_createdByUs; }
    bool touchedByUs() const { return m_touchedByUs; } // schon einmal von Motiz gespeichert
    bool isSigned() const { return m_signed; }

    // Endlose Fläche (Infinity) in dieser Datei, sonst leer
    const std::shared_ptr<const inf::World> &world() const { return m_world; }

    // Frischer Dokumentzustand mit allen Seiten dieser Datei
    static DocState stateFor(const std::shared_ptr<PdfSource> &src);

    // Rendert den Geräte-Ausschnitt dev (relativ zum kanonischen Ursprung) deckend auf Weiß.
    QImage render(int page, double scale, const QRect &dev, int rot = 0, const std::atomic_bool *cancel = nullptr);

    std::shared_ptr<const TextPage> text(int page, int rot = 0);
    QVector<PageLink> links(int page, int rot = 0);
    QVector<OutlineEntry> outline();
    // Zeilen dieser Seiten. Dauert bei langen Dateien; gerendert werden kann solange, fertige Seiten bleiben gemerkt.
    // Leere Zeiger, wenn stop dazwischenkam.
    QVector<std::shared_ptr<const LinePage>> lines(const QVector<int> &pages, const std::function<bool()> &stop = {});

    // Transformation kanonisch(rot=0) -> kanonisch(rot)
    static QTransform rotation(const QSizeF &size, int rot);

    // Nur für den PdfWriter: Zugriff auf das Dokument unter Sperre
    QRecursiveMutex &mutex() { return m_mutex; }
    pdf_document *doc() { return m_doc; }

private:
    PdfSource() = default;
    fz_display_list *displayList(int page); // gibt eine eigene Referenz zurück
    void readWorld(pdf_obj *d);

    QByteArray m_data;
    QString m_password;
    pdf_document *m_doc = nullptr;
    QRecursiveMutex m_mutex;
    QVector<PdfPageInfo> m_pages;
    bool m_createdByUs = false;
    bool m_touchedByUs = false;
    bool m_signed = false;
    std::shared_ptr<const inf::World> m_world;
    std::shared_ptr<const inf::Frame> m_view;

    struct Cached {
        int page;
        fz_display_list *list;
    };
    std::list<Cached> m_lists; // zuletzt benutzte vorn
    QHash<int, std::shared_ptr<const TextPage>> m_text;
    QHash<int, std::shared_ptr<const LinePage>> m_lines;
    std::optional<QVector<OutlineEntry>> m_outline;
};

// Vorschaubild für PDF-Ausschnitte erzeugen (rechnet, gehört in einen Hintergrund-Thread)
ItemPtr withClipPreview(const ItemPtr &item);
QImage renderClip(const Item &item, double pxPerPt, int maxSide);

// Zuschneiden von Bildern und PDF-Ausschnitten, in den eigenen (ungedrehten) Achsen des Objekts
bool canCrop(const Item &item);
QRectF uncropped(const Item &item);                    // so weit reicht das ganze Bild
ItemPtr withCrop(const Item &item, const QRectF &rect); // zeigt nur noch rect, das Bild bleibt liegen; PDF-Vorschau danach erneuern
