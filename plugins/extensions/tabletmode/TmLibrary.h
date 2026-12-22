/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_LIBRARY_H
#define TM_LIBRARY_H

#include <QAbstractListModel>
#include <QJsonObject>
#include <QListView>
#include <QPointer>
#include <QPropertyAnimation>
#include <QStyledItemDelegate>
#include <QTimer>

#include "TmTheme.h"

class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QMenu;

namespace Tm {

class Controller;
class PreviewMaker;
class BrushLibrary;

extern const QString MY_WHEEL;
extern const QString RECENT;
extern const QString UNTAGGED;
extern const QString ALL_BRUSHES;
extern const QString MYPAINT_SET;
extern const QString OLD_SET;

/// "cat:b" for "b) Basic-1", OLD_SET for brushes without Krita's category letter.
QString categoryOf(const QString &name);
QString categoryTitle(const QString &key);
/// Your own brush groups (kept in the settings as JSON, not in Krita's tags), in the saved order.
QList<QPair<QString, QStringList>> brushGroups();
void saveGroups(const QList<QPair<QString, QStringList>> &groups);

class BrushModel : public QAbstractListModel
{
    Q_OBJECT
public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    void setNames(const QStringList &names);
    QStringList names;
};

class BrushRowDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    explicit BrushRowDelegate(BrushLibrary *lib);
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
private:
    BrushLibrary *m_lib;
};

class SetRowDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};

/// Own press handling: tap, hold, drag sideways (to the wheel) and drag up / down (scroll, pen too).
class BrushView : public QListView
{
    Q_OBJECT
public:
    explicit BrushView(BrushLibrary *lib);
    bool scrolling() const;
Q_SIGNALS:
    void tapped(const QString &name);
    void held(const QString &name, const QPoint &gpos);
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    void onHeld();
    void startDrag(const QString &name);
    bool m_down = false;
    QPoint m_start, m_last;
    QString m_name;
    bool m_moved = false;
    QTimer m_hold;
};

/// Bottom-right grip: drag to resize the library.
class LibraryCorner : public QWidget
{
    Q_OBJECT
public:
    explicit LibraryCorner(BrushLibrary *lib);
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    BrushLibrary *m_lib;
    bool m_down = false;
    QPoint m_start;
    QSize m_size0;
};

/// Brush library in the layout of Procreate's, drawn with Krita's theme (port of library.py): sets
/// (Krita's tags, own groups, categories) on the left, one wide row per brush with a real stroke on the
/// right. Tap = use it (tap the current brush again = edit it); hold = menu; drag sideways onto the wheel =
/// put it in that slot.
class BrushLibrary : public Panel
{
    Q_OBJECT
public:
    BrushLibrary(Controller *c, QWidget *parent = nullptr);

    QSize preferredSize(int width, int height) const;
    void openFor(int slot);
    void closeLibrary();
    void reload();
    void noteRecent(const QString &name);
    QStringList setNames(const QString &key) const;
    QString wheelKey(const QString &key) const;
    QStringList namesForWheel(const QString &wheelSet) const;
    QStringList setKeys() const;
    QString currentSet() const;
    void selectSet(const QString &key);
    void tap(const QString &name);
    void use(const QString &name);
    QMenu *buildMenu(const QString &name);
    void newGroup(const QStringList &names = QStringList());
    void addToGroup(const QString &group, const QStringList &names);
    void removeFromGroup(const QString &group, const QString &name);
    void deleteGroup(const QString &group);
    void renameGroup(const QString &group);
    void brushMenu(const QString &name, const QPoint &gpos);
    void wheelChanged();
    void setSelecting(bool on);
    void setRowSize(const QString &key);
    int rowHeight() const;
    void redraw();

    Controller *c;
    int targetSlot = -1;
    bool selecting = false;
    QStringList selected;
    QString current;
    QString rowSize = "M";
    PreviewMaker *maker;
    DragArea *grip;
    QLabel *title;
    QLabel *hint;
    QLineEdit *search;
    IconButton *newBtn, *moreBtn, *closeBtn;
    QListWidget *sets;
    TextButton *plusBtn;
    BrushModel *model;
    BrushView *view;
    QFrame *bar;
    QLabel *count;
    TextButton *fillBtn, *replaceBtn, *doneBtn, *groupBtn;
    LibraryCorner *corner;

Q_SIGNALS:
    void closed();

protected:
    void hideEvent(QHideEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

private:
    void syncCurrent();
    QStringList recent() const;
    void fillSets();
    void setTapped(QListWidgetItem *item);
    void fill();
    void toSlot(int i, const QString &name);
    void updateBar();
    void setSlots(const QStringList &slotList, const QString &text);
    void addToFree();
    void putOnWheel();
    void groupFromSelection();
    void moreMenu();

    QList<QPair<QString, QStringList>> m_tags;
    QPropertyAnimation *m_anim;
    QTimer m_watch;
    QString m_shows;
    bool m_showsSet = false;
};

}

#endif
