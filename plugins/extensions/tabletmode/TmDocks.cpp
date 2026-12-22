/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmDocks.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScroller>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmLayers.h"
#include "TmSettings.h"
#include "TmTopBar.h"

namespace Tm {

namespace {
const int DOCK_W = 320;
const int EDGE_PX = 18;

struct Kind {
    const char *part, *cat, *icon;
};
// docker objectName (lower case) part -> (category, Krita icon)
const Kind KINDS[] = {{"color", "Colour", "palette-library"}, {"colour", "Colour", "palette-library"},
                      {"palette", "Colour", "palette-library"}, {"gradient", "Colour", "krita_tool_gradient"},
                      {"preset", "Brush", "paintop_settings_02"}, {"brush", "Brush", "paintop_settings_02"},
                      {"layer", "Layers", "all-layers"}, {"channel", "Layers", "channelsdocker"},
                      {"timeline", "Animation", "animation_play"}, {"animation", "Animation", "animation_play"},
                      {"onion", "Animation", "onion_skin_options"}, {"storyboard", "Animation", "view-preview"},
                      {"histogram", "Image", "histogram"}, {"overview", "Image", "zoom-original"},
                      {"history", "Image", "edit-undo"}, {"grid", "Image", "view-grid"},
                      {"tool", "Tool", "configure"}, {"snapshot", "Image", "camera-photo"},
                      {"log", "Other", "document-properties"}, {"recorder", "Animation", "media-record"}};
const QStringList CATS = {"Favourites", "Colour", "Brush", "Layers", "Image", "Animation", "Tool", "Other"};

QSet<QString> splitSet(const QString &s)
{
    QSet<QString> out;
    for (const QString &x : s.split('|'))
        if (!x.isEmpty()) out.insert(x);
    return out;
}

QString joinSorted(const QSet<QString> &s)
{
    QStringList l = s.values();
    l.sort();
    return l.join('|');
}
}

QPair<QString, QString> dockKind(const QString &name)
{
    const QString low = name.toLower();
    for (const Kind &k : KINDS)
        if (low.contains(QLatin1String(k.part))) return {QString::fromLatin1(k.cat), QString::fromLatin1(k.icon)};
    return {"Other", "view-list-details"};
}

QString dockTitle(QDockWidget *d)
{
    QString t = d->windowTitle();
    t.remove('&');
    return t.isEmpty() ? d->objectName() : t;
}

QIcon letterIcon(const QString &text)
{
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(pen(theme().text, 3));
    p.drawRoundedRect(8, 8, 48, 48, 10, 10);
    QFont f = p.font();
    f.setPixelSize(30);
    p.setFont(f);
    p.drawText(pm.rect(), Qt::AlignCenter, text.left(1).toUpper());
    p.end();
    return QIcon(pm);
}

QString dockPanelQss()
{
    const Theme &T = theme();
    const qreal S = sizes().scale;
    const int h = qMax(24, int(32 * S));
    const int k = qMax(16, int(22 * S));
    const int r = k / 2, g = k / 2 + 3, m = (k - k / 2 - 3) / 2 + 1;
    QString q = QString(R"(
QAbstractSpinBox { min-height: %1px; border-radius: 7px; }
QComboBox, QLineEdit { min-height: %1px; border-radius: 7px; padding-left: 8px; background: %2;
    border: 1px solid %3; color: %4; }
QPushButton { min-height: %1px; border-radius: 7px; padding: 0px 10px; background: %2;
    border: 1px solid %3; color: %4; }
QPushButton:checked, QPushButton:pressed { background: %5; }
QToolButton { min-height: %1px; min-width: %1px; border-radius: 6px; }
QToolButton:checked { background: %5; }
QCheckBox, QRadioButton { min-height: %1px; spacing: 8px; }
QCheckBox::indicator, QRadioButton::indicator { width: %6px; height: %6px; background: %2;
    border: 1px solid %7; border-radius: 5px; }
QRadioButton::indicator { border-radius: %8px; }
QCheckBox::indicator:checked, QRadioButton::indicator:checked { background: %5; border: 1px solid %9; image: url(:/tabletmode/icons/check.svg); }
)")
                    .arg(h)
                    .arg(Theme::rgba(T.chip), Theme::rgba(T.edge), Theme::rgba(T.text), Theme::rgba(T.sel))
                    .arg(k)
                    .arg(Theme::rgba(T.dim))
                    .arg(r)
                    .arg(Theme::rgba(T.fill));
    q += QString(R"(QSlider::groove:horizontal { height: %1px; border-radius: 5px; background: %2; }
QSlider::sub-page:horizontal { background: %3; border-radius: 5px; }
QSlider::handle:horizontal { width: %4px; margin: -%5px 0px; border-radius: %6px; background: %7; }
QTabBar::tab { min-height: %8px; padding: 0px 10px; }
)")
             .arg(g)
             .arg(Theme::rgba(T.chip), Theme::rgba(T.sel))
             .arg(k)
             .arg(m)
             .arg(r)
             .arg(Theme::rgba(T.text))
             .arg(h);
    return q;
}

QIcon dockIcon(QDockWidget *d)
{
    const QIcon ic = kritaIcon(dockKind(d->objectName()).second);
    return ic.isNull() ? letterIcon(dockTitle(d)) : ic;
}

// ====================================================================== title bar and grip
DockTitleBar::DockTitleBar(DockManager *mgr, QDockWidget *dock)
    : QWidget(dock)
    , m_mgr(mgr)
    , m_dock(dock)
{
    setObjectName("tmDockTitle");
    const int BTN = sizes().btn;
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(10, 10, 6, 3);          // the top margin is for the grip pill
    lay->setSpacing(2);
    QLabel *lab = new QLabel(dockTitle(dock));
    lab->setStyleSheet(QString("color: %1; background: transparent;").arg(Theme::rgba(theme().text)));
    lab->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    lay->addWidget(lab, 1);
    pin = new IconButton(QIcon(), "Pin: stay open", nullptr, QString(), true, BTN - 8);
    pin->setObjectName("tmDockPin");
    closeBtn = new IconButton(icon("x"), "Close", nullptr, QString(), false, BTN - 8);
    closeBtn->setObjectName("tmDockClose");
    connect(pin, &QToolButton::clicked, this, [mgr, dock](bool on) { mgr->setPinned(dock, on); });
    connect(closeBtn, &QToolButton::clicked, this, [mgr, dock] { mgr->close(dock); });
    lay->addWidget(pin);
    lay->addWidget(closeBtn);
    setPin(mgr->pinned(dock->objectName()));
}

void DockTitleBar::setPin(bool on)
{
    pin->setChecked(on);
    pin->setIcon(icon(on ? "pinned" : "pin"));
    closeBtn->setVisible(on);        // not pinned: a tap outside closes it
}

QSize DockTitleBar::sizeHint() const
{
    return QSize(160, sizes().btn + 6);
}

QSize DockTitleBar::minimumSizeHint() const
{
    return QSize(100, sizes().btn + 6);
}

void DockTitleBar::paintEvent(QPaintEvent *)
{
    const Theme &T = theme();
    QPainter p(this);
    p.fillRect(rect(), T.panel);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(T.dim);
    p.drawRoundedRect((width() - 32) / 2, 5, 32, 4, 2, 2);
    p.setPen(pen(T.edge, 1));
    p.drawLine(0, height() - 1, width(), height() - 1);
}

// ignored events fall through to the QDockWidget, which moves the window
void DockTitleBar::mousePressEvent(QMouseEvent *e)
{
    e->ignore();
}

void DockTitleBar::mouseMoveEvent(QMouseEvent *e)
{
    e->ignore();
}

void DockTitleBar::mouseReleaseEvent(QMouseEvent *e)
{
    e->ignore();
    QPointer<QDockWidget> d = m_dock;
    DockManager *mgr = m_mgr;
    QTimer::singleShot(0, mgr, [mgr, d] {
        if (d) mgr->moved(d);
    });
}

DockGrip::DockGrip(DockManager *mgr, QDockWidget *dock)
    : QWidget(dock)
    , m_mgr(mgr)
    , m_dock(dock)
{
    setObjectName("tmDockGrip");
    setFixedSize(S, S);
    setCursor(Qt::SizeFDiagCursor);
}

void DockGrip::place()
{
    move(m_dock->width() - S, m_dock->height() - S);
    raise();
}

void DockGrip::mousePressEvent(QMouseEvent *e)
{
    m_down = true;
    m_p = e->globalPos();
    m_size = m_dock->size();
}

void DockGrip::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    const QPoint d = e->globalPos() - m_p;
    m_dock->resize(qMax(200, m_size.width() + d.x()), qMax(160, m_size.height() + d.y()));
    place();
}

