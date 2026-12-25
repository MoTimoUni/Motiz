#pragma once
// Zeichenfläche: zeigt das Dokument und verarbeitet Stift, Finger und Maus.
// Intern wird in Gerätepixeln gerechnet, damit alles auch bei krummer Skalierung scharf bleibt.

#include "Tiles.h"
#include "core/Document.h"
#include "core/ToolState.h"

#include <QCursor>
#include <QElapsedTimer>
#include <QPointer>
#include <QVariantAnimation>
#include <QWidget>
#include <optional>
#include <tuple>

class QTextEdit;
class QTouchEvent;

class Canvas : public QWidget {
    Q_OBJECT
public:
    explicit Canvas(ToolState *tools, QWidget *parent = nullptr);
    ~Canvas() override;

    void setDocument(Document *doc);
    Document *document() const { return m_doc; }
    TileRenderer &tiles() { return m_tiles; }

    // --- Ansicht
    struct View {
        double scale = 0;
        QPointF offset;
    };
    View view() const { return {m_scale / dpr(), m_off / dpr()}; }
    void setView(const View &v);
    double zoomPercent() const;
    void setZoomPercent(double pct);
    void zoomBy(double factor);
    void fitWidth();
    void fitPage();
    bool fitted() const { return m_fit; }
    int currentPage() const { return m_curPage; }
    int visiblePageCount() const;
    void goToPage(int i, double yPt = -1);
    void ensureVisible(int page, const QRectF &r);
    // Randstreifen unter schwebenden Leisten: das Papier läuft darunter durch, hält aber nicht dort an
    void setInsets(const QMargins &m);
    QMargins insets() const { return m_in; }
    void setTwoColumns(bool on);
    bool twoColumns() const { return m_cols == 2; }
    QPointF mapFromPage(int page, const QPointF &pt) const { return toDev(page, pt) / dpr(); }
    // Leerer Raum (Punkte) rund um das Papier, damit sich eine Kante weit hinausziehen lässt
    void setRoom(const QMarginsF &m);
    // Diesen Punkt der Seite an diese Stelle des Widgets legen, scale wie in View
    void showAt(int page, const QPointF &pt, const QPointF &pos, double scale, bool smooth);

    // --- Endlose Fläche (Infinity). Ihre Seite zeigt nur die Umgebung und wandert beim Zoomen mit: Steht die Ansicht still,
    // ist der Maßstab immer derselbe. So bleiben Stifte und Schrift auf dem Bildschirm gleich groß, egal wie tief man ist.
    bool endless() const { return m_doc && m_doc->endless(); }
    void showAll(bool smooth = true);     // alles zeigen; noch einmal: zurück an die letzte Stelle
    bool showsAll() const { return m_all; }
    void flyTo(const inf::Frame &to, bool smooth = true); // dorthin, Ursprung in der Mitte der Ansicht
    inf::Frame framed(const inf::Frame &f, const QRectF &box) const; // Ansicht, die diesen Bereich ganz zeigt
    inf::Frame viewFrame() const;
    double depth() const;                 // Vergrößerung gegenüber dem Anfang, als Zweierlogarithmus
    QString zoomText() const;

    // --- Auswahl
    bool hasSelection() const { return !m_sel.items.isEmpty(); }
    const ItemList &selection() const { return m_sel.items; }
    int selectionPage() const;
    QRect selectionRect() const;          // in Widget-Koordinaten
    void clearSelection();
    void selectAll();
    void select(int page, const ItemList &items, bool fresh = false);
    bool isFresh() const { return m_fresh; } // gerade gezeichnet, noch nicht angetippt
    void deleteSelection();
    void copySelection();
    void cutSelection();
    void duplicateSelection();
    void paste();
    void raiseSelection(bool front);
    // Eigenschaften der ausgewählten Objekte ändern
    void modifySelection(const std::function<void(Item &)> &f);
    // Neue Objekte ablegen und auswählen: ohne at mittig in die sichtbare Fläche, sonst um diese Stelle
    // (Widget-Koordinaten). Mehrere liegen nebeneinander, alle bleiben auf der Seite.
    struct Placed {
        Item item;
        QSizeF size;
    };
    void placeItems(const QVector<Placed> &things, std::optional<QPointF> at = {});
    void placeItem(const Item &item, QSizeF size) { placeItems({{item, size}}); }
    bool insertImage(const QByteArray &data) { return insertImages({data}) == 1; }
    int insertImages(const QList<QByteArray> &data, std::optional<QPointF> at = {}); // wie viele es wurden
    Q_INVOKABLE void editSelected();      // Text bzw. erste Zelle der Auswahl bearbeiten
    void insertPdfObjects(const std::shared_ptr<PdfSource> &src, const QVector<int> &pages, std::optional<QPointF> at = {});
    int pageUnder(const QPointF &pos) const;  // Seite an dieser Stelle des Widgets, sonst die nächste

