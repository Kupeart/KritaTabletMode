/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmPen.h"
#include "TmController.h"
#include "TmKapi.h"
#include "TmLayers.h"
#include "TmSettings.h"
#include "TmTopBar.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPointer>
#include <QTabletEvent>

namespace Tm {

const PenAction PEN_ACTIONS[] = {
    {"", "Krita's own"}, {"undo", "Undo"}, {"redo", "Redo"}, {"eraser", "Eraser on / off"},
    {"eyedropper", "Eyedropper"}, {"wheel", "Floating wheel"}, {"library", "Brush library"},
    {"layers", "Layers panel"}, {"clipboard", "Cut / copy menu"}, {"mirror", "Mirror view"},
    {"fit", "Fit to screen"}, {"clean", "Clean canvas"},
};
const int PEN_ACTION_COUNT = int(sizeof(PEN_ACTIONS) / sizeof(PEN_ACTIONS[0]));

static bool isTablet(QEvent::Type t)
{
    return t == QEvent::TabletPress || t == QEvent::TabletRelease;
}

static bool isMouse(QEvent::Type t)
{
    return t == QEvent::MouseButtonPress || t == QEvent::MouseButtonRelease;
}

QString penCode(QEvent *ev)
{
    const QEvent::Type t = ev->type();
    int button;
    if (isTablet(t)) {
        button = int(static_cast<QTabletEvent *>(ev)->button());
    } else if (isMouse(t)) {
        button = int(static_cast<QMouseEvent *>(ev)->button());
    } else {
        return QString();
    }
    if (button == int(Qt::NoButton) || button == int(Qt::LeftButton)) return QString();
    return QString("%1:%2").arg(isTablet(t) ? "t" : "m").arg(button);
}

QString penActionOf(const QString &code)
{
    if (code.isEmpty()) return QString();
    for (int n = 1; n <= 3; ++n) {
        if (setting(QString("pen_code%1").arg(n), "") == code) return setting(QString("pen_act%1").arg(n), "");
    }
    return QString();
}

bool penHandle(Controller *c, QEvent *ev)
{
    const QString action = penActionOf(penCode(ev));
    if (action.isEmpty()) return false;
    const QEvent::Type t = ev->type();
    if (t == QEvent::TabletPress || t == QEvent::MouseButtonPress) {
        const QPoint gpos = t == QEvent::TabletPress ? static_cast<QTabletEvent *>(ev)->globalPos()
                                                     : static_cast<QMouseEvent *>(ev)->globalPos();
        QPointer<Controller> ctrl(c);
        QTimer::singleShot(0, c, [ctrl, action, gpos] { if (ctrl) penRun(ctrl, action, gpos); });
    }
    ev->accept();
    return true;
}

void penRun(Controller *c, const QString &action, const QPoint &gpos)
{
    if (action == "undo") {
        act("edit_undo");
    } else if (action == "redo") {
        act("edit_redo");
    } else if (action == "eraser") {
        c->eraserTapped();
    } else if (action == "eyedropper") {
        c->startSampling(true);
    } else if (action == "wheel") {
        c->wheelAt(gpos);
    } else if (action == "library") {
        c->openLibrary();
    } else if (action == "layers") {
        if (c->layers) c->showLayers(c->layers->isHidden());
    } else if (action == "clipboard") {
        c->quickMenu(gpos);
    } else if (action == "mirror") {
        act("mirror_canvas");
    } else if (action == "fit") {
        act("zoom_to_fit");
    } else if (action == "clean") {
        if (c->top) c->top->panelsBtn->toggle();
    }
}

PenDetector::PenDetector(std::function<void(const QString &)> done, QObject *parent)
    : QObject(parent)
    , m_done(std::move(done))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] { finish(QString()); });
    qApp->installEventFilter(this);
    m_timer.start(10000);
}

PenDetector::~PenDetector()
{
    qApp->removeEventFilter(this);
}

void PenDetector::cancel()
{
    m_done = nullptr;
    m_timer.stop();
    qApp->removeEventFilter(this);
    if (reset) reset();
}

void PenDetector::finish(const QString &code)
{
    if (!m_done) return;
    auto done = m_done;
    m_done = nullptr;
    m_timer.stop();
    qApp->removeEventFilter(this);
    done(code);
}

bool PenDetector::eventFilter(QObject *, QEvent *ev)
{
    if (ev->type() == QEvent::TabletPress || ev->type() == QEvent::MouseButtonPress) {
        const QString code = penCode(ev);
        if (!code.isEmpty()) {
            finish(code);
            ev->accept();
            return true;
        }
    }
    return false;
}

}
