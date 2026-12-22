/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_POPUP_H
#define TM_POPUP_H

#include "TmTheme.h"

#include <functional>

class QAbstractButton;
class QVBoxLayout;

namespace Tm {

class Controller;

/// The small panel that opens from a button of the bottom row: a few rows to tap, or thick sliders.
class Popup : public Panel
{
    Q_OBJECT
public:
    using Fn = std::function<void()>;
    using On = std::function<bool()>;
    struct IconEntry {
        QIcon icon;
        QString tip;
        Fn fn;
        On on;          // empty: not a switch
    };

    Popup(Controller *c, QWidget *parent = nullptr);

    /// Open under / over button, filled by fill(this); the same button again closes it.
    void toggle(const QString &name, QWidget *button, std::function<void(Popup *)> fill);
    /// One tappable row. on() gives the tick; stay keeps the panel open (for switches).
    QToolButton *item(const QIcon &icon, const QString &text, Fn fn, On on = nullptr, bool stay = false);
    ThickSlider *slider(const QString &name, int lo, int hi, int value, const QString &suffix,
                        std::function<void(int)> changed, std::function<void(int)> released = nullptr);
    /// A grid of number chips (brush sizes). A chip in marks is one the user saved on the size slider.
    QList<QPair<QAbstractButton *, qreal>> chipGrid(const QList<qreal> &values, qreal current,
                                                     std::function<void(qreal)> fn, int cols = 6,
                                                     const QList<qreal> &marks = QList<qreal>());
    QWidget *iconRow(const QList<IconEntry> &entries, bool stay = true);
    QString anchor;
    QVBoxLayout *lay;

private:
    void clear();
    void refreshRows();
    Controller *c;
    QList<QPair<QAbstractButton *, On>> m_rows;
};

}

#endif
