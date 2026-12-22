/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_SETTINGS_PANEL_H
#define TM_SETTINGS_PANEL_H

#include <QPointer>
#include <QWidget>

#include <functional>

#include "TmTheme.h"

class QBoxLayout;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QStackedWidget;
class QVBoxLayout;

/// Settings side panel (gesture editor, gesture guide, workspaces, tool groups) and the big number pad
/// (port of settings.py).
namespace Tm {

class Controller;
class PenDetector;

/// Horizontal slider that takes touch itself, so the panel's finger scrolling cannot steal the drag.
class SizeBar : public QWidget
{
    Q_OBJECT
public:
    SizeBar(int value, int lo, int hi, QWidget *parent = nullptr);
    int value() const { return m_value; }
    void setValue(int v);
Q_SIGNALS:
    void changed(int value);
    void released();
protected:
    bool event(QEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    void setX(qreal x);
    int m_lo, m_hi, m_value;
};

class Settings : public Panel
{
    Q_OBJECT
public:
    static const int W = 400;
    Settings(Controller *c, QWidget *parent = nullptr);
    void page(int i);
    ThickSlider *repeatSlider() const { return m_repeat; }
    QStackedWidget *stack() const { return m_stack; }
protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
private:
    void general(QVBoxLayout *v);
    void gestures(QVBoxLayout *v);
    void workspaces(QVBoxLayout *v);
    void guide(QVBoxLayout *v);
    void toolGroups(QVBoxLayout *v);
    void check(QVBoxLayout *lay, const QString &text, const QString &key, bool def,
               std::function<void()> after = nullptr);
    void combo(QVBoxLayout *lay, const QString &label, const QList<QPair<QString, QString>> &items,
               const QString &current, std::function<void(const QString &)> fn);
    void sizeChoice(QVBoxLayout *lay);
    void repeatSliderRow(QVBoxLayout *lay);
    void sizeSlider(QVBoxLayout *lay, const QString &label, const QString &key);
    void penRows(QVBoxLayout *lay);
    void button(QVBoxLayout *lay, const QString &key, const QString &text, std::function<void()> fn);
    QJsonObject ws() const;
    void fillWs();
    void saveWs();
    void delWs();

    Controller *c;
    QList<QAbstractButton *> m_tabs;
    QStackedWidget *m_stack = nullptr;
    ThickSlider *m_repeat = nullptr;
    QLineEdit *m_wsName = nullptr;
    QListWidget *m_wsList = nullptr;
    QPointer<PenDetector> m_detector;
};

/// Big touch number pad.
class NumberPad : public Panel
{
    Q_OBJECT
public:
    explicit NumberPad(QWidget *parent = nullptr);
    void open(const QString &title, qreal value, qreal lo, qreal hi, std::function<void(qreal)> fn);
    QLabel *title = nullptr;
    QLabel *value = nullptr;
protected:
    void key(const QString &k);
    void ok();
    qreal m_lo = 0, m_hi = 0;
    std::function<void(qreal)> m_fn;
    bool m_fresh = true, m_signed = false;
    TextButton *m_sign = nullptr;
    QList<TextButton *> m_wide;
};

}

#endif