void DockGrip::mouseReleaseEvent(QMouseEvent *)
{
    m_down = false;
    m_mgr->saveGeo(m_dock);
}

void DockGrip::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(pen(theme().dim, 2));
    for (int i : {6, 12}) p.drawLine(S - 3, i, i, S - 3);
}

// ====================================================================== manager
DockManager::DockManager(Controller *ctrl)
    : QObject(ctrl)
    , c(ctrl)
{
}

QList<QDockWidget *> DockManager::all()
{
    if (!m_allRead) {
        m_allRead = true;
        m_all.clear();
        for (QDockWidget *d : c->docks()) m_all << d;
    }
    QList<QDockWidget *> out;
    for (const auto &d : m_all)
        if (d) out << d;
    return out;
}

QSet<QString> DockManager::pins() const
{
    return splitSet(setting("dock_pins"));
}

bool DockManager::pinned(const QString &name) const
{
    return pins().contains(name);
}

void DockManager::setPinned(QDockWidget *d, bool on)
{
    QSet<QString> p = pins();
    if (on) p.insert(d->objectName());
    else p.remove(d->objectName());
    setSetting("dock_pins", joinSorted(p));
    if (auto *bar = qobject_cast<DockTitleBar *>(d->titleBarWidget())) bar->setPin(on);
    saveOpen();
}

