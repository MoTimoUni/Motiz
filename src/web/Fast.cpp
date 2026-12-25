// Qt legt die Zeichenfläche im Browser als Format_RGBA8888 an. Dafür hat sein Zeichenwerk nur den langsamen Weg über
// 64 Bit je Bildpunkt: Beim Rollen in Surface-Auflösung dauerte ein Bild rund 50 ms. Das Fenster ist überall deckend,
// also stehen im vormultiplizierten Format genau dieselben Bytes, und dafür gibt es die schnellen Wege.
// Der Linker leitet beide Aufrufe hierher um (--wrap in CMakeLists.txt).
#include <QBackingStore>
#include <QImage>

static bool g_resizing = false;

extern "C" {
void __real__ZN13QBackingStore6resizeERK5QSize(QBackingStore *, const QSize &);
void __wrap__ZN13QBackingStore6resizeERK5QSize(QBackingStore *b, const QSize &s)
{
    g_resizing = true;
    __real__ZN13QBackingStore6resizeERK5QSize(b, s);
    g_resizing = false;
}

// Konstruktoren geben in WebAssembly das Objekt zurück
QImage *__real__ZN6QImageC1ERK5QSizeNS_6FormatE(QImage *, const QSize &, QImage::Format);
QImage *__wrap__ZN6QImageC1ERK5QSizeNS_6FormatE(QImage *i, const QSize &s, QImage::Format f)
{
    return __real__ZN6QImageC1ERK5QSizeNS_6FormatE(i, s, f == QImage::Format_RGBA8888 && g_resizing ? QImage::Format_RGBA8888_Premultiplied : f);
}
}
