/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_TESTBRIDGE_H
#define TM_TESTBRIDGE_H

#include <QObject>
#include <QString>

class QTouchDevice;
class QWidget;

namespace Tm {

/// Simulated finger, mouse and pen input for the automatic tests (desktop builds only, never on Android).
/// The input goes in at the window-system level, the same path a real touch screen or pen takes, so Qt's
/// own touch-to-mouse and tablet-to-mouse rules apply. One object for the whole application, found from
/// Python as QApplication.instance().findChild(QObject, "tmTestBridge"); its slots are called with
/// QMetaObject.invokeMethod. Widgets are named by objectName (or class name), points are in the widget's
/// own pixels, or in fractions of its size for the canvas.
class TestBridge : public QObject
{
    Q_OBJECT
public:
    static void ensure();

public Q_SLOTS:
    bool touchDrag(const QString &widget, int x0, int y0, int x1, int y1, int steps);
    bool touchTap(const QString &widget, int x, int y);
    /// two fingers around (cx, cy), radius r: turned by `degrees` and spread by `scale`
    Q_INVOKABLE bool touchTwist(const QString &widget, int cx, int cy, int r, double degrees, double scale, int steps);
    bool mouseDrag(const QString &widget, int x0, int y0, int x1, int y1, int steps);
    bool mouseClick(const QString &widget, int x, int y);
    /// a pen line across a widget (e.g. the canvas class "KisOpenGLCanvas2"), from (fx0, fy0) to (fx1, fy1)
    /// as fractions of its width and height, with the given pressure (0..1) and tilt
    bool penStroke(const QString &widget, double fx0, double fy0, double fx1, double fy1, double pressure,
                   int xTilt, int yTilt, int steps);

private:
    explicit TestBridge(QObject *parent);
    QWidget *find(const QString &name) const;
    QTouchDevice *m_touch = nullptr;
};

}

#endif