QList<QDockWidget *> DockManager::opened()
{
    QList<QDockWidget *> out;
    for (QDockWidget *d : all())
        if (m_styled.contains(d) && !d->isHidden()) out << d;
    return out;
}

QJsonObject DockManager::geo() const
{
    const QJsonDocument d = QJsonDocument::fromJson(setting("dock_geo", "{}").toUtf8());
    return d.isObject() ? d.object() : QJsonObject();
}

void DockManager::saveGeo(QDockWidget *d)
{
    if (!c->host) return;
    QJsonObject g = geo();
    const QPoint tl = c->host->mapFromGlobal(d->pos());
    g.insert(d->objectName(), QJsonArray{tl.x(), tl.y(), d->width(), d->height()});
    setSetting("dock_geo", QString::fromUtf8(QJsonDocument(g).toJson(QJsonDocument::Compact)));
}

void DockManager::saveOpen()
{
    QStringList names;
    for (QDockWidget *d : opened())
        if (pinned(d->objectName())) names << d->objectName();
    setSetting("dock_open", names.join('|'));
}

void DockManager::style(QDockWidget *d)
{
    if (m_styled.contains(d)) return;
    Styled s;
    s.oldBar = d->titleBarWidget();
    s.areas = d->allowedAreas();
    s.features = d->features();
    d->setAllowedAreas(Qt::NoDockWidgetArea);      // never snaps back into the window while tablet mode runs
    d->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable |
                   QDockWidget::DockWidgetFloatable);
    d->setFloating(true);
    s.bar = new DockTitleBar(this, d);
    d->setTitleBarWidget(s.bar);
    s.grip = new DockGrip(this, d);
    d->installEventFilter(this);
    if (QWidget *inner = d->widget()) {
        s.hadInner = true;
        s.sheet = inner->styleSheet();
        inner->setStyleSheet(s.sheet + dockPanelQss());
        addDragScroll(inner);
    }
    m_styled.insert(d, s);
}

QDockWidget *DockManager::open(const QString &nameIn, int pin)
{
    QDockWidget *d = c->findDock(nameIn);
    if (!d || !c->host) return nullptr;
    const QString name = d->objectName();
    collapsed.removeAll(name);
    if (pin >= 0) setPinned(d, pin > 0);
    if (!pinned(name)) {
        for (QDockWidget *other : opened())           // one unpinned docker at a time
            if (other != d && !pinned(other->objectName())) other->hide();
    }
    style(d);
    if (!d->isFloating()) d->setFloating(true);
    QWidget *host = c->host;
    const QJsonValue gv = geo().value(name);
    int x, y, w, h;
    if (gv.isArray() && gv.toArray().size() == 4) {
        const QJsonArray a = gv.toArray();
        x = a[0].toInt();
        y = a[1].toInt();
        w = a[2].toInt();
        h = a[3].toInt();
    } else {
        w = int(DOCK_W * qMax(0.75, sizes().scale));
        h = qMax(320, qMin(560, host->height() - 200));
        int others = 0;
        for (QDockWidget *o : opened())
            if (o != d) ++others;
        if (c->mirrored()) x = c->leftEdge() + others * (w / 2 + 20);
        else x = c->rightEdge() - w - others * (w / 2 + 20);
        y = (c->top ? c->top->height() : 0) + 16;
    }
    x = qMax(0, qMin(x, host->width() - 120));
    y = qMax(0, qMin(y, host->height() - 80));
    const QPoint g = host->mapToGlobal(QPoint(x, y));
    d->setGeometry(g.x(), g.y(), w, h);
    d->show();
    d->raise();
    m_styled[d].grip->place();
    m_styled[d].grip->show();
    saveOpen();
    c->updateTabs();
    return d;
}

