#pragma once
// Seitenleiste mit Seitenübersicht, Inhaltsverzeichnis und Suche.

#include "Canvas.h"

#include <QAbstractListModel>
#include <QListView>
#include <atomic>

class QLineEdit;
class QListWidget;
class QLabel;
class QTabBar;
class QStackedWidget;
class QTreeWidget;

class PageModel : public QAbstractListModel {
    Q_OBJECT
public:
    explicit PageModel(Canvas *c, QObject *parent);
    int rowCount(const QModelIndex &p = {}) const override;
    QVariant data(const QModelIndex &i, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &i) const override;
    Qt::DropActions supportedDropActions() const override { return Qt::MoveAction; }
    QStringList mimeTypes() const override { return {"application/x-notizblatt-seiten"}; }
    QMimeData *mimeData(const QModelIndexList &l) const override;
    bool dropMimeData(const QMimeData *d, Qt::DropAction a, int row, int col, const QModelIndex &parent) override;
    void reset();
    void touch(quint64 page);
    int current = 0;
private:
    Canvas *m_c;
};

class Sidebar : public QWidget {
    Q_OBJECT
public:
    explicit Sidebar(Canvas *canvas, QWidget *parent = nullptr);
    void setDocument(Document *doc);
    void showSearch();
    QVector<int> selectedPages() const;  // leer, wenn nichts markiert

signals:
    void addPage(QWidget *anchor);
    void pageMenu(const QPoint &global);

private:
    void startSearch(const QString &s);
    void goToHit(int i);
    Canvas *m_c;
    QTabBar *m_tabs;
    QStackedWidget *m_stack;
    QListView *m_pages;
    PageModel *m_model;
    QTreeWidget *m_outline;
    QLineEdit *m_edit;
    QListWidget *m_results;
    QLabel *m_info;
    QTimer m_delay;
    std::shared_ptr<std::atomic_int> m_gen = std::make_shared<std::atomic_int>(0);
    struct Hit {
        quint64 page;
        QVector<QRectF> rects;
    };
    QVector<Hit> m_hits;
};
