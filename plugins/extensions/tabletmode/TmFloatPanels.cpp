/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmFloatPanels.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QTimer>
#include <QToolButton>

#include "TmController.h"
#include "TmIcons.h"
#include "TmSettings.h"
#include "TmTopBar.h"

namespace Tm {

namespace {
const int DROP_ZONE = 70;          // px from the top of a panel where a dropped grip makes a group

bool isPress(QEvent::Type t)
{
    return t == QEvent::MouseButtonPress || t == QEvent::TabletPress || t == QEvent::TouchBegin;
}
}

GroupHighlight::GroupHighlight(QWidget *parent)
    : QWidget(parent)
{
    setObjectName("tmGroupHighlight");
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    hide();
}

void GroupHighlight::paintEvent(QPaintEvent *)
{
    const Theme &T = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(pen(T.sel, 3));
    QColor fill(T.sel);
    fill.setAlpha(70);
    p.setBrush(fill);
    p.drawRoundedRect(rect().adjusted(2, 2, -2, -2), 8, 8);
    p.setPen(T.text);
    p.drawText(rect(), Qt::AlignCenter, "Drop: group as tabs");
}

GroupBar::GroupBar(PanelGroups *mgr, int gid, QWidget *parent)
    : Panel(parent)
    , m_mgr(mgr)
    , m_gid(gid)
{
    setObjectName("tmGroupBar");
    const int bh = int(sizes().btn * 0.8);
    m_lay = new QHBoxLayout(this);
    m_lay->setContentsMargins(6, 4, 6, 4);
    m_lay->setSpacing(4);
    ungroup = new IconButton(icon("ungroup"), "Take this panel out of the group", this, QString(), false, bh);
    ungroup->setObjectName("tmGroupUngroup");
    connect(ungroup, &QToolButton::clicked, this, [this] { m_mgr->ungroupShown(m_gid); });
    setFixedHeight(bh + 8);
    hide();
}

void GroupBar::build(const QStringList &keys)
{
    const Theme &T = theme();
    for (QToolButton *b : m_tabs) b->deleteLater();
    m_tabs.clear();
    m_lay->removeWidget(ungroup);
    for (const QString &k : keys) {
        if (!m_mgr->members.contains(k)) continue;
        const PanelMember &m = m_mgr->members[k];
        auto *b = new QToolButton(this);
        b->setObjectName("tmGroupTab_" + k);
        b->setText(m.title);
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setFixedHeight(int(sizes().btn * 0.8));
        b->setStyleSheet(QString("QToolButton { background: %1; border: 1px solid %2; border-radius: 6px; color: %3;"
                                 " padding: 0 10px; } QToolButton:checked { background: %4; border: 1px solid %5; }")
                             .arg(Theme::rgba(T.chip), Theme::rgba(T.edge), Theme::rgba(T.text), Theme::rgba(T.sel),
                                  Theme::rgba(T.fill)));
        connect(b, &QToolButton::clicked, this, [this, k] { m_mgr->showTab(m_gid, k); });
        m_lay->addWidget(b, 1);
        m_tabs.insert(k, b);
    }
    m_lay->addWidget(ungroup);
}

void GroupBar::mark(const QString &key)
{
    for (auto it = m_tabs.constBegin(); it != m_tabs.constEnd(); ++it) it.value()->setChecked(it.key() == key);
}

// ====================================================================== the manager
PanelGroups::PanelGroups(Controller *ctrl)
    : QObject(ctrl)
    , c(ctrl)
{
    m_hl = new GroupHighlight(c->host);
}

PanelGroups::~PanelGroups()
{
    for (GroupBar *b : m_bars) {
        if (b) {
            b->hide();
            b->deleteLater();
        }
    }
    m_bars.clear();
    if (m_hl) {
        m_hl->hide();
        m_hl->deleteLater();
    }
}

void PanelGroups::reg(const QString &key, QWidget *widget, const QString &title, std::function<void()> show,
                      std::function<void()> hide, DragArea *grip)
{
    PanelMember m;
    m.key = key;
    m.w = widget;
    m.title = title;
    m.show = show;
    m.hide = hide;
    m.grip = grip;
    members.insert(key, m);
    watch(widget);
    if (grip) {
        connect(grip, &DragArea::dragging, this, [this, key] { dragging(key); });
        connect(grip, &DragArea::moved, this, [this, key] { dropped(key); });
    }
}

void PanelGroups::load()
{
    groups.clear();
    const QJsonDocument d = QJsonDocument::fromJson(setting("panel_groups", "[]").toUtf8());
    for (const QJsonValue &g : d.array()) {
        if (!g.isArray()) continue;
        QStringList keys;
        for (const QJsonValue &k : g.toArray())
            if (members.contains(k.toString())) keys << k.toString();
        if (keys.size() >= 2) groups << keys;
    }
    rebuildBars();
}

void PanelGroups::save()
{
    QJsonArray a;
    for (const QStringList &g : groups) a.append(QJsonArray::fromStringList(g));
    setSetting("panel_groups", QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)));
}