void DockManager::close(QDockWidget *d)
{
    collapsed.removeAll(d->objectName());
    d->hide();
    saveOpen();
    c->updateTabs();
}

void DockManager::toggle(const QString &name)
{
    QDockWidget *d = c->findDock(name);
    if (!d) return;
    if (!d->isHidden() && m_styled.contains(d)) close(d);
    else open(name);
}

void DockManager::moved(QDockWidget *d)
{
    // after a title-bar drag: at a screen edge the docker collapses to an icon, otherwise remember it
    if (d->isHidden() || !c->host) return;
    QWidget *host = c->host;
    const int x = host->mapFromGlobal(d->pos()).x();
    if (x < EDGE_PX || x + d->width() > host->width() - EDGE_PX) {
        d->hide();
        if (!collapsed.contains(d->objectName())) collapsed << d->objectName();
        c->flash(QString("%1 collapsed: tap its icon at the edge").arg(dockTitle(d)));
        c->updateTabs();
        saveOpen();
    } else {
        saveGeo(d);
    }
}

QList<EdgeItem> DockManager::edgeItems()
{
    QList<EdgeItem> out;
    for (const QString &name : collapsed)
        if (QDockWidget *d = c->findDock(name)) out << EdgeItem{name, dockTitle(d), dockIcon(d)};
    return out;
}

void DockManager::closeUnpinned()
{
    bool changed = false;
    for (QDockWidget *d : opened()) {
        if (!pinned(d->objectName())) {
            d->hide();
            changed = true;
        }
    }
    if (changed) c->updateTabs();
}

void DockManager::closeAll()
{
    for (QDockWidget *d : all())
        if (!d->isHidden()) d->hide();
    collapsed.clear();
    saveOpen();
    c->updateTabs();
}

void DockManager::restorePinned()
{
    for (const QString &name : setting("dock_open").split('|'))
        if (!name.isEmpty()) open(name);
}

void DockManager::fadeNear(const QPoint &gpos)
{
    // make dockers near the pen see-through while drawing
    for (QDockWidget *d : opened()) {
        if (d->frameGeometry().adjusted(-90, -90, 90, 90).contains(gpos) && !m_faded.contains(d)) {
            d->setWindowOpacity(0.35);
            m_faded << d;
        }
    }
}

void DockManager::unfade()
{
    for (const auto &d : m_faded)
        if (d) d->setWindowOpacity(1.0);
    m_faded.clear();
}

bool DockManager::eventFilter(QObject *obj, QEvent *ev)
{
    if (ev->type() == QEvent::Resize) {
        auto *d = qobject_cast<QDockWidget *>(obj);
        if (d && m_styled.contains(d)) m_styled[d].grip->place();
    }
    return false;
}

void DockManager::restore()
{
    // give Krita its docker title bars back
    unfade();
    for (auto it = m_styled.begin(); it != m_styled.end(); ++it) {
        QDockWidget *d = it.key();
        const Styled &s = it.value();
        d->removeEventFilter(this);
        d->hide();
        if (d->widget()) removeDragScroll(d->widget());
        if (s.hadInner && d->widget()) d->widget()->setStyleSheet(s.sheet);
        d->setTitleBarWidget(s.oldBar);
        if (s.oldBar) s.oldBar->show();
        d->setAllowedAreas(s.areas);
        d->setFeatures(s.features);
        d->setFloating(false);
        s.bar->deleteLater();
        s.grip->deleteLater();
    }
    m_styled.clear();
    collapsed.clear();
}

