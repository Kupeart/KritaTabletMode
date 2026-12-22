/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <cmath>

#include "TmWheel.h"
#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmLibrary.h"
#include "TmSettings.h"
#include "TmSidebar.h"

#include <QConicalGradient>
#include <QDragEnterEvent>
#include <QGestureEvent>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLinearGradient>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPinchGesture>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

#include <kis_canvas_resource_provider.h>

namespace Tm {

const char *MIME = "application/x-tablet-mode-preset";

static QHash<QString, QPixmap> &pixmapCache()
{
    static QHash<QString, QPixmap> cache;
    return cache;
}

QPixmap presetPixmap(const QString &name, int size)
{
    const QString key = name + "@" + QString::number(size);
    QHash<QString, QPixmap> &cache = pixmapCache();
    if (!cache.contains(key)) {
        QPixmap pm;
        if (KisPaintOpPresetSP p = preset(name)) {
            const QImage img = p->image();
            if (!img.isNull()) {
                pm = QPixmap::fromImage(img).scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            }
        }
        cache[key] = pm;
    }
    return cache[key];
}

void clearPresetPixmaps()
{
    pixmapCache().clear();
}

static QStringList padTo(QStringList names, int n)
{
    while (names.size() < n) names << QString();
    return names.mid(0, n);
}

// ------------------------------------------------------------------ SetRow

SetRow::SetRow(WheelPanel *wheel)
    : QWidget(wheel)
    , m_wheel(wheel)
{
    hide();
}

void SetRow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(pen(theme().edge, 1));
    p.setBrush(theme().panel);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 9, 9);
}

void SetRow::fill()
{
    for (QToolButton *b : m_chips) {
        b->hide();
        b->deleteLater();
    }
    m_chips.clear();
    QList<QPair<QString, QString>> items;
    items << qMakePair(QString(), QString("My wheel"));
    for (const auto &t : presetTags()) {
        QString text = t.first;
        while (text.startsWith('*') || text.startsWith(' ')) text.remove(0, 1);
        items << qMakePair(t.first, text);
    }
    const QString current = setting("wheel_set", "");
    const int gap = 5;
    const int room = m_wheel->height() - WheelPanel::TAB_H - 8;
    int columns = 1;
    int high = sizes().btn - 6;
    const int n = items.size();
    auto ceilDiv = [](int a, int b) { return (a + b - 1) / b; };
    while (columns < 3 && ceilDiv(n, columns) * high + 2 * gap > room) ++columns;
    const int rows = ceilDiv(n, columns);
    high = qMax(22, qMin(high, (room - 2 * gap) / rows));
    const int columnW = qMin((m_wheel->width() - 2 * gap) / columns, int(220 * qMax(sizes().scale, 0.8)));
    for (int i = 0; i < n; ++i) {
        const QString key = items[i].first;
        QToolButton *b = new QToolButton(this);
        b->setText((key == current ? QString::fromUtf8("•  ") : QString("     ")) + items[i].second);
        b->setCheckable(true);
        b->setChecked(key == current);
        b->setFocusPolicy(Qt::NoFocus);
        b->setStyleSheet(QString("QToolButton { border: none; border-radius: 7px; padding: 0px 8px; "
                                 "text-align: left; } QToolButton:checked { background: %1; }")
                             .arg(Theme::rgba(theme().hi)));
        connect(b, &QToolButton::clicked, this, [this, key] {
            hide();
            m_wheel->chooseSet(key);
        });
        b->setGeometry(gap + columnW * (i / rows), gap + high * (i % rows), columnW, high);
        b->show();
        m_chips << b;
    }
    setFixedSize(columnW * columns + 2 * gap, rows * high + 2 * gap);
}

void SetRow::open()
{
    fill();
    move((m_wheel->width() - width()) / 2, WheelPanel::TAB_H + 4);
    show();
    raise();
}

// ------------------------------------------------------------------ colour wheel

void keepHsv(const QColor &c, qreal &h, qreal &s, qreal &v)
{
    // a colour that is the one shown already changes nothing (8-bit rounding would move the handles)
    const QColor now = QColor::fromHsvF(std::fmod(h + 1.0, 1.0), s, v);
    if (qMax(qAbs(now.red() - c.red()), qMax(qAbs(now.green() - c.green()), qAbs(now.blue() - c.blue()))) <= 0) {
        return;
    }
    qreal h2, s2, v2;
    c.getHsvF(&h2, &s2, &v2);
    if (v2 <= 0) {          // black has no hue or saturation
        v = v2;
        return;
    }
    if (h2 >= 0) h = h2;    // grey has no hue
    s = s2;
    v = v2;
}

ColorWheel::ColorWheel(QWidget *parent, int ring)
    : QWidget(parent)
    , m_ring(ring)
{
}

void ColorWheel::setColor(const QColor &c)
{
    if (m_mode) return;
    qreal h = m_h, s = m_s, v = m_v;
    keepHsv(c, h, s, v);
    if (qAbs(h - m_h) + qAbs(s - m_s) + qAbs(v - m_v) > 1e-3) {
        m_h = h;
        m_s = s;
        m_v = v;
        update();
    }
}

QColor ColorWheel::color() const
{
    return QColor::fromHsvF(std::fmod(m_h, 1.0), m_s, m_v);
}

void ColorWheel::geom(QPointF *c, qreal *rOut, qreal *rIn, QRectF *sq) const
{
    const qreal side = qMin(width(), height());
    *c = QPointF(width() / 2.0, height() / 2.0);
    *rOut = side / 2 - 1;
    *rIn = *rOut - m_ring;
    const qreal s = (*rIn - 6) * qSqrt(2.0);
    *sq = QRectF(c->x() - s / 2, c->y() - s / 2, s, s);
}