    // --- Text der Auswahl gestalten, auch während man ihn tippt
    bool hasTextStyle() const;            // etwas mit Text ausgewählt oder ein Textfeld offen
    Item textStyle() const;               // Aussehen des ersten Texts, fontSize so groß, wie er gerade erscheint
    void setTextSize(double pt);          // passt der Text nicht mehr in seine Form, wächst sie mit
    void stepTextSize(int dir);
    void styleText(const std::function<void(Item &)> &f);

    bool canFillWidth() const;            // einzelnes Bild oder PDF-Ausschnitt
    void fillPageWidth();

    // --- Zuschneiden: Griffe ziehen die Ränder, das ganze Bild scheint blass durch
    bool canCropSelection() const;
    bool isCropping() const { return m_crop; }
    void startCrop();
    void endCrop();
    void resetCrop();                     // wieder das ganze Bild zeigen
    void finishEditing();                 // offenes Textfeld übernehmen
    void storeEditing();                  // Getipptes übernehmen, das Textfeld bleibt offen
    bool isEditing() const { return m_editor; }
    QRect editorRect() const;             // Eingabefeld, in Widget-Koordinaten
    bool cursorLow() const;               // Schreibmarke in der unteren Hälfte der Ansicht
    bool isDrawing() const { return m_action != Action::None; }

    // --- Suche
    void setSearchHits(const QHash<quint64, QVector<QRectF>> &hits);
    void setActiveHit(quint64 page, const QVector<QRectF> &rects);