// ====================================================================== picker
DockPicker::DockPicker(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmDockPicker");
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(10, 2, 10, 10);
    lay->addWidget(new DragArea(this, this));
    auto *head = new QHBoxLayout;
    search = new QLineEdit;
    search->setPlaceholderText(QString::fromUtf8("Search dockers…"));
    search->setClearButtonEnabled(true);
    head->addWidget(search, 1);
    auto *allc = new IconButton(icon("closeall"), "Close all dockers", nullptr, QString(), false, 36);
    connect(allc, &QToolButton::clicked, this, [this] {
        if (c->docksMgr) c->docksMgr->closeAll();
        hide();
    });
    head->addWidget(allc);
    auto *x = new IconButton(icon("x"), "Close", nullptr, QString(), false, 36);
    connect(x, &QToolButton::clicked, this, &QWidget::hide);
    head->addWidget(x);
    lay->addLayout(head);
    QLabel *hint = new QLabel(QString::fromUtf8("Tap = open · hold = favourite"));
    hint->setProperty("dim", QStringLiteral("true"));
    lay->addWidget(hint);
    m_scroll = new QScrollArea;
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QScroller::grabGesture(m_scroll->viewport(), QScroller::TouchGesture);
    lay->addWidget(m_scroll, 1);
    new ContentDrag(m_scroll);
    resize(560, 500);
    connect(search, &QLineEdit::textChanged, this, [this] { fill(); });
    hide();
}

QSet<QString> DockPicker::favs() const
{
    return splitSet(setting("dock_favs"));
}

void DockPicker::toggleFav(const QString &name)
{
    QSet<QString> f = favs();
    if (f.contains(name)) f.remove(name);
    else f.insert(name);
    setSetting("dock_favs", joinSorted(f));
    QTimer::singleShot(0, this, &DockPicker::fill);
}

QToolButton *DockPicker::tile(const QIcon &ic, const QString &text, bool on)
{
    auto *b = new QToolButton;
    b->setIcon(ic);
    b->setIconSize(QSize(30, 30));
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setText(text.size() <= 16 ? text : text.left(15) + QString::fromUtf8("…"));
    b->setToolTip(text);
    b->setFixedSize(100, 76);
    b->setCheckable(true);
    b->setChecked(on);
    b->setFocusPolicy(Qt::NoFocus);
    return b;
}

void DockPicker::fill()
{
    if (!c->docksMgr) return;
    const QString q = search->text().trimmed().toLower();
    const QSet<QString> fav = favs();
    QHash<QString, QList<QDockWidget *>> groups;
    QList<QDockWidget *> docks = c->docksMgr->all();
    std::sort(docks.begin(), docks.end(), [](QDockWidget *a, QDockWidget *b) {
        return dockTitle(a).toLower() < dockTitle(b).toLower();
    });
    for (QDockWidget *d : docks) {
        if (!q.isEmpty() && !dockTitle(d).toLower().contains(q)) continue;
        const QString name = d->objectName();
        groups[fav.contains(name) ? QString("Favourites") : dockKind(name).first] << d;
    }
    QWidget *body = new QWidget;
    auto *lay = new QVBoxLayout(body);
    lay->setContentsMargins(0, 0, 0, 0);
    for (const QString &cat : CATS) {
        const QList<QDockWidget *> list = groups.value(cat);
        const bool extra = cat == "Layers" && q.isEmpty();
        if (list.isEmpty() && !extra) continue;
        QLabel *h = new QLabel(cat);
        h->setProperty("dim", QStringLiteral("true"));
        lay->addWidget(h);
        auto *grid = new QGridLayout;
        grid->setSpacing(4);
        QList<QToolButton *> tiles;
        if (extra) {
            QToolButton *b = tile(icon("group"), "Layers (tablet)", c->layers && !c->layers->isHidden());
            b->setObjectName("tmPickTabletLayers");
            connect(b, &QToolButton::clicked, this, [this] {
                hide();
                c->showLayers(true);
            });
            tiles << b;
        }
        for (QDockWidget *d : list) {
            const QString name = d->objectName();
            QToolButton *b = tile(dockIcon(d), dockTitle(d), !d->isHidden());
            b->setObjectName("tmPick_" + name);
            auto *hold = new LongPress(b, [this, name] { toggleFav(name); });
            hold->setParent(b);
            connect(b, &QToolButton::clicked, this, [this, name, hold] {
                if (hold->fired()) return;
                hide();
                if (c->docksMgr) c->docksMgr->toggle(name);
            });
            tiles << b;
        }
        for (int i = 0; i < tiles.size(); ++i) grid->addWidget(tiles[i], i / COLS, i % COLS, Qt::AlignLeft);
        grid->setColumnStretch(COLS, 1);
        lay->addLayout(grid);
    }
    lay->addStretch(1);
    m_scroll->setWidget(body);
}

void DockPicker::open()
{
    QWidget *par = parentWidget();
    if (par) {
        resize(qMin(560, par->width() - 40), qMin(520, par->height() - 90));
        move((par->width() - width()) / 2, (c->top ? c->top->height() : 0) + 14);
    }
    search->clear();
    fill();
    show();
    raise();
}

}