void ColorWheel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPointF c;
    qreal rOut, rIn;
    QRectF sq;
    geom(&c, &rOut, &rIn, &sq);
    QConicalGradient g(c, 0);
    for (int i = 0; i <= 12; ++i) {     // hue runs counter-clockwise, like the handle
        g.setColorAt(i / 12.0, QColor::fromHsvF(std::fmod(i / 12.0, 1.0), 1, 1));
    }
    QPainterPath ring;
    ring.addEllipse(c, rOut, rOut);
    ring.addEllipse(c, rIn, rIn);
    p.fillPath(ring, QBrush(g));
    QLinearGradient hx(sq.topLeft(), sq.topRight());
    hx.setColorAt(0, QColor(255, 255, 255));
    hx.setColorAt(1, QColor::fromHsvF(std::fmod(m_h, 1.0), 1, 1));
    p.fillRect(sq, hx);
    QLinearGradient vy(sq.topLeft(), sq.bottomLeft());
    vy.setColorAt(0, QColor(0, 0, 0, 0));
    vy.setColorAt(1, QColor(0, 0, 0, 255));
    p.fillRect(sq, vy);
    const qreal a = m_h * 2 * M_PI;
    const qreal rm = (rIn + rOut) / 2;
    const QPointF hp(c.x() + rm * qCos(a), c.y() - rm * qSin(a));
    p.setBrush(Qt::NoBrush);
    p.setPen(pen(QColor(255, 255, 255), 2.5));
    p.drawEllipse(hp, m_ring / 2.0 - 1, m_ring / 2.0 - 1);
    const QPointF sp(sq.left() + m_s * sq.width(), sq.top() + (1 - m_v) * sq.height());
    p.setPen(pen(m_v < 0.6 ? QColor(255, 255, 255) : QColor(0, 0, 0), 2));
    p.drawEllipse(sp, 7, 7);
}

void ColorWheel::mousePressEvent(QMouseEvent *e)
{
    QPointF c;
    qreal rOut, rIn;
    QRectF sq;
    geom(&c, &rOut, &rIn, &sq);
    const qreal d = std::hypot(e->pos().x() - c.x(), e->pos().y() - c.y());
    if (rIn - 4 <= d && d <= rOut + 2) {
        m_mode = 1;
    } else if (sq.adjusted(-8, -8, 8, 8).contains(QPointF(e->pos()))) {
        m_mode = 2;
    } else {
        m_mode = 0;
        e->ignore();
        return;
    }
    apply(e->pos());
}

void ColorWheel::mouseMoveEvent(QMouseEvent *e)
{
    if (m_mode) {
        apply(e->pos());
    } else {
        e->ignore();
    }
}

void ColorWheel::mouseReleaseEvent(QMouseEvent *e)
{
    if (!m_mode) e->ignore();
    m_mode = 0;
}

void ColorWheel::apply(const QPoint &pos)
{
    QPointF c;
    qreal rOut, rIn;
    QRectF sq;
    geom(&c, &rOut, &rIn, &sq);
    if (m_mode == 1) {
        const qreal a = qAtan2(-(pos.y() - c.y()), pos.x() - c.x());
        m_h = std::fmod(a / (2 * M_PI) + 1.0, 1.0);
    } else {
        m_s = qBound(0.0, (pos.x() - sq.left()) / sq.width(), 1.0);
        m_v = qBound(0.0, 1 - (pos.y() - sq.top()) / sq.height(), 1.0);
    }
    update();
    Q_EMIT colorChanged(color());
}

// ------------------------------------------------------------------ HSV sliders

HsvSliders::HsvSliders(QWidget *parent)
    : QWidget(parent)
{
}

void HsvSliders::setColor(const QColor &c)
{
    if (m_bar >= 0) return;
    keepHsv(c, m_h, m_s, m_v);
    update();
}

QList<QRectF> HsvSliders::rects() const
{
    const int h = qMin(30, height() / 4);
    const int gap = (height() - 3 * h) / 4;
    QList<QRectF> out;
    for (int i = 0; i < 3; ++i) out << QRectF(4, gap + i * (h + gap), width() - 8, h);
    return out;
}

void HsvSliders::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal vals[3] = {m_h, m_s, m_v};
    const QList<QRectF> rs = rects();
    for (int i = 0; i < 3; ++i) {
        const QRectF r = rs[i];
        QLinearGradient g(r.topLeft(), r.topRight());
        for (int k = 0; k <= 6; ++k) {
            const qreal t = k / 6.0;
            qreal hsv[3] = {m_h, m_s, m_v};
            hsv[i] = i == 0 ? qMin(t, 0.999) : t;
            g.setColorAt(t, QColor::fromHsvF(hsv[0], hsv[1], hsv[2]));
        }
        p.setPen(pen(theme().edge, 1));
        p.setBrush(QBrush(g));
        p.drawRoundedRect(r, 6, 6);
        const qreal x = r.left() + vals[i] * r.width();
        p.setBrush(Qt::NoBrush);
        p.setPen(pen(QColor(0, 0, 0), 4));
        p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
        p.setPen(pen(QColor(255, 255, 255), 2));
        p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
    }
}

void HsvSliders::mousePressEvent(QMouseEvent *e)
{
    const QList<QRectF> rs = rects();
    for (int i = 0; i < 3; ++i) {
        if (rs[i].adjusted(0, -6, 0, 6).contains(QPointF(e->pos()))) {
            m_bar = i;
            mouseMoveEvent(e);
            return;
        }
    }
}

void HsvSliders::mouseMoveEvent(QMouseEvent *e)
{
    if (m_bar < 0) return;
    const QRectF r = rects()[m_bar];
    const qreal t = qBound(0.0, (e->pos().x() - r.left()) / r.width(), 1.0);
    if (m_bar == 0) {
        m_h = qMin(t, 0.999);
    } else if (m_bar == 1) {
        m_s = t;
    } else {
        m_v = t;
    }
    update();
    Q_EMIT colorChanged(QColor::fromHsvF(m_h, m_s, m_v));
}

void HsvSliders::mouseReleaseEvent(QMouseEvent *)
{
    m_bar = -1;
}

// ------------------------------------------------------------------ Swatches

Swatches::Swatches(QWidget *parent, int cols)
    : QWidget(parent)
    , m_cols(cols)
{
}

