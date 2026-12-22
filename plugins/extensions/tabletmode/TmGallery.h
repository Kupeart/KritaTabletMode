/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_GALLERY_H
#define TM_GALLERY_H

#include <QHash>
#include <QImage>
#include <QPixmap>
#include <QSet>
#include <QTimer>
#include <QWidget>

#include "TmTheme.h"

class QLabel;
class QScrollArea;

/// Gallery (port of gallery.py): big thumbnails of your pictures, like a start screen.
/// - The pictures: the gallery folder and Krita's recent documents, newest first. Thumbnails come from the
///   preview inside .kra / .ora files, or from the image itself.
/// - Tap = open. Hold a picture, then drag it onto another = a stack. Tap a stack = see what is in it; drag a
///   picture up onto the "All pictures" bar = take it out of the stack.
/// - A quick drag scrolls. Hold without moving = the picture is marked; then Duplicate or Delete it.
namespace Tm {

class Controller;
class Gallery;

QImage thumbImage(const QString &path, int size);
/// Move a file to the trash (freedesktop layout on Linux; a ".trash" folder next to it elsewhere).
bool moveToTrash(const QString &path, QString *target = nullptr);
QStringList recentDocuments();

struct GalleryItem {
    bool stack = false;
    QString path;          ///< a file
    int index = -1;        ///< a stack
    bool operator==(const GalleryItem &o) const { return stack == o.stack && path == o.path && index == o.index; }
};

struct GalleryStack {
    QString name, id;
    QStringList files;
};

class GalleryGrid : public QWidget
{
    Q_OBJECT
public:
    GalleryGrid(Gallery *gallery, QScrollArea *area);
    void setItems(const QList<GalleryItem> &items);
    int cols() const;
    void relayout();
    QRectF rectOf(int i) const;
    int indexAt(const QPoint &p) const;

    QList<GalleryItem> items;
    int tileW, tileH, textH, gap;

Q_SIGNALS:
    void opened(const GalleryItem &item);
    void dropped(const GalleryItem &item, const GalleryItem &target);
    void droppedOut(const GalleryItem &item);
    void held(const GalleryItem &item, const QPoint &gpos);
    void moved(const GalleryItem &item, int place);

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    int slot(const QPoint &p) const;
    void aim(const QPoint &p);
    void drawThumb(QPainter &p, const QRectF &rect, const QString &path, qreal alpha = 1.0);
    void lift();
    void autoscroll(QMouseEvent *e);

    Gallery *g;
    QScrollArea *m_area;
    bool m_down = false;
    QPoint m_press, m_gpress;
    int m_scroll0 = 0;
    bool m_scrolling = false;
    int m_idx = -1;
    int m_lifted = -1;
    bool m_liftPosSet = false;
    QPoint m_liftPos, m_liftStart;
    int m_target = -1;
    int m_insert = -1;
    QTimer m_hold;
};

class Gallery : public Panel
{
    Q_OBJECT
public:
    Gallery(Controller *c, QWidget *parent = nullptr);
    QString folder() const;
    QStringList allFiles() const;
    QStringList stackFiles(int i) const;
    QList<GalleryItem> itemList() const;
    QPixmap thumb(const QString &path);
    void open();
    void refresh();
    void showStack(int i);
    void chooseFolder();
    bool isSelected(const GalleryItem &item) const;
    void clearSelection();
    void openPath(const QString &path);

    Controller *c;
    int stackOpen = -1;
    QList<GalleryStack> stacks;
    QStringList sel;
    TextButton *back, *folderBtn, *newBtn;
    IconButton *closeBtn;
    QLabel *title;
    QWidget *bar;
    QLabel *selLabel;
    QHash<QString, TextButton *> selBtns;
    QScrollArea *area;
    GalleryGrid *grid;
    QLabel *empty;

Q_SIGNALS:
    void newRequested();

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    QList<GalleryStack> readStacks() const;
    void saveStacks();
    int stackOf(const QString &path) const;
    QString key(const GalleryItem &item) const;
    QStringList order() const;
    void moved(const GalleryItem &item, int place);
    void loadSome();
    QStringList paths(const GalleryItem &item) const;
    void select(const GalleryItem &item);
    int selStack() const;
    void syncBar();
    QString uniqueCopy(const QString &path) const;
    void duplicateSel();
    void deleteSel();
    void outSel();
    void openItem(const GalleryItem &item);
    void dropped(const GalleryItem &item, const GalleryItem &target);
    void removeFromStacks(const QString &path);
    void droppedOut(const GalleryItem &item);
    void rename(int i);
    void unstack(int i);

    QHash<QString, QPixmap> m_thumbs;       ///< "path|mtime"
    QSet<QString> m_noThumb;
    QStringList m_queue;
    QTimer m_loader;
};

}

#endif
