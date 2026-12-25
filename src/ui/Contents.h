#pragma once
// Reiter „Inhalt“ der Seitenleiste: oben die Lesezeichen, darunter das Inhaltsverzeichnis, falls es eines gibt.

#include "Canvas.h"
#include "Widgets.h"
#include "pdf/Toc.h"

#include <QTreeWidget>
#include <atomic>

// Liste zum Wischen und Antippen; meldet auch, wo getippt wurde
class ContentList : public QTreeWidget {
public:
    explicit ContentList(QWidget *parent = nullptr);
    std::function<void(QTreeWidgetItem *, const QPoint &)> tapped, held;
    QRect rowRect(QTreeWidgetItem *it) const; // in Koordinaten dieses Widgets
protected:
    void mousePressEvent(QMouseEvent *) override {}
    void mouseMoveEvent(QMouseEvent *) override {}
    void mouseDoubleClickEvent(QMouseEvent *) override {}
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void drawBranches(QPainter *, const QRect &, const QModelIndex &) const override {}
};

class Contents : public QWidget {
    Q_OBJECT
public:
    explicit Contents(Canvas *canvas, QWidget *parent = nullptr);
    ContentList *list() const { return m_list; }
    QVector<TocEntry> toc() const { return m_toc; }
    bool searching() const { return m_busy; } // Überschriften werden noch gesucht
    QRect moreRect(QTreeWidgetItem *it) const; // „⋯“ eines Lesezeichens

protected:
    void showEvent(QShowEvent *) override;

private:
    void pagesChanged();
    void refreshButton();
    void refreshMarks();
    void refreshToc();
    void setToc(const QVector<TocEntry> &l);
    void refreshCurrent();
    void setNote(const QString &text);
    void menu(QTreeWidgetItem *it);
    Canvas *m_c;
    QPointer<Document> m_doc;
    TextButton *m_mark;
    ContentList *m_list;
    QTreeWidgetItem *m_marksHead, *m_tocHead, *m_note, *m_current = nullptr;
    QVector<TocEntry> m_toc;
    QVector<QTreeWidgetItem *> m_items; // je Eintrag in m_toc
    bool m_stale = true, m_busy = false;
    std::shared_ptr<std::atomic_int> m_gen = std::make_shared<std::atomic_int>(0);
};