void Swatches::setColors(const QList<QColor> &colors, const QString &empty)
{
    m_colors = colors;
    m_empty = empty;
    update();
}

QRectF Swatches::rectAt(int i) const
{
    const int n = qMax(1, int(m_colors.size()));
    int cols = m_cols;
    while (cols < 24 && (n + cols - 1) / cols * (width() / qreal(cols)) > height()) ++cols;
    const qreal c = width() / qreal(cols);
    return QRectF((i % cols) * c + 1, (i / cols) * c + 1, c - 2, c - 2);
}

void Swatches::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    if (m_colors.isEmpty()) {
        p.setPen(theme().dim);
        p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, m_empty);
        return;
    }
    for (int i = 0; i < m_colors.size(); ++i) p.fillRect(rectAt(i), m_colors[i]);
}

void Swatches::mousePressEvent(QMouseEvent *e)
{
    for (int i = 0; i < m_colors.size(); ++i) {
        if (rectAt(i).adjusted(-1, -1, 1, 1).contains(QPointF(e->pos()))) {
            Q_EMIT picked(m_colors[i]);
            return;
        }
    }
}

// ------------------------------------------------------------------ ColorPanel

ColorPanel::ColorPanel(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setProperty("tmName", QStringLiteral("tmColorPanel"));
    const qreal W = sizes().wheel;
    QVBoxLayout *lay = new QVBoxLayout(this);
    lay->setContentsMargins(12, 4, 12, 12);
    lay->setSpacing(4);
    QHBoxLayout *head = new QHBoxLayout();
    grip = new DragArea(this, this);
    head->addWidget(grip, 1);
    pin = new IconButton(icon("pin"), "Keep this window open (touching the canvas does not close it)", nullptr,
                         QString(), true, int(sizes().btn * 0.8));
    pin->setChecked(settingBool("colors_pinned", false));
    connect(pin, &QToolButton::toggled, this, [](bool on) { setSettingBool("colors_pinned", on); });
    head->addWidget(pin);
    IconButton *x = new IconButton(icon("x"), "Close", nullptr, QString(), false, int(sizes().btn * 0.8));
    connect(x, &QToolButton::clicked, this, &QWidget::hide);
    head->addWidget(x);
    lay->addLayout(head);
    int side = int(settingInt("colors_side", 360) * W);
    side = qMax(int(220 * W), qMin(int(720 * W), side));
    wheel = new ColorWheel(this, int(30 * W));
    wheel->setFixedSize(side, side);
    auto setFgColor = [this](const QColor &col) { setFg(c->vm(), col); };
    connect(wheel, &ColorWheel::colorChanged, this, setFgColor);
    hsv = new HsvSliders(this);
    hsv->setFixedSize(side, side);
    connect(hsv, &HsvSliders::colorChanged, this, setFgColor);
    swatches = new Swatches(this);
    swatches->setFixedSize(side, side);
    connect(swatches, &Swatches::picked, this, setFgColor);
    m_pages = {wheel, hsv, swatches};
    for (QWidget *pg : m_pages) lay->addWidget(pg);
    QHBoxLayout *tabs = new QHBoxLayout();
    tabs->setSpacing(6);
    const char *names[] = {"Wheel", "HSV sliders", "Swatches"};
    const Theme &t = theme();
    for (int i = 0; i < 3; ++i) {
        QToolButton *b = new QToolButton(this);
        b->setText(names[i]);
        b->setCheckable(true);
        b->setFixedHeight(int(sizes().btn * 0.85));
        b->setStyleSheet(QString("QToolButton { background: %1; border: 1px solid %2; border-radius: 6px; color: %3; "
                                 "padding: 0 10px; } QToolButton:checked { background: %4; border: 1px solid %5; }")
                             .arg(Theme::rgba(t.chip), Theme::rgba(t.edge), Theme::rgba(t.text), Theme::rgba(t.sel),
                                  Theme::rgba(t.fill)));
        connect(b, &QToolButton::clicked, this, [this, i] { setPage(i); });
        tabs->addWidget(b, 1);
        m_tabBtns << b;
    }
    lay->addLayout(tabs);
    m_page = settingInt("colors_page", 0) % 3;
    setPage(m_page);
    adjustSize();
    m_corner = new SideCorner(this);
    hide();
}

void ColorPanel::setSide(int side, bool save)
{
    // Resize corner (user 12-18: every docker can change size): the wheel, sliders and swatches grow.
    const qreal W = sizes().wheel;
    side = qMax(int(220 * W), qMin(int(720 * W), side));
    for (QWidget *pg : m_pages) pg->setFixedSize(side, side);
    adjustSize();
    if (save) setSetting("colors_side", QString::number(qRound(side / W)));
}

void ColorPanel::resizeEvent(QResizeEvent *e)
{
    Panel::resizeEvent(e);
    if (m_corner) {
        m_corner->move(width() - m_corner->width() - 2, height() - m_corner->height() - 2);
        m_corner->raise();
    }
}

void ColorPanel::setPage(int i)
{
    m_page = i;
    setSetting("colors_page", QString::number(i));
    for (int k = 0; k < m_pages.size(); ++k) {
        m_pages[k]->setVisible(k == i);
        m_tabBtns[k]->setChecked(k == i);
    }
    sync(true);
}

void ColorPanel::sync(bool refresh)
{
    if (!c->view()) return;
    const QColor col = fgColor(c->vm());
    wheel->setColor(col);
    hsv->setColor(col);
    if (m_page == 2 && (refresh || swatches->colors().isEmpty())) {
        const QStringList names = paletteNames();
        QString name = setting("wheel_palette", "");
        if (!names.contains(name)) name = names.contains("Default") ? "Default" : (names.isEmpty() ? QString() : names.first());
        QList<QColor> list;
        if (c->wheel) list = c->wheel->recent.mid(0, 16);
        list += paletteColors(name);
        swatches->setColors(list, "No palette");
    }
}

SideCorner::SideCorner(ColorPanel *target)
    : QWidget(target)
    , m_t(target)
{
    setFixedSize(22, 22);
    setCursor(Qt::SizeFDiagCursor);
}

