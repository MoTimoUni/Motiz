#pragma once
// Ein geöffnetes Dokument: Zustand, Undo/Redo und automatisches Speichern.

#include "infinity/Sheet.h"
#include "model/DocState.h"
#include "pdf/PdfSource.h"

#include <QDateTime>
#include <QObject>
#include <QTimer>
#include <functional>

struct WriteOptions;

// Ordner und Dateinamen
namespace paths {
QString library();                          // eigener Notizordner (Standard ~/Motiz)
void setLibrary(const QString &dir);
bool libraryChosen();                       // hat der Benutzer schon gesagt, wohin seine Notizen sollen?
QString recovery();                         // Sicherungen, wenn das Speichern scheitert
QString freeName(const QString &wanted);    // hängt " 2", " 3" ... an, falls belegt
bool writeAtomically(const QString &path, const QByteArray &data, QString *error);
}

class Document : public QObject {
    Q_OBJECT
public:
    enum SaveState { Clean, Dirty, Saving, Failed };

    Document(DocState state, const QString &path, QObject *parent = nullptr);
    ~Document() override;

    const DocState &state() const { return m_state; }
    int pageCount() const { return m_state.pages.size(); }
    const PageState &page(int i) const { return *m_state.pages[i]; }
    int indexOf(quint64 pageId) const;
    QString path() const { return m_path; }
    QString title() const;

    // --- Änderungen
    void setItems(int page, const ItemList &items, const QRectF &dirty);
    void addItems(int page, const ItemList &items);
    void apply(DocState next);                 // Seiten geändert
    void beginGesture();                       // mehrere Änderungen = ein Undo-Schritt
    void endGesture();
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    void undo();
    void redo();

    void raise(int page, const ItemList &l, bool front); // ganz nach vorn oder hinten

    // --- Endlose Fläche (Infinity): Die einzige Seite zeigt die Umgebung der Ansicht
    bool endless() const { return bool(m_sheet); }
    const inf::World &world() const { return *m_state.world; }
    inf::Sheet &sheet() { return *m_sheet; }
    // Die Seite dorthin verlegen, sie bekommt eine neue Nummer. hold: diese Objekte einzeln zeigen, auch winzig klein
    void lookAt(const inf::Frame &f, const QSet<quint64> &hold = {});
    void noteView();                           // merkt sich viewNow
    bool reveal(const QPainterPath &area);     // winzige Objekte darin einzeln auf die Seite legen
    void setPaper(const Template &t);
    void setPlaces(const QVector<inf::Place> &l);
    std::function<inf::Frame()> viewNow;       // von der Zeichenfläche: was gerade zu sehen ist
    const inf::Frame *savedView() const { return m_state.view.get(); }

    // --- Seiten
    void insertPages(int at, QVector<PagePtr> pages);
    void removePages(QVector<int> idx);
    void movePages(QVector<int> idx, int before);
    void duplicatePages(QVector<int> idx);
    void rotatePages(const QVector<int> &idx, int degrees);
    void setExtension(const QVector<int> &idx, const Extension &e);
    void setTemplate(const QVector<int> &idx, const Template &t);
    void setMark(int page, bool on, const QString &name = {}); // Lesezeichen
    // Objekte fest in die Seite übernehmen; false bei Fehler
    bool flatten(const QVector<int> &idx, QString *error);

    // --- Speichern
    SaveState saveState() const { return m_save; }
    QString saveError() const { return m_error; }
    void saveSoon();
    void flush();                              // ohne die kurze Wartezeit speichern, im Hintergrund
    bool saveNow();                            // wartet, bis alles auf der Platte ist
    bool saveAs(const QString &path, QString *error);
    bool rename(const QString &newTitle, QString *error);
    void setAutosave(bool on) { m_autosave = on; }
    bool hasUnsavedChanges() const { return m_dirtyRev != m_savedRev; }
    // Prüft, ob die Datei von außen geändert wurde, und lädt sie dann neu
    void checkExternalChange();

signals:
    void itemsChanged(quint64 pageId, const QRectF &dirty);
    void structureChanged();
    void marksChanged();                       // Lesezeichen; bei structureChanged kommt es nicht extra
    void undoChanged();
    void saveStateChanged();
    void pathChanged();
    void notice(const QString &message);
    void saved(const QString &path);

private:
    void commit(DocState next);
    DocState remembered() const;               // Zustand für Rückgängig
    void openSheet();
    void restore(const DocState &to);
    void startSave();
    void finishSave(quint64 rev, const QByteArray &bytes, const QString &error, qint64 ms);
    bool store(const QByteArray &bytes, QString *error);
    void touch();
    struct Stamp {
        qint64 size = -1;
        QDateTime time;
        bool operator==(const Stamp &) const = default;
    };
    static Stamp stampOf(const QString &path);

    DocState m_state;
    std::unique_ptr<inf::Sheet> m_sheet;       // nur auf der endlosen Fläche
    QVector<PagePtr> m_left;                   // Seiten, die vielleicht noch jemand malt
    QString m_path;
    QVector<DocState> m_undo, m_redo;
    bool m_gesture = false, m_gestureChanged = false;
    DocState m_gestureStart;

    QTimer m_timer;
    SaveState m_save = Clean;
    QString m_error;
    bool m_autosave = true, m_running = false, m_backupDone = false, m_warned = false;
    quint64 m_dirtyRev = 0, m_savedRev = 0;
    qint64 m_lastSaveMs = 0;
    Stamp m_stamp;
};