    // Zuletzt benutzter Stift (für die Handballenerkennung in anderen Widgets)
    static bool penActive();
    void penLeft();                       // Stift ist außer Reichweite: Zeiger ausblenden

signals:
    void viewChanged();
    void pagesChanged();                  // anderes Dokument oder Seiten dazu, weg, umsortiert
    void marksChanged();                  // Lesezeichen
    void currentPageChanged(int page);
    void selectionChanged();
    void addPageRequested();
    void contextMenuRequested(const QPoint &pos);  // Rechtsklick oder langes Drücken
    void textCopied(const QString &text);
    void message(const QString &text);
    void filesPasted(const QStringList &files);
    void fingerOnlyScrolls();             // mit dem Schreibstift gewischt, ohne dass je ein Stift da war

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void tabletEvent(QTabletEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void leaveEvent(QEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    enum class Action {
        None, Stroke, Erase, Lasso, Move, Scale, Side, Rotate, Endpoint, TableLine, ShapeDrag, TextMark, SnipDrag, Pan
    };
    enum class Src { Pen, Mouse, Finger };
    struct Input {
        QPointF pos;            // Gerätepixel
        double pressure = -1;   // <0: Gerät kennt keinen Druck
        Src src = Src::Mouse;
        Qt::KeyboardModifiers mods;
        quint64 time = 0;
    };

    double dpr() const { return devicePixelRatioF(); }
    QSizeF devSize() const { return QSizeF(size()) * dpr(); }

    // --- Layout
    void relayout();
    void clampOffset();
    QPoint originDev(int page) const;                  // Lage von (0,0) der Seite im Fenster
    QRect pageDev(int page) const;
    QPointF toPage(int page, const QPointF &dev) const;
    QPointF toDev(int page, const QPointF &pt) const;
    QRectF toDev(int page, const QRectF &r) const;
    QTransform pageToDev(int page) const;
    int pageAt(const QPointF &dev, bool nearest) const;
    void setScale(double s, const QPointF &anchorDev);
    void scrollBy(const QPointF &d);
    void updateCurrentPage();
    void settleZoom();
    double restScale() const;                          // Maßstab der endlosen Fläche, wenn die Ansicht still steht
    double penScale() const { return endless() ? restScale() : m_scale; }
    bool busy() const;                                 // gerade darf sich die Seite nicht verlegen
    void reseat(const inf::Frame &f);                  // Seite dorthin verlegen
    void arrive();                                     // dasselbe für die jetzige Ansicht; viel Inhalt erst im Hintergrund
    QSet<quint64> selectedIds() const;
    void land();                                       // was arrive() begonnen hat, ist fertig
    void recenter();                                   // nach Größenänderung dieselbe Stelle in der Mitte
    void reselect();                                   // Auswahl in der neu ausgerechneten Seite wiederfinden
    void paintEndless(QPainter &p, const QRect &clip);
    ItemPtr picture(const Item &clip) const;           // PDF-Ausschnitt als Bild
    double fitScale(bool wholePage) const;
    QRectF freeDev() const;                            // Fenster ohne die Randstreifen
    void longPress();
    void revealEditor();                               // Eingabe über der Bildschirmtastatur halten
    void textAt(int page, const QPointF &pt);          // Textwerkzeug: Text, Zelle, Form oder neues Feld bearbeiten
    bool writeInShape(int page, const QPointF &pt);    // Form an der Stelle beschriften
    void placeShape(const ItemPtr &it);                // gezeichnete Form ablegen: Lostippen schreibt hinein, die Griffe ändern die Größe
    ItemPtr typeTarget(int *page = nullptr) const;     // Form, in die losgetippte Buchstaben gehen
    void updateDev(const QRectF &dev);
    PagePtr shownPage(int i) const;                    // ohne die gerade angehobenen Objekte

    // --- Zeichnen
    void paintPage(QPainter &p, int i, const QRect &clip);
    void paintSelection(QPainter &p);
    void requestTiles();

    // --- Eingabe
    void press(const Input &in, Tool tool, bool grab);  // grab: die Auswahl darf angefasst werden
    void move(const Input &in);
    void release(const Input &in);
    void cancelAction();
    void touch(QTouchEvent *e);
    void touchEnded(const Input &in, bool draws);
    bool fingerUses(Tool t) const;                     // Finger zeichnet mit diesem Werkzeug, statt zu rollen
    void trackPan(const QPointF &d, quint64 time);
    void startFling(quint64 time);
    void undoPalm();                                   // Stift kommt: was die Hand kurz davor verschoben hat, zurücknehmen
    void glide(const std::function<void()> &f);        // Ansicht weich dorthin bewegen, wo f sie hinstellt
    void hover(const QPointF &dev, bool pen);
    void updateCursor();
    const QCursor &toolCursor();                       // Mauszeiger für Stift und Radierer
    bool followLink(const QPointF &dev);
    QRectF addButton() const;                          // Feld „+ Seite“ in Gerätepixeln

    // --- Strich
    void beginStroke(const Input &in, int page);
    void addStrokePoint(const Input &in, bool last);
    void drawLive(int from);
    void redrawLive();
    void clearLive();
    void endStroke();
    void holdElapsed();

    // --- Radierer
    void eraseAt(const QPointF &fromDev, const QPointF &toDev);

    // --- Auswahl
    struct Selection {
        quint64 page = 0;
        ItemList items;
    };
    enum Handle { HNone = -1, HTL, HTR, HBR, HBL, HTop, HRight, HBottom, HLeft, HRotate, HP0, HP1 };
    bool singleBox() const;
    bool singleLine() const;
    QPolygonF selectionOutline() const;                // Seite, vier Ecken
    QVector<QPair<int, QPointF>> handles() const;      // Gerätepixel
    struct Grab {
        Action action = Action::None;
        int handle = HNone;
    };
    Grab grabAt(const QPointF &dev, Src src) const;    // was der Zeiger hier an der Auswahl anfasst
    bool grabSelection(const Input &in);               // Griff oder Fläche der Auswahl getroffen: anfassen
    Qt::CursorShape grabCursor(const Grab &g) const;
    void paintCrop(QPainter &p, int page);
    void updateCrop(const QPointF &from, const QPointF &to);
    void beginTransform(const Input &in, Action a, int handle);
    struct Guide {
        double at;                                     // Lage auf der Seite
        QRectF of;                                     // woran sie sich ausrichtet
    };
    void findGuides();                                 // Kanten und Mitten von Seite und übrigen Kästen
    double toGuide(const QVector<Guide> &g, std::initializer_list<double> edges) const; // Weg zur nächsten, 0 = keine in der Nähe
    void showGuides(const QRectF &box);
    void nudge(const QPointF &d);
    void updateTransform(const Input &in);
    void endTransform(const Input &in);
    void lift(bool on);
    void finishLasso();
    ItemPtr itemAt(int page, const QPointF &pt, double radius) const;
    bool pageFrame(int page, const Item &it) const;    // leerer Rahmen um die halbe Seite
    QRectF roomOn(int page) const;                     // die Seite; auf der endlosen Fläche, was man gerade sieht
    ItemPtr tapTarget(int page, const QPointF &pt, double radius) const; // was Antippen beim aktuellen Werkzeug auswählt
    void validateSelection();

    // --- Text
    void editText(int page, const QPointF &pt, const ItemPtr &existing);
    void editCell(int page, const ItemPtr &table, int cell);
    void placeEditor();
    void closeEditor();
    void restyle(const std::function<ItemPtr(const ItemPtr &)> &f);  // Auswahl oder offenes Textfeld
    void resizeText(const std::function<double(double)> &f);
    void showItem(int page, const ItemPtr &old, const ItemPtr &now); // ein Objekt ersetzen, auch in der Auswahl

    // --- Textmarkierung
    void updateTextMark(const QPointF &pt);

    ToolState *m_tools;
    QPointer<Document> m_doc;
    TileRenderer m_tiles;

    // Ansicht
    double m_scale = 1, m_tileScale = 1, m_prevTileScale = 0;
    QPointF m_off;
    QVector<QRectF> m_rects;   // Seiten in Dokument-Punkten
    QSizeF m_docSize;
    QRectF m_addRect;          // "+ Seite" am Ende
    int m_cols = 1, m_curPage = 0;
    struct Ghost {                     // frühere Seiten der endlosen Fläche: füllen Lücken, bis die neuen Kacheln da sind
        quint64 page;
        double k;                      // Lage auf der jetzigen: at + p * k
        QPointF at;
    };
    QVector<Ghost> m_ghosts;
    std::shared_ptr<const inf::Frame> m_ahead; // wird gerade ausgerechnet
    QTimer m_rest;                     // nach dem Schreiben die groben Stufen erneuern
    QPoint m_mid;
    bool m_all = false;
    std::optional<inf::Frame> m_back;  // Stelle vor „Alles zeigen“
    bool m_flying = false;
    quint64 m_padTime = 0;             // zuletzt mit dem Touchpad gerollt
    bool m_fit = true, m_tapEnds = false;
    QMargins m_in;
    QMarginsF m_room;
    QTimer m_settle, m_fling, m_hoverEnd, m_long;
    QPointF m_vel;
    QElapsedTimer m_flingClock;

    // Laufende Aktion
    Action m_action = Action::None;
    Src m_actionSrc = Src::Mouse;
    int m_page = 0;
    Input m_start, m_last;

    // Strich
    PenPreset m_pen;
    QVector<StrokePoint> m_pts;     // Seitenkoordinaten, geglättet
    double m_simPressure = 0.4;
    QImage m_live;
    QRect m_liveRect;
    double m_liveOpacity = 1;
    bool m_liveMultiply = false;
    ItemPtr m_liveItem;             // Vorschau für Formen und erkannte Striche
    QTimer m_hold;
    QPointF m_holdPos;
    bool m_recognized = false;

    // Auswahl
    Selection m_sel;
    bool m_fresh = false;           // gerade gezeichnet: nur die Griffe fassen an, innen entsteht die nächste Form
    ShapeKind m_lastShape = ShapeKind::Rect;
    bool m_lifted = false;
    bool m_dragging = false;        // Zittern beim Antippen verschiebt nichts
    bool m_tapSelects = false;      // Antippen statt Schieben wählt das Objekt darunter aus
    Selection m_placed;             // mit dem Stift erkannte Form, bis zur nächsten Berührung
    int m_handle = HNone;
    QTransform m_xf;                // laufende Verschiebung/Skalierung (Seite)
    ItemList m_changed;             // laufende Fassung bei Einzelobjekten
    QImage m_selImage;
    QRectF m_selImageRect;
    QPolygonF m_lasso;              // Gerätepixel
    QVector<Guide> m_guidesX, m_guidesY;
    QVector<QLineF> m_guideLines;   // gerade eingerastet, Seitenkoordinaten
    QRectF m_guideBox;              // Auswahl vor dem Ziehen
    bool m_nudging = false;         // Pfeiltaste gedrückt: ein gemeinsamer Undo-Schritt
    bool m_crop = false;            // Auswahl wird gerade zugeschnitten
    QImage m_cropImage;             // dabei das ganze Bild
    mutable PagePtr m_shownCache, m_shownOf;

    // Textmarkierung
    std::shared_ptr<const TextPage> m_text;
    int m_textFrom = -1, m_textTo = -1;

    // Zeiger
    QPointF m_hover;
    bool m_hoverOn = false, m_hoverPen = false;
    QCursor m_toolCursor;
    std::tuple<Tool, QRgb, double> m_toolCursorFor{Tool::Count, 0, 0};

    // Finger, in der Reihenfolge des Aufsetzens
    struct Finger {
        int id = 0, seen = 0;       // seen: so oft gemeldet
        QPointF pos, start;
        double speed = 0;           // Gerätepixel pro ms
        quint64 since = 0, last = 0;
    };
    QVector<Finger> m_fingers;
    QPointF m_touchPos;             // folgt den Fingern ohne Sprung, auch wenn einer dazukommt oder geht
    int m_lead = -1;                // Finger, der eine Zeichnung oder ein Objekt führt
    int m_pairA = -1, m_pairB = -1; // Finger, deren Abstand zoomt
    double m_pinchDist = 0, m_pinchStart = 0;
    bool m_zooming = false, m_zoomed = false;
    QElapsedTimer m_touchClock;
    quint64 m_touchBegin = 0, m_gestureEnd = 0, m_zoomEnd = 0, m_tapEnd = 0;
    QPointF m_tapPos, m_resumeVel;
    int m_maxFingers = 0;
    double m_touchTravel = 0;
    bool m_touchBlocked = false;
    bool m_penButton = false; // Stifttaste gedrückt, Spitze noch nicht auf dem Papier
    bool m_touchTap = false;        // kann noch ein Antippen werden
    bool m_panning = false, m_resumed = false; // rollt schon; setzt ein gerade abgerissenes Wischen fort
    View m_viewBefore;              // vor der Berührung, falls es doch der Handballen war
    struct PanStep {
        quint64 time;
        QPointF pos;
    };
    QVector<PanStep> m_track;       // zurückgelegter Weg der letzten Augenblicke, für das Ausrollen
    QPointer<QVariantAnimation> m_glide;

    // Textfeld
    QTextEdit *m_editor = nullptr;
    int m_editPage = 0;
    ItemPtr m_editItem;
    int m_editCell = -1;
    Item m_editStyle;
    bool m_restyled = false;        // Aussehen geändert, der Text vielleicht nicht
    double m_editWidth = 0;         // Breite vor dem Ändern der Schriftgröße
    QVector<QPair<ItemPtr, ItemPtr>> m_sized; // Ergebnis und Ausgang: Wird die Schrift wieder kleiner, schrumpft auch der Kasten zurück

    // Suche
    QHash<quint64, QVector<QRectF>> m_hits;
    quint64 m_activeHitPage = 0;
    QVector<QRectF> m_activeHit;
};