void SideCorner::mousePressEvent(QMouseEvent *e)
{
    m_down = true;
    m_p = e->globalPos();
    m_side = m_t->wheel->width();
}

void SideCorner::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    const QPoint d = e->globalPos() - m_p;
    m_t->setSide(m_side + qMax(d.x(), d.y()));
}

void SideCorner::mouseReleaseEvent(QMouseEvent *)
{
    if (!m_down) return;
    m_down = false;
    m_t->setSide(m_t->wheel->width(), true);
}

void SideCorner::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(pen(theme().dim, 2));
    for (int i : {6, 12}) p.drawLine(width() - 3, i, i, height() - 3);
}

// ------------------------------------------------------------------ WheelPanel

WheelPanel::WheelPanel(Controller *ctrl, QWidget *parent)
    : QWidget(parent)
    , c(ctrl)
{
    setObjectName("tmWheel");
    setAcceptDrops(true);
    setAttribute(Qt::WA_AcceptTouchEvents, true);
    grabGesture(Qt::PinchGesture);
    const qreal W = sizes().wheel;
    m_rd = int(160 * W);
    m_arcOut = int(22 * W);
    m_long.setSingleShot(true);
    connect(&m_long, &QTimer::timeout, this, &WheelPanel::slotLongPress);

    m_wheel = new ColorWheel(this, 16);
    connect(m_wheel, &ColorWheel::colorChanged, this, &WheelPanel::setColor);
    m_sliders = new HsvSliders(this);
    connect(m_sliders, &HsvSliders::colorChanged, this, &WheelPanel::setColor);
    m_paletteGrid = new Swatches(this);
    connect(m_paletteGrid, &Swatches::picked, this, &WheelPanel::setColor);
    m_historyGrid = new Swatches(this, 6);
    connect(m_historyGrid, &Swatches::picked, this, &WheelPanel::setColor);
    m_pages = {m_wheel, m_sliders, m_paletteGrid, m_historyGrid};
    page = settingInt("wheel_page", 0) % 4;

    const Theme &t = theme();
    auto btn = [&](const QString &key, const QString &tip, std::function<void()> fn, bool checkable) {
        IconButton *b = new IconButton(icon(key), tip, this, QString(), checkable);
        b->setStyleSheet(QString("QToolButton { background: %1; border: 1px solid %2; border-radius: 6px; }"
                                 "QToolButton:pressed { background: %3; } QToolButton:checked { background: %4; "
                                 "border: 1px solid %5; }")
                             .arg(Theme::rgba(t.chip), Theme::rgba(t.edge), Theme::rgba(t.hi), Theme::rgba(t.sel),
                                  Theme::rgba(t.fill)));
        connect(b, &QToolButton::clicked, this, [fn] { fn(); });
        return b;
    };
    m_mirrorBtn = btn("mirrorview", "Mirror the canvas view", [] { act("mirror_canvas"); }, true);
    m_libBtn = btn("brushes", "Brush library (or pinch out on the wheel)", [this] { Q_EMIT libraryRequested(-1); },
                   false);
    m_libBtn->setObjectName("tmWheelLibrary");
    m_moreBtn = btn("more", QString::fromUtf8("Clear, colour page, lock, size, slots…"), [this] { tagMenu(); }, false);
    m_buttons = {m_mirrorBtn, m_libBtn, m_moreBtn};
    sets = new SetRow(this);
    reloadSlots();
    geometryUpdate();
}

void WheelPanel::geometryUpdate()
{
    // A big colour circle, with the brushes small in one thin ring around it (more brushes than fit make the
    // whole wheel a bit wider, never a second ring).
    const qreal W = sizes().wheel;
    const int btn = sizes().btn;
    m_small = false;
    const int n = qMax(1, slotNames.isEmpty() ? settingInt("wheel_count", 10) : int(slotNames.size()));
    m_slotR = int(16 * W);
    const int fit = int(qCeil(n * (2 * m_slotR + SLOT_GAP) / (2 * M_PI)));
    const int rs = qMax(int(166 * W) - m_slotR - 5, fit);
    m_rings = {qMakePair(rs, n)};
    m_rd = rs + m_slotR + 5;
    m_arcOut = int(22 * W);
    const int R = m_rd + m_arcOut + 4;
    cx = R;
    cy = TAB_H + R - 6;
    setFixedSize(2 * R, int(cy + R + 34 + btn + 14 + 30 * W));
    const int inner = int(2 * (rs - m_slotR - 6));
    for (int i = 0; i < m_pages.size(); ++i) {
        const int side = i == 0 ? inner : int(inner * 0.74);
        m_pages[i]->setGeometry(int(cx - side / 2.0), int(cy - side / 2.0), side, side);
        m_pages[i]->setVisible(i == page);
    }
    const int y = int(cy + m_rd + 34);
    const int x0 = int(cx - (m_buttons.size() * (btn + 6) - 6) / 2.0);
    for (int i = 0; i < m_buttons.size(); ++i) m_buttons[i]->move(x0 + i * (btn + 6), y);
    m_recentY = y + btn + 10;
    update();
}

void WheelPanel::nextPage()
{
    page = (page + 1) % 4;
    setSetting("wheel_page", QString::number(page));
    for (int i = 0; i < m_pages.size(); ++i) m_pages[i]->setVisible(i == page);
    fillPage();
}

void WheelPanel::fillPage()
{
    if (page == 2) {
        const QStringList names = paletteNames();
        QString name = setting("wheel_palette", "");
        if (!names.contains(name)) name = names.contains("Default") ? "Default" : (names.isEmpty() ? QString() : names.first());
        m_paletteGrid->setColors(paletteColors(name), "No palette (pick one from the tab)");
    } else if (page == 3) {
        m_historyGrid->setColors(recent, "Colours you use show up here");
    }
}

void WheelPanel::setColor(const QColor &col)
{
    setFg(c->vm(), col);
}

