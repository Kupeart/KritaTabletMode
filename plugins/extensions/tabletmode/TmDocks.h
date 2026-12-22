/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_DOCKS_H
#define TM_DOCKS_H

#include <QHash>
#include <QIcon>
#include <QJsonObject>
#include <QSet>
#include <QObject>
#include <QPointer>
#include <QStringList>

#include <Qt>

#include <QDockWidget>

#include "TmTheme.h"

class QLineEdit;
class QScrollArea;
class QToolButton;

/// Krita's dockers in Tablet Mode (port of docks.py): floating windows with our own title bar (pin icon,
/// close), a resize corner, remembered geometry, collapse to an edge icon, and an icon-grid picker instead
/// of the long menu. Pinned = stays open. Not pinned = closes on a tap elsewhere or when a tool is picked.
namespace Tm {

class Controller;
class DockManager;

QPair<QString, QString> dockKind(const QString &name);    ///< (category, Krita icon)
QString dockTitle(QDockWidget *d);
QIcon letterIcon(const QString &text);
QString dockPanelQss();                                   ///< "style B" for Krita's widgets in a docker
QIcon dockIcon(QDockWidget *d);

class DockTitleBar : public QWidget
{
    Q_OBJECT
public:
    DockTitleBar(DockManager *mgr, QDockWidget *dock);
    void setPin(bool on);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    IconButton *pin, *closeBtn;
protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    DockManager *m_mgr;
    QDockWidget *m_dock;
};

/// Resize corner of a floating docker.
class DockGrip : public QWidget
{
    Q_OBJECT
public:
    static const int S = 22;
    DockGrip(DockManager *mgr, QDockWidget *dock);
    void place();
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    DockManager *m_mgr;
    QDockWidget *m_dock;
    bool m_down = false;
    QPoint m_p;
    QSize m_size;
};

struct EdgeItem {
    QString name, title;
    QIcon icon;
};

class DockManager : public QObject
{
    Q_OBJECT
public:
    explicit DockManager(Controller *c);
    QList<QDockWidget *> all();
    bool pinned(const QString &name) const;
    void setPinned(QDockWidget *d, bool on);
    QList<QDockWidget *> opened();
    void saveGeo(QDockWidget *d);
    QDockWidget *open(const QString &name, int pin = -1);     ///< pin -1 = leave as it is
    void close(QDockWidget *d);
    void toggle(const QString &name);
    void moved(QDockWidget *d);
    QList<EdgeItem> edgeItems();
    void closeUnpinned();
    void closeAll();
    void restorePinned();
    void fadeNear(const QPoint &gpos);
    void unfade();
    void restore();
    bool isStyled(QDockWidget *d) const { return m_styled.contains(d); }
    QJsonObject geo() const;           ///< saved docker geometries (setting dock_geo)

    Controller *c;
    QStringList collapsed;

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;

private:
    QSet<QString> pins() const;
    void saveOpen();
    void style(QDockWidget *d);

    struct Styled {
        QPointer<QWidget> oldBar;
        Qt::DockWidgetAreas areas;
        QDockWidget::DockWidgetFeatures features;
        DockGrip *grip;
        DockTitleBar *bar;
        QString sheet;
        bool hadInner = false;
    };
    QHash<QDockWidget *, Styled> m_styled;
    QList<QPointer<QDockWidget>> m_all;
    bool m_allRead = false;
    QList<QPointer<QDockWidget>> m_faded;
};

/// Icon grid of every docker: search, favourites (long press) and categories.
class DockPicker : public Panel
{
    Q_OBJECT
public:
    static const int COLS = 5;
    DockPicker(Controller *c, QWidget *parent = nullptr);
    void fill();
    void open();
    QLineEdit *search;
private:
    QSet<QString> favs() const;
    void toggleFav(const QString &name);
    QToolButton *tile(const QIcon &icon, const QString &text, bool on);
    Controller *c;
    QScrollArea *m_scroll;
};

}

#endif
