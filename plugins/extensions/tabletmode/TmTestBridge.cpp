/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmTestBridge.h"

#include <QtMath>
#include <cmath>

#include <QApplication>
#include <QTabletEvent>
#include <QTest>
#include <QWidget>
#include <QWindow>
#include <qpa/qwindowsysteminterface.h>

namespace Tm {

namespace {

void pump(int ms)
{
    QWindowSystemInterface::flushWindowSystemEvents();
    QTest::qWait(ms);
}

}

void TestBridge::ensure()
{
    if (!qApp->findChild<TestBridge *>("tmTestBridge", Qt::FindDirectChildrenOnly)) {
        new TestBridge(qApp);
    }
}

TestBridge::TestBridge(QObject *parent)
    : QObject(parent)
{
    setObjectName("tmTestBridge");
}

QWidget *TestBridge::find(const QString &name) const
{
    Q_FOREACH (QWidget *top, QApplication::topLevelWidgets()) {
        if (!top->isVisible()) continue;
        if (top->objectName() == name) return top;
        Q_FOREACH (QWidget *w, top->findChildren<QWidget *>()) {
            if (w->isVisible() && (w->objectName() == name || QString(w->metaObject()->className()) == name)) {
                return w;
            }
        }
    }
    return nullptr;
}

bool TestBridge::touchDrag(const QString &widget, int x0, int y0, int x1, int y1, int steps)
{
    QWidget *w = find(widget);
    if (!w || !w->window()->windowHandle()) return false;
    if (!m_touch) m_touch = QTest::createTouchDevice(QTouchDevice::TouchScreen);
    QWindow *win = w->window()->windowHandle();
    auto at = [w](int x, int y) { return w->mapTo(w->window(), QPoint(x, y)); };
    QTest::touchEvent(win, m_touch).press(0, at(x0, y0), win);
    pump(30);
    steps = qMax(1, steps);
    for (int i = 1; i <= steps; ++i) {
        QTest::touchEvent(win, m_touch).move(0, at(x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps), win);
        pump(16);
    }
    QTest::touchEvent(win, m_touch).release(0, at(x1, y1), win);
    pump(30);
    return true;
}

bool TestBridge::touchTwist(const QString &widget, int cx, int cy, int r, double degrees, double scale, int steps)
{
    QWidget *w = find(widget);
    if (!w || !w->window()->windowHandle()) return false;
    if (!m_touch) m_touch = QTest::createTouchDevice(QTouchDevice::TouchScreen);
    QWindow *win = w->window()->windowHandle();
    auto pt = [&](int finger, double t) {
        const double a = qDegreesToRadians(degrees * t) + (finger ? M_PI : 0.0);
        const double rr = r * (1.0 + (scale - 1.0) * t);
        return w->mapTo(w->window(), QPoint(int(cx + rr * std::cos(a)), int(cy + rr * std::sin(a))));
    };
    QTest::touchEvent(win, m_touch).press(0, pt(0, 0), win).press(1, pt(1, 0), win);
    pump(30);
    steps = qMax(1, steps);
    for (int i = 1; i <= steps; ++i) {
        const double t = double(i) / steps;
        QTest::touchEvent(win, m_touch).move(0, pt(0, t), win).move(1, pt(1, t), win);
        pump(16);
    }
    QTest::touchEvent(win, m_touch).release(0, pt(0, 1), win).release(1, pt(1, 1), win);
    pump(30);
    return true;
}

bool TestBridge::touchTap(const QString &widget, int x, int y)
{
    return touchDrag(widget, x, y, x, y, 1);
}

bool TestBridge::mouseDrag(const QString &widget, int x0, int y0, int x1, int y1, int steps)
{
    QWidget *w = find(widget);
    if (!w || !w->window()->windowHandle()) return false;
    QWindow *win = w->window()->windowHandle();
    auto at = [w](int x, int y) { return w->mapTo(w->window(), QPoint(x, y)); };
    QTest::mouseMove(win, at(x0, y0));
    QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, at(x0, y0));
    pump(30);
    steps = qMax(1, steps);
    for (int i = 1; i <= steps; ++i) {
        QTest::mouseMove(win, at(x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps));
        pump(16);
    }
    QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, at(x1, y1));
    pump(30);
    return true;
}

bool TestBridge::mouseClick(const QString &widget, int x, int y)
{
    QWidget *w = find(widget);
    if (!w || !w->window()->windowHandle()) return false;
    if (x < 0 || y < 0) {
        x = w->width() / 2;
        y = w->height() / 2;
    }
    QWindow *win = w->window()->windowHandle();
    const QPoint p = w->mapTo(w->window(), QPoint(x, y));
    QTest::mouseMove(win, p);
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, p);
    pump(30);
    return true;
}

bool TestBridge::penStroke(const QString &widget, double fx0, double fy0, double fx1, double fy1,
                           double pressure, int xTilt, int yTilt, int steps)
{
    QWidget *w = find(widget);
    if (!w || !w->window()->windowHandle()) return false;
    QWindow *win = w->window()->windowHandle();
    auto send = [&](double fx, double fy, Qt::MouseButtons buttons, double p) {
        const QPointF local(fx * w->width(), fy * w->height());
        const QPointF inWin = QPointF(w->mapTo(w->window(), local.toPoint()));
        const QPointF global = QPointF(w->mapToGlobal(local.toPoint()));
        QWindowSystemInterface::handleTabletEvent(win, inWin, global, int(QTabletEvent::Stylus),
                                                  int(QTabletEvent::Pen), buttons, p, xTilt, yTilt,
                                                  0.0, 0.0, 0, 1, Qt::NoModifier);
        pump(8);
    };
    send(fx0, fy0, Qt::NoButton, 0.0);               // hover in
    send(fx0, fy0, Qt::LeftButton, pressure);
    steps = qMax(1, steps);
    for (int i = 1; i <= steps; ++i) {
        send(fx0 + (fx1 - fx0) * i / steps, fy0 + (fy1 - fy0) * i / steps, Qt::LeftButton, pressure);
    }
    send(fx1, fy1, Qt::NoButton, 0.0);
    pump(100);
    return true;
}

}