void WheelPanel::setPalette(const QString &name)
{
    setSetting("wheel_palette", name);
    page = 1;
    nextPage();
}

// ------------------------------------------------------------ slots

void WheelPanel::reloadSlots()
{
    const QString s = setting("wheel_slots", "");
    const int count = settingInt("wheel_count", 10);
    const QStringList names = s.isEmpty() ? defaultNames(count) : s.split('|');
    slotNames = padTo(names, count);
    int ringCount = 0;
    for (const auto &r : m_rings) ringCount += r.second;
    if (!m_rings.isEmpty() && ringCount != count) geometryUpdate();
    update();
}

QStringList WheelPanel::defaultNames(int count) const
{
    QString tag = setting("wheel_tag", "");
    if (tag.isEmpty()) {
        const auto tags = presetTags();
        for (const auto &t : tags) {
            if (t.first.toLower().contains("favorite")) {
                tag = t.first;
                break;
            }
        }
        if (tag.isEmpty() && !tags.isEmpty()) tag = tags.first().first;
    }
    return presetNamesForTag(tag).mid(0, count);
}

void WheelPanel::saveSlots()
{
    setSetting("wheel_slots", slotNames.join('|'));
    update();
}

void WheelPanel::setSlot(int i, const QString &name)
{
    if (i >= 0 && i < slotNames.size()) {
        slotNames[i] = name;
        saveSlots();
        remember();
    }
}

QJsonObject WheelPanel::savedSets() const
{
    return QJsonDocument::fromJson(setting("wheel_sets", "{}").toUtf8()).object();
}

static QStringList toStrings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray()) out << x.toString();
    return out;
}

void WheelPanel::remember()
{
    // Keep the slots you arranged yourself under the set that is showing.
    QJsonObject sets_ = savedSets();
    sets_[setting("wheel_set", "")] = QJsonArray::fromStringList(slotNames);
    setSetting("wheel_sets", QString::fromUtf8(QJsonDocument(sets_).toJson(QJsonDocument::Compact)));
}

QStringList WheelPanel::ownSlots() const
{
    // 'My wheel' as you arranged it, also while a brush set is showing
    if (!setting("wheel_set", "").isEmpty()) {
        const QJsonObject s = savedSets();
        if (s.contains("")) return toStrings(s.value(""));
    }
    return slotNames;
}

QStringList WheelPanel::namesFor(const QString &tag) const
{
    if (c->library && !tag.isEmpty()) return c->library->namesForWheel(tag);
    return tag.isEmpty() ? defaultNames(slotNames.size()) : presetNamesForTag(tag);
}

void WheelPanel::chooseSet(const QString &tag, const QStringList *names)
{
    if (setting("wheel_set", "").isEmpty() && !savedSets().contains("")) remember();   // your own wheel, to come back to
    const QJsonObject s = savedSets();
    QStringList list;
    if (s.contains(tag)) {
        list = toStrings(s.value(tag));
    } else if (names) {
        list = *names;
    } else {
        list = namesFor(tag);
    }
    setSetting("wheel_set", tag);
    slotNames = padTo(list, slotNames.size());
    saveSlots();
}

void WheelPanel::renameSet(const QString &oldName, const QString &newName)
{
    // One of your brush groups got another name: the wheel keeps showing it.
    QJsonObject s = savedSets();
    if (s.contains(oldName)) {
        s[newName] = s.take(oldName);
        setSetting("wheel_sets", QString::fromUtf8(QJsonDocument(s).toJson(QJsonDocument::Compact)));
    }
    if (setting("wheel_set", "") == oldName) setSetting("wheel_set", newName);
    update();
}

void WheelPanel::resetSet()
{
    const QString tag = setting("wheel_set", "");
    QJsonObject s = savedSets();
    s.remove(tag);
    setSetting("wheel_sets", QString::fromUtf8(QJsonDocument(s).toJson(QJsonDocument::Compact)));
    slotNames = padTo(namesFor(tag), slotNames.size());
    saveSlots();
}

void WheelPanel::hideEvent(QHideEvent *e)
{
    sets->hide();
    QWidget::hideEvent(e);
}

void WheelPanel::setCount(int n)
{
    setSetting("wheel_count", QString::number(n));
    const QString key = setting("wheel_set", "");
    QStringList rest;
    for (const QString &s : m_spare.value(key)) {
        if (s.isEmpty() || !slotNames.contains(s)) rest << s;
    }
    const QStringList every = slotNames + rest;
    m_spare[key] = every.mid(n);
    slotNames = padTo(every, n);
    saveSlots();
    geometryUpdate();
    c->placeWheel();
}

QList<QPointF> WheelPanel::slotCenters() const
{
    QList<QPointF> out;
    for (int ring = 0; ring < m_rings.size(); ++ring) {
        const int rs = m_rings[ring].first;
        const int n = m_rings[ring].second;
        const qreal half = ring ? M_PI / n : 0.0;
        for (int i = 0; i < n; ++i) {
            const qreal a = -M_PI / 2 + half + 2 * M_PI * i / n;
            out << QPointF(cx + rs * qCos(a), cy + rs * qSin(a));
        }
    }
    return out.mid(0, slotNames.size());
}

int WheelPanel::slotAt(const QPointF &pos, qreal slack) const
{
    const QList<QPointF> cs = slotCenters();
    for (int i = 0; i < cs.size(); ++i) {
        if (std::hypot(pos.x() - cs[i].x(), pos.y() - cs[i].y()) <= m_slotR + slack) return i;
    }
    return -1;
}

void WheelPanel::activate(int i)
{
    const QString name = (i >= 0 && i < slotNames.size()) ? slotNames[i] : QString();
    if (name.isEmpty()) {
        Q_EMIT libraryRequested(i);
        return;
    }
    KisPaintOpPresetSP p = preset(name);
    if (c->view() && p) {
        c->usePreset(p);
        m_current = name;
        update();
    } else if (!p) {
        c->flash(QString("Brush '%1' is not installed").arg(name));
    }
}

