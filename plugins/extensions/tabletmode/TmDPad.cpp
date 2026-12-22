/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmDPad.h"
#include "TmController.h"
#include "TmDock.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmSettings.h"
#include "TmTopBar.h"

#include <QAbstractSpinBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QMainWindow>
#include <QSpinBox>

namespace Tm {

namespace {
const int FIRST_DELAY_MS = 380;

QString moveAction(int dx, int dy)
{
    if (dx < 0) return "movetool-move-left";
    if (dx > 0) return "movetool-move-right";
    if (dy < 0) return "movetool-move-up";
    return "movetool-move-down";
}
}

int repeatMs()
{
    return qBound(20, settingInt("hold_repeat_ms", 90), 400);
}

DPad::DPad(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmDPad");
    m_first.setSingleShot(true);
    connect(&m_first, &QTimer::timeout, this, &DPad::startRepeat);
    connect(&m_rep, &QTimer::timeout, this, &DPad::again);
    QGridLayout *g = new QGridLayout(this);
    g->setContentsMargins(6, 6, 6, 6);
    g->setSpacing(4);
    const struct { int dx, dy; const char *key, *tip, *name; } arrows[] = {
        {0, -1, "chevu", "Up", "tmDPadUp"}, {-1, 0, "chevl", "Left", "tmDPadLeft"},
        {1, 0, "chevr", "Right", "tmDPadRight"}, {0, 1, "chevd", "Down", "tmDPadDown"}};
    for (const auto &a : arrows) {
        IconButton *b = new IconButton(icon(a.key), QString("%1 (hold to keep going)").arg(a.tip), nullptr, QString(),
                                       false, sizes().btn);
        b->setObjectName(a.name);
        const int dx = a.dx, dy = a.dy;
        connect(b, &QToolButton::pressed, this, [this, dx, dy] { press(dx, dy); });
        connect(b, &QToolButton::released, this, [this, dx, dy] { release(dx, dy); });
        g->addWidget(b, dy + 1, dx + 1);
    }
    stepBtn = new TextButton("1 px", "One pixel or ten pixels per tap", nullptr, sizes().btn);
    stepBtn->setObjectName("tmDPadStep");
    stepBtn->setCheckable(true);
    stepBtn->setMinimumWidth(sizes().btn);
    connect(stepBtn, &QToolButton::clicked, this, [this] { toggleStep(); });
    g->addWidget(stepBtn, 1, 1);
    closeBtn = new IconButton(icon("x"), "Close the D-pad", nullptr, QString(), false, sizes().btn - 10);
    connect(closeBtn, &QToolButton::clicked, this, &QWidget::hide);
    g->addWidget(closeBtn, 0, 2);
    adjustSize();
    hide();
}

void DPad::toggleStep()
{
    step = stepBtn->isChecked() ? 10 : 1;
    stepBtn->setText(QString("%1 px").arg(step));
}

void DPad::press(int dx, int dy)
{
    const QPoint d(dx, dy);
    m_held.removeAll(d);
    m_held.append(d);
    m_dir = d;                  // the newest arrow wins while several are down
    m_hasDir = true;
    nudge(dx, dy);
    m_rep.stop();
    m_first.start(FIRST_DELAY_MS);
}

void DPad::release(int dx, int dy, bool all)
{
    if (all) {
        m_held.clear();
    } else {
        m_held.removeAll(QPoint(dx, dy));
    }
    if (!m_held.isEmpty()) {    // another arrow is still down: it carries on
        m_dir = m_held.last();
        return;
    }
    m_hasDir = false;
    m_first.stop();
    m_rep.stop();
}

void DPad::startRepeat()
{
    if (m_hasDir) m_rep.start(repeatMs());
}

void DPad::again()
{
    if (!m_hasDir) {
        m_rep.stop();
    } else {
        nudge(m_dir.x(), m_dir.y());
    }
}

QAbstractSpinBox *DPad::transformBox(const QString &name) const
{
    QDockWidget *dock = c->qwin ? c->qwin->findChild<QDockWidget *>("sharedtooldocker") : nullptr;
    if (!dock) return nullptr;
    QAbstractSpinBox *w = dock->findChild<QAbstractSpinBox *>(name);
    return (w && w->isVisibleTo(dock)) ? w : nullptr;
}

namespace {
void addTo(QAbstractSpinBox *box, int delta)
{
    if (QDoubleSpinBox *d = qobject_cast<QDoubleSpinBox *>(box)) {
        d->setValue(d->value() + delta);
    } else if (QSpinBox *s = qobject_cast<QSpinBox *>(box)) {
        s->setValue(s->value() + delta);
    }
}
}

bool DPad::nudge(int dx, int dy)
{
    const QString tool = c->currentTool();
    if (tool == "KritaTransform/KisToolMove") {
        QString name = moveAction(dx, dy);
        if (step >= 10) name += "-more";
        act(name);
        return true;
    }
    if (tool == "KisToolTransform") {
        QAbstractSpinBox *bx = transformBox("translateXBox");
        QAbstractSpinBox *by = transformBox("translateYBox");
        if (!bx || !by) {
            c->flash("Nudging works in Free transform");
            return false;
        }
        if (dx) addTo(bx, dx * step);
        if (dy) addTo(by, dy * step);
        return true;
    }
    c->flash("Pick Move or Free transform to nudge");
    return false;
}

void DPad::toggle()
{
    if (isHidden()) {
        open();
    } else {
        hide();
    }
}

void DPad::open()
{
    adjustSize();
    QWidget *host = parentWidget();
    ActionRow *row = c->row;
    if (!placed(this) && host && row) {
        int x = qMin(host->width() - width() - 12, row->x() + row->width() - width());
        if (c->mirrored()) x = qMax(12, row->x());
        const int topH = c->top ? c->top->height() : 0;
        move(qMax(8, x), qMax(topH + 12, row->y() - height() - 8));
    }
    show();
    raise();
}

void DPad::hideEvent(QHideEvent *e)
{
    Panel::hideEvent(e);
    release(0, 0, true);
}

}
