/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_PEN_H
#define TM_PEN_H

#include <QObject>
#include <QPoint>
#include <QTimer>

#include <functional>

class QEvent;

/// Pen barrel buttons (port of pen.py). Nothing is assigned until the user assigns it: an unassigned button
/// stays with Krita. Pens differ, so each button is detected by pressing it once (Settings > Pen buttons).
namespace Tm {

class Controller;

struct PenAction {
    const char *key;
    const char *label;
};
extern const PenAction PEN_ACTIONS[];
extern const int PEN_ACTION_COUNT;

/// 't:<button>' for a pen event, 'm:<button>' for a driver that sends the button as a mouse button; '' for
/// the tip or anything else.
QString penCode(QEvent *ev);
QString penActionOf(const QString &code);
/// True if this event belongs to an assigned pen button (Krita must not see it).
bool penHandle(Controller *c, QEvent *ev);
void penRun(Controller *c, const QString &action, const QPoint &gpos);

/// Waits for one press of a barrel button anywhere in the window.
class PenDetector : public QObject
{
    Q_OBJECT
public:
    PenDetector(std::function<void(const QString &)> done, QObject *parent = nullptr);
    ~PenDetector() override;
    void cancel();          ///< stop waiting without telling anyone (a new detection took over)
    std::function<void()> reset;
protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
private:
    void finish(const QString &code);
    std::function<void(const QString &)> m_done;
    QTimer m_timer;
};

}

#endif
