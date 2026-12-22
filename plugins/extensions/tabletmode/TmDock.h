/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_DOCK_H
#define TM_DOCK_H

#include <QList>
#include <QPair>
#include <QPointer>
#include <QStringList>

#include <functional>

#include "TmTheme.h"

class QAbstractButton;
class QBoxLayout;
class QCheckBox;
class QComboBox;
class QDockWidget;
class QDoubleSpinBox;
class QHBoxLayout;
class QLabel;

/// The bottom row with the options of the active tool: selection modes, smoothing, transform modes, Apply /
/// Cancel, ... (port of dock.py).
namespace Tm {

class Controller;
class Popup;

extern const QStringList BRUSH_TOOLS;
extern const QStringList FILL_TOOLS;
const int DELAY_MAX = 111;      ///< the rope's longest "delay radius", px

/// How fingers work in the transform box: "procreate" (default) or "split" (pen changes, finger moves).
QString transformTouch();

/// Options of the active tool, above the dock. Every row ends with 'Options' (Krita's Tool Options).
class ActionRow : public Panel
{
    Q_OBJECT
public:
    ActionRow(Controller *c, QWidget *parent = nullptr);
    static QString kindFor(const QString &tool);
    void setTool(const QString &tool);
    void syncSliders();
    void syncChecks();
    void cropRatio(qreal ratio);
    QString transformMode() const;      ///< objectName of the transform mode that is on, "" when none
    void setTransformMode(const QString &action, const QString &obj);
    /// Liquify keeps its own brush size: the side strip's Size slider drives it while Liquify is on.
    QDoubleSpinBox *liquifySizeSpin() const;
    int smoothingMode() const;          ///< 0 none, 1 basic, 2 weighted, 3 stabilizer
    QString smoothMethod() const;       ///< "off", "rope" (Krita's stabilizer) or "shape" (Snap to shape)
    void setSmoothMethod(const QString &method);
    void toggleSmoothing();
    void toggleSymmetry();
    QString selMode() const;
    void refreshMeasure();
    void refreshLasso();
    void toggleTouchMode();
    void toggleSnap();
    bool warpDrawing() const;
    int itemCount() const;              ///< buttons and sliders in the row now
    void toggleWarpPoints();
    void toggleWarpMulti();

    QString kind;                   ///< "" until the first tool
    QString tool;
    int rowsUsed = 1;
    QPointer<IconButton> smoothBtn;
    QPointer<ThickSlider> strength, delay, passes, cornerSl;

Q_SIGNALS:
    void optionsRequested();

private:
    void clearRow();
    struct FillSpin {
        QString name;
        QWidget *spin;
        int lo, hi;
        QString suffix;
    };
    QList<FillSpin> fillSpins() const;
    void fillSliders();
    IconButton *btn(const QString &key, const QString &action = QString(), const QString &tip = QString(),
                    bool checkable = false, std::function<void()> fn = nullptr, const QString &text = QString());
    void addSep();
    IconButton *keyBtn(const QString &iconKey, int key, const QString &tip);
    void toggleCollapsed();
    void rebuildNow();
    void rebuild();
    QDockWidget *optionsDock() const;
    QAbstractButton *modeButton(const QString &obj) const;
    QList<QDoubleSpinBox *> strengthSpins() const;
    QDoubleSpinBox *delaySpin(QCheckBox **box) const;
    void setDelay(int v);
    void setSmoothing(int i);
    void fillSmoothing(Popup *pop);
    void fillSymmetry(Popup *pop);
    void fillAdjust(Popup *pop, const QString &key);
    QWidget *opt(const char *className, const QString &name) const;
    QList<QAbstractButton *> visibleButtons() const;
    QAbstractButton *groupButton(const QString &tipStart) const;
    ThickSlider *spinSlider(const QString &name, QWidget *spin, int lo, int hi, const QString &suffix = QString(),
                            int width = 120, qreal scale = 1.0);
    int comboIndex(const QString &name) const;
    void setCombo(const QString &name, int i);
    QLabel *label(const QString &text, bool bold = false);
    QList<QHBoxLayout *> twoRows();
    void fill(const QString &kind);
    void clickGroup(const QString &tipStart);
    IconButton *dpadButton();
    void fillSelect();
    void fillBrush();
    void fillQuickBrush(Popup *pop);
    void tapHold(IconButton *button, std::function<void()> tap, const QString &name,
                 std::function<void(Popup *)> fillFn);
    void fillTransform();
    void fillAssist();
    QList<QWidget *> assistWidgets() const;

    Controller *c;
    QHBoxLayout *m_lay;
    QBoxLayout *m_cur;          // where the next button goes (selection has two rows)
    QList<QPair<QPointer<QAbstractButton>, QString>> m_checks;     // kept in sync with Krita actions
    QList<std::function<void()>> m_live;                           // bring a button up to date
    QList<QPair<QPointer<ThickSlider>, QPointer<QWidget>>> m_sliders;  // ThickSlider, Krita's spin box
    bool m_rebuildQueued = false;
};

}

#endif
