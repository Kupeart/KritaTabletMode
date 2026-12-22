/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_DIALOGS_H
#define TM_DIALOGS_H

#include <QHash>
#include <QPointer>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QWidget>

#include "TmSettingsPanel.h"

class QAbstractSpinBox;
class QAbstractItemView;
class QLabel;
class QLineEdit;
class QMouseEvent;

/// Krita's own windows (filters, image size, settings, file dialogs, messages, menus...) in the tablet look
/// (port of dialogs.py). One event filter on the application sees every window just before it appears. It
/// loses the desktop frame and gets our header (grip, title, close), tall rounded controls, big check boxes,
/// [-] value [+] number fields that open a number pad, thick scroll bars and finger scrolling. Nothing is
/// rebuilt: every option stays Krita's own. Leaving Tablet Mode puts everything back.
namespace Tm {

class Controller;

int touchH();
QString dialogQss();

/// Grip, title and a close button, in place of the desktop title bar. Drag it to move the window.
class DialogHeader : public QWidget
{
    Q_OBJECT
public:
    explicit DialogHeader(QWidget *win);
    void sync();
    QLabel *label = nullptr;
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    QWidget *m_win;
    bool m_down = false;
    QPoint m_p;
};

/// The rounded body of the window, under everything else.
class DialogBackdrop : public QWidget
{
    Q_OBJECT
public:
    DialogBackdrop(QWidget *win, bool round);
    void place();
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    int m_r;
};

/// Resize corner of a window that can be resized.
class DialogCorner : public QWidget
{
    Q_OBJECT
public:
    static const int S = 26;
    explicit DialogCorner(QWidget *win);
    void place();
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    QWidget *m_win;
    bool m_down = false;
    QPoint m_p;
    QSize m_size;
};

/// The plugin's number pad as a popup over a dialog. A real keyboard works in it too.
class DialogPad : public NumberPad
{
    Q_OBJECT
public:
    DialogPad(QAbstractSpinBox *spin, const QString &name = QString());
protected:
    void hideEvent(QHideEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
private:
    void put(qreal v);
    QPointer<QAbstractSpinBox> m_spin;
    QString m_name;
};

/// Krita's own painter of a list with headings and locks (brush editor), in rows a finger can hit.
class TallRows : public QStyledItemDelegate
{
    Q_OBJECT
public:
    explicit TallRows(QAbstractItemView *view);
    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &i) const override;
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &i) const override;
    QPointer<QAbstractItemDelegate> old;
};

class DialogSkin : public QObject
{
    Q_OBJECT
public:
    explicit DialogSkin(Controller *c);
    ~DialogSkin() override;
    void start();
    void stop();
    bool on = false;
    int errors = 0;
    bool isSkinned(QWidget *w) const { return m_skinned.contains(w); }
protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
private:
    struct Skin {
        Qt::WindowFlags flags;
        bool hasFlags = false;
        QString sheet;
        bool hasSheet = false;
        QPointer<DialogHeader> head;
        QPointer<DialogCorner> corner;
        QPointer<DialogBackdrop> back;
        bool round = false;
        int left = 4;
        int grow = 3;
        QList<QPointer<QWidget>> own;
        QList<QPair<QPointer<QAbstractItemView>, QPointer<QAbstractItemDelegate>>> rows;
        QHash<const QWidget *, QString> names;
    };
    QString kind(QWidget *w) const;
    bool handle(QObject *obj, QEvent *ev);
    void polished(QWidget *w);
    void menu(QWidget *w);
    void later(QWidget *w);
    void late();
    void frameless(QWidget *w);
    void showing(QWidget *w);
    void head(QWidget *w, Skin &s);
    void fit(QWidget *w);
    void shrinkable(QWidget *w);
    void grow(QWidget *w);
    void place(QWidget *w);
    void adapt(QWidget *w);
    void one(QWidget *c);
    bool numberTap(QLineEdit *edit, QMouseEvent *ev);
    void step(QAbstractSpinBox *spin, int by);
    void inside(QWidget *w);
    void restore(QWidget *w);
    void track(QWidget *w);

    Controller *c;
    QHash<QWidget *, Skin> m_skinned;      // window -> what to put back
    QList<QPointer<QWidget>> m_queue;      // windows whose contents changed since the last pass
    QTimer m_timer;
};

QString besideText(QAbstractSpinBox *spin);     ///< the text to the left of a number field
void retag(QWidget *c, const char *name, const QString &value);
void plainText(QWidget *c);                      ///< no underlined keyboard letters
int numberWidth(QAbstractSpinBox *c);
bool isSliderSpin(QWidget *spin);

}

#endif