void PanelGroups::watch(QWidget *w)
{
    // every widget inside a panel reports presses here (a button keeps its press to itself)
    if (!w) return;
    QList<QWidget *> all{w};
    all += w->findChildren<QWidget *>();
    for (QWidget *x : all) {
        if (m_watched.contains(x)) continue;
        x->installEventFilter(this);
        m_watched.insert(x);
        connect(x, &QObject::destroyed, this, [this, x] { m_watched.remove(x); });
    }
}

void PanelGroups::rebuildBars()
{
    for (GroupBar *b : m_bars) {
        b->hide();
        b->deleteLater();
    }
    m_bars.clear();
    for (int i = 0; i < groups.size(); ++i) {
        auto *bar = new GroupBar(this, i, c->host);
        bar->build(groups[i]);
        m_bars << bar;
    }
    sync();
}

int PanelGroups::groupOf(const QString &key) const
{
    for (int i = 0; i < groups.size(); ++i)
        if (groups[i].contains(key)) return i;
    return -1;
}

// ------------------------------------------------------------ events
const PanelMember *PanelGroups::memberOf(QObject *obj) const
{
    QWidget *w = qobject_cast<QWidget *>(obj);
    while (w) {
        for (auto it = members.constBegin(); it != members.constEnd(); ++it)
            if (it->w == w) return &it.value();
        w = w->parentWidget();
    }
    return nullptr;
}

bool PanelGroups::eventFilter(QObject *obj, QEvent *ev)
{
    const QEvent::Type t = ev->type();
    if (isPress(t)) {
        if (const PanelMember *m = memberOf(obj)) toFront(m->key);
    } else if (t == QEvent::ChildAdded) {
        QPointer<QObject> o = obj;
        QTimer::singleShot(0, this, [this, o] {
            if (!o) return;
            if (const PanelMember *m = memberOf(o)) watch(m->w);
        });
    } else if (!m_busy && (t == QEvent::Show || t == QEvent::Hide || t == QEvent::Move || t == QEvent::Resize)) {
        for (auto it = members.constBegin(); it != members.constEnd(); ++it) {
            if (it->w != obj) continue;
            const QString key = it.key();
            if (t == QEvent::Show) QTimer::singleShot(0, this, [this, key] { shown(key); });
            else QTimer::singleShot(0, this, &PanelGroups::sync);
            break;
        }
    }
    return false;
}

void PanelGroups::toFront(const QString &key)
{
    if (!members.contains(key) || !members[key].w) return;
    members[key].w->raise();
    const int gi = groupOf(key);
    if (gi >= 0 && gi < m_bars.size()) m_bars[gi]->raise();
}

// ------------------------------------------------------------ groups
QString PanelGroups::anchorKey(int gi) const
{
    // a group's saved place is keyed by the panels in it, not by its number in the list
    if (gi < 0 || gi >= groups.size()) return QString();
    QStringList g = groups[gi];
    g.sort();
    return "panel_group_" + g.join('+');
}

bool PanelGroups::anchor(int gi, QPoint *out) const
{
    const QString key = anchorKey(gi);
    if (key.isEmpty()) return false;
    const QStringList p = setting(key).split(',');
    if (p.size() != 2) return false;
    bool ok1 = false, ok2 = false;
    const int x = p[0].toInt(&ok1), y = p[1].toInt(&ok2);
    if (!ok1 || !ok2) return false;
    *out = QPoint(x, y);
    return true;
}

void PanelGroups::setAnchor(int gi, const QPoint &pt)
{
    const QString key = anchorKey(gi);
    if (!key.isEmpty()) setSetting(key, QString("%1,%2").arg(pt.x()).arg(pt.y()));
}

void PanelGroups::place(const PanelMember &m, const QPoint &pt)
{
    // put a member at pt and tell its owner it was placed by hand (relayout leaves it there)
    if (!m.w) return;
    m_busy = true;
    keepInside(m.w, pt);
    setPlaced(m.w, true);
    if (m.key == "colors") {
        c->savedColors = m.w->pos();
        c->savedColorsSet = true;
    } else {
        c->savePos(m.key, m.w);
    }
    m_busy = false;
}

void PanelGroups::shown(const QString &key)
{
    // a member was opened (by its own button or by a tab): it takes the group's place, the others close
    const int gi = groupOf(key);
    if (gi < 0 || !members.contains(key) || !members[key].w || members[key].w->isHidden()) {
        sync();
        return;
    }
    const PanelMember &m = members[key];
    const int barH = gi < m_bars.size() ? m_bars[gi]->height() + 2 : 0;
    QPoint at;
    if (!anchor(gi, &at)) at = m.w->pos();
    at = QPoint(at.x(), qMax(at.y(), (c->top ? c->top->height() : 0) + 10 + barH));
    place(m, at);
    setAnchor(gi, m.w->pos());
    for (const QString &k : groups[gi]) {
        if (k == key || !members.contains(k)) continue;
        const PanelMember &o = members[k];
        if (o.w && !o.w->isHidden() && o.hide) {
            m_busy = true;
            o.hide();
            m_busy = false;
        }
    }
    sync();
    toFront(key);
}

