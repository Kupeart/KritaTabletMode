/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmPopup.h"
#include "TmIcons.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QSizePolicy>
#include <QToolButton>
#include <QVBoxLayout>

#include <memory>

namespace Tm {

Popup::Popup(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setProperty("tmName", QStringLiteral("tmPopup"));
    lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(3);
    hide();
}

void Popup::clear()
{
    while (lay->count()) {
        QLayoutItem *it = lay->takeAt(0);
        if (QWidget *w = it->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete it;
    }
    m_rows.clear();
}

void Popup::refreshRows()
{
    for (const auto &r : m_rows) {
        if (r.first && r.second) r.first->setChecked(r.second());
    }
}

void Popup::toggle(const QString &name, QWidget *button, std::function<void(Popup *)> fill)
{
    if (!isHidden() && anchor == name) {
        hide();
        return;
    }
    anchor = name;
    clear();
    fill(this);
    lay->activate();
    setFixedSize(lay->sizeHint());
    QWidget *host = parentWidget();
    const QPoint at = button->mapTo(host, QPoint(button->width() / 2, 0));
    const int x = qMax(4, qMin(at.x() - width() / 2, host->width() - width() - 4));
    move(x, qMax(4, at.y() - height() - 10));
    show();
    raise();
}

QToolButton *Popup::item(const QIcon &ic, const QString &text, Fn fn, On on, bool stay)
{
    QToolButton *b = new QToolButton();
    b->setText(text);
    if (!ic.isNull()) {
        b->setIcon(ic);
        b->setIconSize(QSize(sizes().icon - 4, sizes().icon - 4));
    }
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setFocusPolicy(Qt::NoFocus);
    b->setMinimumSize(int(210 * qMax(sizes().scale, 0.8)), sizes().btn - 2);
    b->setCheckable(bool(on));
    if (on) b->setChecked(on());
    const Theme &t = theme();
    b->setStyleSheet(QString("QToolButton { text-align: left; padding: 0 10px; border-radius: 7px; border: none; }"
                             "QToolButton:checked { background: %1; border: 1px solid %2; } "
                             "QToolButton:pressed { background: %3; }")
                         .arg(Theme::rgba(t.sel), Theme::rgba(t.fill), Theme::rgba(t.chip)));
    connect(b, &QToolButton::clicked, this, [this, fn, stay] {
        if (!stay) hide();
        if (fn) fn();
        if (stay) refreshRows();
    });
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    lay->addWidget(b);
    b->show();
    if (on) m_rows << qMakePair(static_cast<QAbstractButton *>(b), on);
    return b;
}

ThickSlider *Popup::slider(const QString &name, int lo, int hi, int value, const QString &suffix,
                           std::function<void(int)> changed, std::function<void(int)> released)
{
    ThickSlider *s = new ThickSlider(name, lo, hi, value, suffix, nullptr, 240);
    s->setFixedHeight(sizes().btn - 2);
    if (changed) connect(s, &ThickSlider::changed, this, changed);
    if (released) connect(s, &ThickSlider::released, this, released);
    lay->addWidget(s);
    s->show();
    return s;
}

QList<QPair<QAbstractButton *, qreal>> Popup::chipGrid(const QList<qreal> &values, qreal current,
                                                        std::function<void(qreal)> fn, int cols,
                                                        const QList<qreal> &marks)
{
    QWidget *box = new QWidget();
    QGridLayout *g = new QGridLayout(box);
    g->setContentsMargins(0, 0, 0, 0);
    g->setSpacing(4);
    auto chips = std::make_shared<QList<QPair<QAbstractButton *, qreal>>>();
    for (int k = 0; k < values.size(); ++k) {
        const qreal val = values[k];
        const QString label = QString::number(val, 'g', 6);
        TextButton *b = new TextButton(label, label + " px", nullptr, sizes().btn - 8);
        if (marks.contains(val)) {
            b->setIcon(icon(QStringLiteral("starfill")));
            b->setIconSize(QSize(12, 12));
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        }
        b->setCheckable(true);
        b->setChecked(qAbs(val - current) < 0.5);
        b->setMinimumWidth(int(38 * qMax(sizes().scale, 0.9)));
        connect(b, &QToolButton::clicked, this, [fn, val, chips] {
            fn(val);
            for (const auto &ch : *chips) ch.first->setChecked(qAbs(ch.second - val) < 0.5);
        });
        g->addWidget(b, k / cols, k % cols);
        chips->append(qMakePair(static_cast<QAbstractButton *>(b), val));
    }
    lay->addWidget(box);
    box->show();
    return *chips;
}

QWidget *Popup::iconRow(const QList<IconEntry> &entries, bool stay)
{
    QWidget *box = new QWidget();
    QHBoxLayout *l = new QHBoxLayout(box);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(6);
    for (const IconEntry &e : entries) {
        IconButton *b = new IconButton(e.icon, e.tip, nullptr, QString(), bool(e.on), sizes().btn);
        if (e.on) {
            b->setChecked(e.on());
            m_rows << qMakePair(static_cast<QAbstractButton *>(b), e.on);
        }
        Fn fn = e.fn;
        connect(b, &QToolButton::clicked, this, [this, fn, stay] {
            if (!stay) hide();
            if (fn) fn();
            if (stay) refreshRows();
        });
        l->addWidget(b);
    }
    lay->addWidget(box);
    box->show();
    return box;
}

}