void WheelPanel::slotLongPress()
{
    const int i = m_slotDown;
    m_slotDown = -1;
    m_mode.clear();
    if (i < 0) return;
    const QString name = slotNames[i];
    QMenu *m = touchMenu(new QMenu(this));
    m->setAttribute(Qt::WA_DeleteOnClose);
    if (!name.isEmpty()) {
        m->addAction(QString::fromUtf8("Edit brush…"), this, [this, i] {
            activate(i);
            c->openBrushEditor();
        });
        m->addAction(QString::fromUtf8("Replace…"), this, [this, i] { Q_EMIT libraryRequested(i); });
        m->addAction("Remove from the wheel", this, [this, i] { setSlot(i, QString()); });
    } else {
        m->addAction(QString::fromUtf8("Choose a brush…"), this, [this, i] { Q_EMIT libraryRequested(i); });
    }
    m->exec(mapToGlobal(slotCenters()[i].toPoint()));
}

// ------------------------------------------------------------ drag & drop from the library

void WheelPanel::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasFormat(MIME)) e->acceptProposedAction();
}

void WheelPanel::dragMoveEvent(QDragMoveEvent *e)
{
    if (e->mimeData()->hasFormat(MIME)) e->acceptProposedAction();
}

void WheelPanel::dropEvent(QDropEvent *e)
{
    const QString name = QString::fromUtf8(e->mimeData()->data(MIME));
    int i = slotAt(e->pos(), 18);
    if (i < 0) {
        const QList<QPointF> cs = slotCenters();
        qreal best = -1;
        for (int j = 0; j < cs.size(); ++j) {
            const qreal d = std::hypot(e->pos().x() - cs[j].x(), e->pos().y() - cs[j].y());
            if (best < 0 || d < best) {
                best = d;
                i = j;
            }
        }
    }
    if (i >= 0) setSlot(i, name);
    c->flash(QString("'%1' is on the wheel").arg(name));
    e->acceptProposedAction();
}

// ------------------------------------------------------------ pinch out = library

bool WheelPanel::event(QEvent *ev)
{
    if (ev->type() == QEvent::Gesture) {
        QGestureEvent *ge = static_cast<QGestureEvent *>(ev);
        if (QPinchGesture *g = static_cast<QPinchGesture *>(ge->gesture(Qt::PinchGesture))) {
            if (g->state() == Qt::GestureStarted) m_pinchDone = false;
            if (!m_pinchDone && g->totalScaleFactor() > 1.35) {
                m_pinchDone = true;
                Q_EMIT libraryRequested(-1);
            }
            ge->accept(g);
            return true;
        }
    }
    return QWidget::event(ev);
}

// ------------------------------------------------------------ mouse / pen / one finger

QRectF WheelPanel::tabRect() const
{
    return QRectF(cx - TAB_W / 2.0, 0, TAB_W, TAB_H + 4);
}

QString WheelPanel::zone(const QPoint &pos, int *slot) const
{
    if (tabRect().contains(QPointF(pos))) return "tab";
    const qreal d = std::hypot(pos.x() - cx, pos.y() - cy);
    if (m_rd + 1 <= d && d <= m_rd + m_arcOut + 6) return pos.x() > cx ? "size" : "opacity";
    if (d <= m_rd) {
        const int i = slotAt(pos);
        if (i >= 0) {
            *slot = i;
            return "slot";
        }
        return QString();
    }
    if (pos.y() > m_recentY - 4) return "recent";
    return QString();
}

void WheelPanel::mousePressEvent(QMouseEvent *e)
{
    int slot = -1;
    const QString z = zone(e->pos(), &slot);
    if (z != "tab") sets->hide();
    m_press = e->globalPos();
    m_pos0 = pos();
    m_moved = false;
    if (z == "slot") {
        m_mode = "slot";
        m_slotDown = slot;
        m_long.start(500);
    } else if (z == "opacity" && opOff) {
        m_mode.clear();
    } else if (z == "size" || z == "opacity") {
        m_mode = z;
        m_val0 = z == "size" ? m_sizeU : m_opacity;
    } else if (z == "tab") {
        m_mode = "tab";
    } else if (z == "recent") {
        m_mode.clear();
        recentClick(e->pos());
    } else {
        m_mode.clear();
        e->ignore();
    }
}

void WheelPanel::mouseMoveEvent(QMouseEvent *e)
{
    if (m_mode.isEmpty()) return;
    const QPoint d = e->globalPos() - m_press;
    if (qAbs(d.x()) + qAbs(d.y()) > (m_mode == "tab" ? 18 : 8)) {     // a pen jitters while tapping
        m_moved = true;
        m_long.stop();
    }
    if (m_mode == "tab" && m_moved) {
        keepInside(this, m_pos0 + d);
    } else if (m_mode == "size" || m_mode == "opacity") {
        const qreal val = qBound(0.0, m_val0 - d.y() / 220.0, 1.0);
        KisCanvasResourceProvider *rp = c->view() ? c->rp() : nullptr;
        if (m_mode == "size") {
            m_sizeU = val;
            const qreal px = unitToSize(val);
            if (rp) rp->setSize(px);
            c->sizePreview(px);
        } else {
            m_opacity = val;
            if (rp) rp->setOpacity(qRound(val * 100) / 100.0);
        }
        update();
    }
}

void WheelPanel::mouseReleaseEvent(QMouseEvent *)
{
    const QString mode = m_mode;
    m_mode.clear();
    m_long.stop();
    if (mode == "tab") {
        if (m_moved) {
            Q_EMIT moved();
        } else if (m_lastTabTap.isValid() && m_lastTabTap.elapsed() < 350) {
            m_lastTabTap.invalidate();
            Q_EMIT collapse();
        } else {
            m_lastTabTap.start();
        }
    } else if (mode == "slot" && !m_moved && m_slotDown >= 0) {
        activate(m_slotDown);
    } else if (mode == "size") {
        c->sizePreview(-1);
    }
    m_slotDown = -1;
}