void PanelGroups::showTab(int, const QString &key)
{
    if (!members.contains(key)) return;
    const PanelMember &m = members[key];
    if (!m.w) return;
    if (m.w->isHidden()) {
        if (m.show) m.show();
    } else {
        shown(key);
    }
}

void PanelGroups::sync()
{
    // each group's tab bar sits on the member that is shown, or hides
    for (int gi = 0; gi < groups.size() && gi < m_bars.size(); ++gi) {
        GroupBar *bar = m_bars[gi];
        const PanelMember *m = nullptr;
        for (const QString &k : groups[gi])
            if (members.contains(k) && members[k].w && !members[k].w->isHidden()) {
                m = &members[k];
                break;
            }
        if (!m) {
            if (!bar->isHidden()) bar->hide();
            continue;
        }
        setAnchor(gi, m->w->pos());
        const int w = qMax(m->w->width(), int(200 * sizes().scale));
        bar->setGeometry(m->w->x(), qMax(0, m->w->y() - bar->height() - 2), w, bar->height());
        bar->mark(m->key);
        if (bar->isHidden()) bar->show();
        bar->raise();
        m->w->raise();
    }
}

QString PanelGroups::targetOf(const QString &key) const
{
    // the member whose top the dragged member's grip is over (not one in the same group)
    if (!members.contains(key) || !members[key].grip) return QString();
    const PanelMember &m = members[key];
    const QPoint g = m.grip->mapToGlobal(m.grip->rect().center());
    const int mine = groupOf(key);
    for (auto it = members.constBegin(); it != members.constEnd(); ++it) {
        const QString k = it.key();
        const PanelMember &o = it.value();
        if (k == key || !o.w || o.w->isHidden() || (mine >= 0 && groupOf(k) == mine)) continue;
        QRect r(o.w->mapToGlobal(QPoint(0, 0)), o.w->size());
        r.setHeight(qMin(r.height(), int(DROP_ZONE * sizes().scale)));
        const int gi = groupOf(k);
        if (gi >= 0 && gi < m_bars.size() && !m_bars[gi]->isHidden()) {
            GroupBar *b = m_bars[gi];
            r = r.united(QRect(b->mapToGlobal(QPoint(0, 0)), b->size()));
        }
        if (r.contains(g)) return k;
    }
    return QString();
}

void PanelGroups::dragging(const QString &key)
{
    const QString t = targetOf(key);
    if (t.isEmpty()) {
        m_hl->hide();
        return;
    }
    QWidget *o = members[t].w;
    m_hl->setGeometry(o->x(), o->y(), o->width(), int(DROP_ZONE * sizes().scale));
    m_hl->show();
    m_hl->raise();
}

void PanelGroups::dropped(const QString &key)
{
    m_hl->hide();
    const QString t = targetOf(key);
    if (t.isEmpty()) {
        sync();
        return;
    }
    const int mine = groupOf(key), theirs = groupOf(t);
    if (mine >= 0) groups[mine].removeAll(key);
    if (theirs >= 0) groups[theirs] << key;
    else groups << QStringList{t, key};
    QList<QStringList> keep;
    for (const QStringList &g : groups)
        if (g.size() >= 2) keep << g;
    groups = keep;
    const int gi = groupOf(key);
    setAnchor(gi, members[t].w->pos());
    save();
    rebuildBars();
    shown(key);                    // the dropped panel is the tab that is shown
    QStringList titles;
    if (gi >= 0)
        for (const QString &k : groups[gi]) titles << members[k].title;
    c->flash(QString::fromUtf8("Grouped: %1").arg(titles.join(QString::fromUtf8(" · "))), QString(), nullptr, true);
}

void PanelGroups::ungroupShown(int gi)
{
    if (gi < 0 || gi >= groups.size()) return;
    QString key;
    for (const QString &k : groups[gi])
        if (members.contains(k) && members[k].w && !members[k].w->isHidden()) {
            key = k;
            break;
        }
    if (key.isEmpty()) return;
    groups[gi].removeAll(key);
    QList<QStringList> keep;
    for (const QStringList &g : groups)
        if (g.size() >= 2) keep << g;
    groups = keep;
    save();
    rebuildBars();
    const PanelMember m = members[key];
    if (m.w) place(m, m.w->pos() + QPoint(30, 30));
    c->flash(QString("%1 is on its own again").arg(m.title), QString(), nullptr, true);
}

}
