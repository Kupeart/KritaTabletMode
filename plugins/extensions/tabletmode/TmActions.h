/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_ACTIONS_H
#define TM_ACTIONS_H

#include <QHash>
#include <QPointer>

#include <functional>

#include "TmTheme.h"

class QMenu;
class QScrollArea;
class QVBoxLayout;

/// The Actions popover (the wrench in the top bar): six tabs - File, Edit, Image, View, Animation, Settings.
/// Switches and sliders sit inside the rows and the popover stays open while they are used; a normal action
/// closes it (port of actions.py).
namespace Tm {

class Controller;

class ActionsPanel : public Panel
{
    Q_OBJECT
public:
    ActionsPanel(Controller *c, QWidget *parent = nullptr);
    void toggle(QWidget *button);
    void place(QWidget *button = nullptr);
    int wantH() const;
    void showTab(const QString &key);
    void refresh();
    QString tab;

    // row kinds (also used by tests)
    QToolButton *action(const QIcon &icon, const QString &text, std::function<void()> fn, bool enabled = true);
    QToolButton *krita(const QString &name, const QString &text = QString(), const QString &iconKey = QString());
    QToolButton *switchRow(const QIcon &icon, const QString &text, std::function<bool()> get, std::function<void(bool)> put);
    QToolButton *kritaSwitch(const QString &name, const QString &text, const QString &iconKey = QString());
    ThickSlider *slider(const QString &name, int lo, int hi, int value, const QString &suffix,
                        std::function<void(int)> changed, std::function<int()> get = nullptr);
    QToolButton *menuRow(const QIcon &icon, const QString &text, std::function<void(QMenu *)> filler);
    void heading(const QString &text);

private:
    QToolButton *button(QIcon icon, const QString &text);
    void tabFile();
    void tabEdit();
    void tabImage();
    void tabView();
    void tabAnim();
    void tabSettings();
    void fillRecent(QMenu *m);
    void fillMoreFile(QMenu *m);
    void fillAllMenus(QMenu *m);
    int zoomGet() const;
    void zoomSet(int v);
    int rotGet() const;
    void rotSet(int v);

    Controller *c;
    QList<std::function<void()>> m_live;
    QHash<QString, TextButton *> m_tabBtns;
    QStringList m_tabOrder;
    QScrollArea *m_area;
    QPointer<QWidget> m_body;
    QVBoxLayout *m_lay = nullptr;
};

}

#endif
