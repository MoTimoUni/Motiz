#pragma once
// Suche in allen PDFs: Dateinamen, gedruckter Text, getippter Text und Tabellen.
// Jede Datei wird einmal gelesen, danach liegt ihr Text im Cache-Ordner, bis sie sich ändert. Nichts verlässt das Gerät.

#include <QObject>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QVector>
#include <memory>

struct Item;
struct PageState;

class TextIndex : public QObject {
    Q_OBJECT
public:
    struct Hit {
        int page = 0;
        int nth = 0;           // wievielter Treffer auf dieser Seite, gezählt wie in der Suche im Dokument
        QString text;          // Textstelle, der Treffer steht bei at
        int at = 0, length = 0;
    };
    struct Found {
        QString path;
        bool dir = false;
        int nameAt = -1;       // Stelle im angezeigten Namen, falls der passt
        int count = 0;         // alle Treffer, in hits stehen höchstens kMaxHits
        QVector<Hit> hits;
    };
    struct Place {
        QString dir;
        bool namesOnly = false; // etwa ganz pCloud: Dateien dort nicht alle herunterladen
    };
    static constexpr int kMaxHits = 60;

    explicit TextIndex(QObject *parent = nullptr);
    ~TextIndex() override;
    // Sucht in den Ordnern samt Unterordnern und in einzelnen Dateien. Bricht eine laufende Suche ab.
    void search(const QString &needle, const QVector<Place> &places, const QStringList &files);
    void stop();
    bool running() const { return m_running; }

    static QString displayName(const QString &path, bool dir = false);
    static QStringList pageTexts(const PageState &p); // zuerst der gedruckte Text, dann je Objekt einer
    static QString itemText(const Item &it);          // getippter Text eines Objekts, sonst leer
    static QString cacheDir();

signals:
    void found(const QVector<TextIndex::Found> &files); // eine schon gemeldete Datei kann mit Treffern noch einmal kommen
    void progress(int done, int total);                 // neue und geänderte Dateien werden gelesen
    void finished(int unread);                          // Dateien, in die nicht hineingesehen wurde (Passwort, zu groß)

private:
    struct Shared;
    struct Job;
    static void run(const std::shared_ptr<Job> &j);
    std::shared_ptr<Shared> m_shared;
    QThreadPool m_pool;
    QTimer m_forget;
    bool m_running = false;
};

bool inCloud(const QString &path); // Dateien auf pCloud Drive werden erst beim Lesen geholt
