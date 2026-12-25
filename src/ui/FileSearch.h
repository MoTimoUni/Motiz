#pragma once
// Ergebnis der Suche in allen Dateien: je Datei eine Karte mit ihren Textstellen. Antippen öffnet genau diese Stelle.

#include "core/TextIndex.h"

#include <QListView>
#include <QWidget>

class QLabel;
class QStandardItem;
class QStandardItemModel;

class HitList : public QListView {
public:
    explicit HitList(QWidget *parent = nullptr);
    std::function<void(const QModelIndex &, const QPoint &)> tapped, held;
    QRect rowRect(const QModelIndex &i) const { return visualRect(i).translated(viewport()->pos()); }
protected:
    void mousePressEvent(QMouseEvent *) override {}
    void mouseMoveEvent(QMouseEvent *) override {}
    void mouseDoubleClickEvent(QMouseEvent *) override {}
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
};

class FileSearch : public QWidget {
    Q_OBJECT
public:
    explicit FileSearch(QWidget *parent = nullptr);
    // hint: zusätzlicher Hinweis, wo nicht gesucht wird
    void search(const QString &needle, const QVector<TextIndex::Place> &places, const QStringList &files, const QString &hint = {});
    void stop();                            // verwirft das Ergebnis
    bool running() const { return m_index->running(); }
    HitList *list() const { return m_list; }
    QString info() const;
    // Für Tests: Zeilen als Text, „Datei“, „  S. 3 Textstelle“ oder „  +4“
    QStringList rows() const;

signals:
    void openFile(const QString &path);
    void openFolder(const QString &path);
    void openHit(const QString &path, int page, int nth, const QString &needle);
    void menuRequested(const QString &path, const QRect &part); // in Koordinaten von list()

private:
    void add(const QVector<TextIndex::Found> &l);
    void put(int row, int file);           // Zeilen einer Datei einfügen
    void refreshInfo();
    QRect moreRect(const QModelIndex &i) const;
    TextIndex *m_index;
    HitList *m_list;
    QStandardItemModel *m_model;
    QLabel *m_info;
    QString m_needle, m_hint;
    struct File {
        TextIndex::Found f;
        bool open = false;                  // alle Stellen zeigen
        QStandardItem *head = nullptr;
        int rows = 0;
    };
    QVector<File> m_files;
    QHash<QString, int> m_at;
    int m_done = 0, m_total = 0, m_unread = 0;
};
