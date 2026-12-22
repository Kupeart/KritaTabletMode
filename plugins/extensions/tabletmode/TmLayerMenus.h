/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_LAYER_MENUS_H
#define TM_LAYER_MENUS_H

#include <QHash>
#include <QIcon>
#include <QPoint>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QToolButton>

#include <functional>

#include <kis_types.h>
#include <kis_node.h>

#include "TmTheme.h"

class QGridLayout;
class QLabel;
class QScrollArea;
class QVBoxLayout;

/// The two layer menus (port of layer_menus.py): blend (opacity, blend modes, colour label) and layer
/// actions (with a version each for folders, vector layers and masks). Design: the user's concept art of 14.12.
namespace Tm {

class LayersPanel;

struct BlendTab {
    QString name;
    QStringList modes;      ///< empty + name "Favs" = favourites, "All" = every mode
};
const QList<BlendTab> &blendTabs();
QString blendModeName(const QString &mode);
QStringList blendFavourites();

/// A full-width menu row: icon, text, and on the right a check mark or a switch.
class MenuRow : public QToolButton
{
    Q_OBJECT
public:
    /// switchState: -1 = no switch, 0 / 1 = a switch that is off / on
    MenuRow(const QIcon &icon, const QString &text, std::function<void()> fn, int switchState = -1,
            bool check = false, bool strong = false, QWidget *parent = nullptr);
    QSize sizeHint() const override;
    QString text_;
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    QIcon m_icon;
    int m_switch;
    bool m_check;
    bool m_strong;
};

/// Base: title bar with Rename and close, placed next to the layers panel.
class LayerPopover : public Panel
{
    Q_OBJECT
public:
    LayerPopover(LayersPanel *panel, QWidget *parent);
    void place(const QPoint &gpos);
    bool alive() const;
    KisNodeSP node;
    QLabel *title = nullptr;
protected:
    void renameNode();
    LayersPanel *m_panel;
    QVBoxLayout *m_lay = nullptr;
};

class BlendPanel : public LayerPopover
{
    Q_OBJECT
public:
    BlendPanel(LayersPanel *panel, QWidget *parent = nullptr);
    void openFor(KisNodeSP node, const QPoint &gpos);
    void placeUnder(KisNodeSP node);
    ThickSlider *opacity = nullptr;
    QString tab = QStringLiteral("Favs");
protected:
    void hideEvent(QHideEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    bool event(QEvent *e) override;
private:
    void setTab(const QString &name);
    void fill();
    void star(const QString &mode);
    void setMode(const QString &mode);
    void setOpacity(int v);
    void setLabel(int i);
    QTimer m_redraw;
    bool m_shrink = false;
    int m_shrinkWanted = 0, m_shrinkW = 0, m_shrinkH = 0, m_shrinkX = 0;
    QHash<QString, QToolButton *> m_tabs;
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_modes = nullptr;
    QList<QToolButton *> m_labels;
};

/// The card a thumbnail tap opens (Python: layer_menus.ActionsPanel).
class LayerActionsPanel : public LayerPopover
{
    Q_OBJECT
public:
    LayerActionsPanel(LayersPanel *panel, QWidget *parent = nullptr);
    void openFor(KisNodeSP node, const QPoint &gpos);
    QStringList names;          ///< texts of the rows shown, in order
    QPointer<ThickSlider> opacity;
    bool masksOpen = false;
private:
    struct GridEntry {
        QString icon;
        QString tip;
        std::function<void()> fn;
        int on;             // -1 = a plain button, else its tick
        bool keep;
    };
    void build();
    void again();
    void opacityRow(KisNodeSP node);
    MenuRow *row(const QString &key, const QString &text, std::function<void()> fn, int switchState = -1,
                 bool strong = false, bool keep = false, bool enabled = true);
    void grid(const QList<GridEntry> &entries, int cols = 5);
    GridEntry lockEntry(KisNodeSP node);
    void sep();
    std::function<void()> actFn(const QString &action);
    void layer(KisNodeSP node, bool vector);
    void maskBox();
    void folder(KisNodeSP node);
    void mask(KisNodeSP node);
    void bottomRows(bool merge = true);
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_rows = nullptr;
    QPoint m_gpos;
    QTimer m_redraw;
};

}

#endif
