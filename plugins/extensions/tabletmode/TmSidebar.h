/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_SIDEBAR_H
#define TM_SIDEBAR_H

#include "TmTheme.h"

#include <QJsonObject>
#include <QTimer>
#include <QWidget>

#include <functional>

namespace Tm {

class Controller;

qreal sizeToUnit(qreal px);
qreal unitToSize(qreal u);
QString fmtSize(qreal px);

/// Tall touch slider, value 0..1, filled from the bottom, value written inside (rotated). Drag is relative
/// (grab anywhere, move up/down); double tap = type a value. Optional marks (presets): small lines across the
/// slider; a tap near one jumps to it; holding still on a mark asks to delete it, holding still elsewhere asks
/// to save the current value (port of sidebar.VSlider).
class VSlider : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(qreal value READ value)
    Q_PROPERTY(QString text READ text)
public:
    static const int HOLD_MS = 650;

    explicit VSlider(const QString &label, QWidget *parent = nullptr);

    qreal value() const { return m_value; }
    QString text() const { return m_text; }
    QString off() const { return m_off; }
    bool dragging() const { return m_drag; }
    void setValue(qreal v, const QString &text = QString());
    void setText(const QString &text);
    void setOff(const QString &why);
    void setMarks(QList<qreal> marks);
    void setLabel(const QString &label) { m_label = label; update(); }

Q_SIGNALS:
    void valueChanged(qreal value);
    void pressed();
    void released();
    void doubleTapped();
    void markTapped(qreal mark);
    void heldOnMark(qreal mark);
    void heldElsewhere();
    void refused();

protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    qreal yOf(qreal v) const;
    bool markNear(qreal y, qreal *mark) const;
    void held();

    QString m_label;
    QString m_text;
    QString m_off;           // why the slider does nothing for this brush ("" = it works)
    qreal m_value = 0.5;
    QList<qreal> m_marks;    // values 0..1
    bool m_drag = false;
    bool m_moved = false;
    bool m_heldDone = false;
    int m_y0 = 0;
    qreal m_v0 = 0;
    QTimer m_hold;
};

/// The side docker, top to bottom: Shift / Ctrl, size, size pressure, eyedropper, eraser, opacity, opacity
/// pressure, undo, redo, and the tools column switch.
class SideStrip : public Panel
{
    Q_OBJECT
public:
    SideStrip(Controller *c, QWidget *parent = nullptr);

    int preferredHeight() const;
    void fit(int height);
    void syncEraser();
    void syncMarks();
    void applyRepeat();
    void sync(qreal sizePx, qreal opacity);
    QJsonObject presets() const;
    QString presetKey() const;

    IconButton *mods, *pressSize, *picker, *eraser, *opmode, *pressOp, *clear, *undo, *redo, *tools;
    VSlider *size, *opacity;
    bool flowMode = false;

Q_SIGNALS:
    void toolsToggled(bool on);
    void modsToggled(bool on);

private:
    struct Target {
        qreal value = 0;
        std::function<void(qreal)> set;
        qreal lo = 1, hi = 10000;
        bool ok = false;
    };
    Target sizeTarget() const;
    void sizeChanged(qreal u, bool previewOnly = false);
    void store(const QJsonObject &data);
    void presetSave();
    void presetDelete(qreal u);
    void presetTapped(qreal u);
    void opacityChanged(qreal u);
    void swapOpMode();
    void typeSize();
    void typeOpacity();
    void pickerReleased();
    void eraseHoldStart();
    void eraserReleased();

    Controller *c;
    LongPress *m_pickHold;
    LongPress *m_eraseHold;
    bool m_heldEraser = false;
};

/// Shift / Ctrl / Alt chips that stay pressed until tapped again (sent to the canvas as held keys).
class ModifierDrawer : public Panel
{
    Q_OBJECT
public:
    ModifierDrawer(Controller *c, QWidget *parent = nullptr);
    Qt::KeyboardModifiers mods() const;
    void releaseAll();
    QList<IconButton *> buttons;     ///< Shift, Ctrl, Alt

private:
    Controller *c;
};

/// A circle in the middle of the canvas showing the brush size while a size control is dragged.
class SizePreview : public QWidget
{
    Q_OBJECT
public:
    explicit SizePreview(QWidget *parent = nullptr);
    void showSize(qreal diameterScreenPx);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    qreal m_d = 10.0;
    QTimer m_timer;
};

}

#endif