void WheelPanel::mouseDoubleClickEvent(QMouseEvent *e)
{
    // Qt turns the second tap into a double click: count it as a tap.
    int slot = -1;
    if (zone(e->pos(), &slot) == "tab") {
        m_lastTabTap.invalidate();
        Q_EMIT collapse();
    } else {
        mousePressEvent(e);
    }
}

void WheelPanel::tagMenu()
{
    QMenu *m = touchMenu(new QMenu(this));
    m->setAttribute(Qt::WA_DeleteOnClose);
    m->addAction(icon("clear"), "Clear the layer", this, [this] { c->clearLayer(); });
    m->addAction(icon("palettes"), "Next colour page", this, [this] { nextPage(); });
    QMenu *pals = touchMenu(m->addMenu("Palette"));
    for (const QString &n : paletteNames()) pals->addAction(n, this, [this, n] { setPalette(n); });
    m->addSeparator();
    m->addAction("Reset this brush set", this, [this] { resetSet(); });
    QMenu *cnt = touchMenu(m->addMenu("Number of slots"));
    for (int n : {6, 8, 10, 12, 14, 16, 20}) {
        QAction *a = cnt->addAction(QString::number(n), this, [this, n] { setCount(n); });
        a->setCheckable(true);
        a->setChecked(n == slotNames.size());
    }
    m->addAction("Empty the wheel", this, [this] {
        slotNames = padTo(QStringList(), slotNames.size());
        saveSlots();
        remember();
    });
    m->exec(m_moreBtn->mapToGlobal(QPoint(0, m_moreBtn->height())));
}

// ------------------------------------------------------------ recent colours

QList<QRectF> WheelPanel::recentRects() const
{
    const int n = 8;
    const int w = m_small ? 0 : int(30 * sizes().wheel);
    const qreal x0 = cx - (n * w + (n - 1) * 6) / 2.0;
    QList<QRectF> out;
    for (int i = 0; i < n; ++i) out << QRectF(x0 + i * (w + 6), m_recentY, w, w);
    return out;
}

void WheelPanel::recentClick(const QPoint &pos)
{
    const QList<QRectF> rs = recentRects();
    for (int i = 0; i < rs.size() && i < recent.size(); ++i) {
        if (rs[i].adjusted(-3, -3, 3, 3).contains(QPointF(pos))) {
            setFg(c->vm(), recent[i]);
            return;
        }
    }
}

void WheelPanel::pushRecent(const QColor &col)
{
    if (!recent.isEmpty() && recent.first() == col) return;
    recent.removeAll(col);
    recent.prepend(col);
    recent = recent.mid(0, 30);
    if (page == 3) fillPage();
    update();
}

// ------------------------------------------------------------ paint

