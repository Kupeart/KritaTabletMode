/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_DPAD_H
#define TM_DPAD_H

#include <QHash>
#include <QList>
#include <QPoint>
#include <QTimer>

#include "TmTheme.h"

class QAbstractSpinBox;

/// The D-pad: four arrows that nudge the layer (Move tool) or the transform box (Free transform) by 1 or 10 px.
/// Hold an arrow to keep nudging; the speed is the "hold-repeat speed" setting (port of dpad.py).
namespace Tm {

class Controller;

/// Hold-repeat: the gap between two nudges while an arrow is held (Settings).
int repeatMs();

class DPad : public Panel
{
    Q_OBJECT
public:
    DPad(Controller *c, QWidget *parent = nullptr);
    bool nudge(int dx, int dy);
    void toggle();
    void open();
    int step = 1;
    TextButton *stepBtn = nullptr;
    IconButton *closeBtn = nullptr;
protected:
    void hideEvent(QHideEvent *e) override;
private:
    void toggleStep();
    void press(int dx, int dy);
    void release(int dx, int dy, bool all = false);
    void startRepeat();
    void again();
    QAbstractSpinBox *transformBox(const QString &name) const;
    Controller *c;
    bool m_hasDir = false;
    QPoint m_dir;
    QList<QPoint> m_held;
    QTimer m_first;
    QTimer m_rep;
};

}

#endif
