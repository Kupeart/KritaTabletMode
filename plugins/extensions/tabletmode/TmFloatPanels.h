/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_FLOATPANELS_H
#define TM_FLOATPANELS_H

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>

#include <functional>

#include "TmTheme.h"

class QHBoxLayout;

/// Our floating panels (Colour, Layers, Brushes, References) as "dockers" (port of floatpanels.py): the
/// panel you touch comes to the front; drop one panel's grip onto another panel's top and they become one
/// panel with tabs (a group). Groups are remembered (setting panel_groups).
namespace Tm {

class Controller;
class PanelGroups;

struct PanelMember {
    QString key;
    QPointer<QWidget> w;
    QString title;
    std::function<void()> show, hide;
    QPointer<DragArea> grip;
};

/// The frame on a panel's top while another panel is dragged over it: "drop here to group".
class GroupHighlight : public QWidget
{
    Q_OBJECT
public:
    explicit GroupHighlight(QWidget *parent);
protected:
    void paintEvent(QPaintEvent *e) override;
};

/// Tabs of one group, above the panel that is shown.
class GroupBar : public Panel
{
    Q_OBJECT
public:
    GroupBar(PanelGroups *mgr, int gid, QWidget *parent);
    void build(const QStringList &keys);
    void mark(const QString &key);
    IconButton *ungroup;
private:
    PanelGroups *m_mgr;
    int m_gid;
    QHBoxLayout *m_lay;
    QHash<QString, QToolButton *> m_tabs;
};

class PanelGroups : public QObject
{
    Q_OBJECT
public:
    explicit PanelGroups(Controller *c);
    ~PanelGroups() override;
    void reg(const QString &key, QWidget *widget, const QString &title, std::function<void()> show,
             std::function<void()> hide, DragArea *grip = nullptr);
    void load();
    int groupOf(const QString &key) const;          ///< -1 = none
    void toFront(const QString &key);
    void showTab(int gi, const QString &key);
    void sync();
    void ungroupShown(int gi);

    QHash<QString, PanelMember> members;
    QList<QStringList> groups;

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;

private:
    void save();
    void watch(QWidget *w);
    void rebuildBars();
    const PanelMember *memberOf(QObject *obj) const;
    QString anchorKey(int gi) const;
    bool anchor(int gi, QPoint *out) const;
    void setAnchor(int gi, const QPoint &pt);
    void place(const PanelMember &m, const QPoint &pt);
    void shown(const QString &key);
    QString targetOf(const QString &key) const;
    void dragging(const QString &key);
    void dropped(const QString &key);

    Controller *c;
    QList<GroupBar *> m_bars;
    QSet<QObject *> m_watched;
    GroupHighlight *m_hl;
    bool m_busy = false;
};

}

#endif