void WheelPanel::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF ctr(cx, cy);
    // tag tab
    const QRectF tab = tabRect();
    p.setPen(pen(t.edge, 1));
    p.setBrush(t.bar);
    p.drawRoundedRect(tab.adjusted(0.5, 0.5, -0.5, 10), 6, 6);
    icon("mywheel").paint(&p, int(tab.center().x() - 10), int(tab.center().y() - 13), 20, 20);
    // disc
    p.setPen(pen(t.edge, 1.2));
    p.setBrush(t.panel);
    p.drawEllipse(ctr, m_rd, m_rd);
    p.setPen(Qt::NoPen);
    p.setBrush(t.chip);
    for (const auto &r : m_rings) {
        QPainterPath ring;
        ring.addEllipse(ctr, r.first + m_slotR + 4, r.first + m_slotR + 4);
        ring.addEllipse(ctr, r.first - m_slotR - 4, r.first - m_slotR - 4);
        p.drawPath(ring);
    }
    // arcs: right = size (blue), left = opacity (grey)
    const qreal ra = m_rd + (m_arcIn + m_arcOut) / 2.0;
    const QRectF rect(ctr.x() - ra, ctr.y() - ra, 2 * ra, 2 * ra);
    p.setBrush(Qt::NoBrush);
    p.setPen(pen(t.track, 11));
    p.drawArc(rect, -55 * 16, 110 * 16);
    p.drawArc(rect, 125 * 16, 110 * 16);
    p.setPen(pen(t.fill, 11));
    p.drawArc(rect, -55 * 16, int(110 * 16 * m_sizeU));
    p.setPen(pen(t.dim, 11));
    if (!opOff) p.drawArc(rect, 235 * 16, -int(110 * 16 * m_opacity));
    Tm::setText(p, -0.5);
    const qreal ex = ra * 0.57, ey = ra * 0.82 + 8;
    const int h = p.fontMetrics().height() + 4;
    const struct { QString text; qreal x; bool right; } labels[] = {
        {"Size " + fmtSize(unitToSize(m_sizeU)), ctr.x() + ex - 20, false},
        {opOff ? QString("No opacity") : QString("%1% Opacity").arg(qRound(m_opacity * 100)), ctr.x() - ex + 20, true},
    };
    for (const auto &l : labels) {
        const int tw = p.fontMetrics().horizontalAdvance(l.text) + 14;
        QRectF box(l.right ? l.x - tw : l.x, ctr.y() + ey, tw, h);
        box.moveLeft(qMax(1.0, qMin(box.left(), width() - tw - 1.0)));
        p.setPen(Qt::NoPen);
        p.setBrush(t.bar);
        p.drawRoundedRect(box, h / 2.0, h / 2.0);
        p.setPen(t.text);
        p.drawText(box, Qt::AlignCenter, l.text);
    }
    // slots
    const QList<QPointF> cs = slotCenters();
    for (int i = 0; i < cs.size() && i < slotNames.size(); ++i) {
        const QString &name = slotNames[i];
        const QPointF pt = cs[i];
        const QRectF r(pt.x() - m_slotR, pt.y() - m_slotR, 2 * m_slotR, 2 * m_slotR);
        if (!name.isEmpty()) {
            const QPixmap pm = presetPixmap(name, 2 * m_slotR);
            QPainterPath clip;
            clip.addEllipse(r);
            p.save();
            p.setClipPath(clip);
            if (!pm.isNull()) {
                p.drawPixmap(r.toRect(), pm);
            } else {
                p.fillRect(r, t.track);
            }
            p.restore();
        } else {
            p.setPen(pen(t.dim, 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(r.adjusted(4, 4, -4, -4));
            p.drawText(r, Qt::AlignCenter, "+");
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(!name.isEmpty() && name == m_current ? pen(t.fill, 3) : pen(t.edge, 1));
        p.drawEllipse(r);
    }
    // recent colours
    if (!m_small) {
        const QList<QRectF> rs = recentRects();
        for (int i = 0; i < rs.size(); ++i) {
            p.setPen(pen(t.edge, 1));
            p.setBrush(i < recent.size() ? QBrush(recent[i]) : QBrush(t.chip));
            p.drawEllipse(rs[i]);
        }
    }
}

void WheelPanel::sync(qreal sizePx, qreal opacity, const QColor &color, const QString &presetName)
{
    const qreal u = sizeToUnit(sizePx);
    bool changed = false;
    if (m_mode != "size" && m_mode != "opacity") {
        if (qAbs(u - m_sizeU) > 1e-3 || qAbs(opacity - m_opacity) > 1e-3) {
            m_sizeU = u;
            m_opacity = opacity;
            changed = true;
        }
    }
    if (presetName != m_current) {
        m_current = presetName;
        changed = true;
    }
    m_wheel->setColor(color);
    m_sliders->setColor(color);
    if (page == 2 && m_paletteGrid->colors().isEmpty()) fillPage();
    const bool m = checked("mirror_canvas");
    if (m_mirrorBtn->isChecked() != m) m_mirrorBtn->setChecked(m);
    if (changed) update();
}

// ------------------------------------------------------------------ Puck

Puck::Puck(Controller *ctrl, QWidget *parent)
    : QWidget(parent)
    , c(ctrl)
{
    setObjectName("tmPuck");
    m_r = int(46 * sizes().wheel);
    setFixedSize(2 * m_r + 4, 2 * m_r + 4);
    setToolTip("Tap: eyedropper. Double tap: open the wheel. Drag the middle: move. "
               "Drag the right / left edge: size / opacity");
}

void Puck::sync(qreal sizePx, qreal opacity, const QColor &color)
{
    const qreal u = sizeToUnit(sizePx);
    if (m_mode.isEmpty() && (color != m_color || qAbs(u - m_sizeU) > 1e-3 || qAbs(opacity - m_opacity) > 1e-3)) {
        m_color = color;
        m_sizeU = u;
        m_opacity = opacity;
        update();
    }
}

void Puck::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF ctr(width() / 2.0, height() / 2.0);
    const int R = m_r;
    p.setPen(pen(t.edge, 1.2));
    p.setBrush(t.bar);
    p.drawEllipse(ctr, R, R);
    const QRectF rect(ctr.x() - R + 8, ctr.y() - R + 8, 2 * R - 16, 2 * R - 16);
    p.setBrush(Qt::NoBrush);
    p.setPen(pen(t.track, 7));
    p.drawArc(rect, -70 * 16, 140 * 16);
    p.drawArc(rect, 110 * 16, 140 * 16);
    p.setPen(pen(t.fill, 7));
    p.drawArc(rect, -70 * 16, int(140 * 16 * m_sizeU));
    p.setPen(pen(t.dim, 7));
    if (!opOff) p.drawArc(rect, 250 * 16, -int(140 * 16 * m_opacity));
    p.setPen(pen(t.edge, 2));
    p.setBrush(m_color);
    p.drawEllipse(ctr, R - 22, R - 22);
}

QString Puck::zone(const QPoint &pos) const
{
    const QPointF ctr(width() / 2.0, height() / 2.0);
    const qreal d = std::hypot(pos.x() - ctr.x(), pos.y() - ctr.y());
    if (d <= m_r - 18) return "move";
    return pos.x() > ctr.x() ? "size" : "opacity";
}

void Puck::mousePressEvent(QMouseEvent *e)
{
    m_mode = zone(e->pos());
    if (m_mode == "opacity" && opOff) m_mode.clear();
    m_press = e->globalPos();
    m_startPos = pos();
    m_startVal = m_mode == "size" ? m_sizeU : m_opacity;
    m_timer.start();
    m_moved = false;
}

void Puck::mouseMoveEvent(QMouseEvent *e)
{
    if (m_mode.isEmpty()) return;
    const QPoint d = e->globalPos() - m_press;
    if (qAbs(d.x()) + qAbs(d.y()) > 6) m_moved = true;
    if (m_mode == "move") {
        keepInside(this, m_startPos + d);
    } else {
        const qreal val = qBound(0.0, m_startVal - d.y() / 160.0, 1.0);
        KisCanvasResourceProvider *rp = c->view() ? c->rp() : nullptr;
        if (m_mode == "size") {
            m_sizeU = val;
            const qreal px = unitToSize(val);
            if (rp) rp->setSize(px);
            c->sizePreview(px);
        } else {
            m_opacity = val;
            if (rp) rp->setOpacity(qRound(val * 100) / 100.0);
        }
        update();
    }
}

void Puck::mouseDoubleClickEvent(QMouseEvent *e)
{
    // Qt turns the second tap into a double click
    mousePressEvent(e);
    m_double = true;
}

void Puck::mouseReleaseEvent(QMouseEvent *)
{
    const QString mode = m_mode;
    m_mode.clear();
    const bool dbl = m_double;
    m_double = false;
    if (mode == "move") {
        if (!m_moved && m_timer.elapsed() < 600) {
            const bool quick = m_lastTap.isValid() && m_lastTap.elapsed() < 400;
            if (dbl || quick) {
                // double tap: open the wheel (and forget the eyedropper the first tap started)
                m_lastTap.invalidate();
                if (!c->sampling.isEmpty()) c->stopSampling();
                Q_EMIT expand();
            } else {
                m_lastTap.start();
                c->startSampling(true);
            }
        } else if (m_moved) {
            Q_EMIT moved();
        }
    } else if (mode == "size") {
        c->sizePreview(-1);
    }
}

}
