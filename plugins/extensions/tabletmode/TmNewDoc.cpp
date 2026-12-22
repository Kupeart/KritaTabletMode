/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmNewDoc.h"

#include <QApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QPainter>
#include <QScreen>
#include <QVBoxLayout>

#include <KisDocument.h>
#include <KisMainWindow.h>
#include <KisPart.h>
#include <KoColor.h>
#include <KoColorSpaceRegistry.h>
#include <kis_config.h>
#include <kis_group_layer.h>
#include <kis_image.h>
#include <kis_image_animation_interface.h>
#include <kis_paint_layer.h>
#include <kis_time_span.h>

#include "TmController.h"
#include "TmGallery.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmSettings.h"

namespace Tm {

const QList<CanvasPreset> &canvasPresets()
{
    static const QList<CanvasPreset> p = {
        {"Screen", 0, 0, 132, 0, 0},           {"A4", 2480, 3508, 300, 0, 0},
        {"A5", 1748, 2480, 300, 0, 0},         {"Square", 2048, 2048, 300, 0, 0},
        {"HD", 1920, 1080, 72, 0, 0},          {"4K", 3840, 2160, 72, 0, 0},
        {"Post 4:5", 1080, 1350, 72, 0, 0},    {"Animation HD", 1920, 1080, 72, 24, 48},
        {"Animation small", 1280, 720, 72, 12, 24},
    };
    return p;
}

QSize screenPixels()
{
    QScreen *s = QApplication::primaryScreen();
    if (!s) return QSize(1920, 1080);
    const QRect g = s->geometry();
    const qreal r = s->devicePixelRatio();
    return QSize(int(g.width() * r), int(g.height() * r));
}

CanvasTile::CanvasTile(const QString &name, int w, int h, const QString &sub, QWidget *parent)
    : QToolButton(parent)
    , m_name(name)
    , m_sub(sub)
    , m_w(w)
    , m_h(h)
{
    setObjectName("tmCanvasTile_" + QString(name).replace(' ', '_'));
    const int s = int(150 * sizes().scale);
    setFixedSize(s, int(s * 1.05));
    setFocusPolicy(Qt::NoFocus);
    setToolTip(m_name + "  " + m_sub);
}

void CanvasTile::paintEvent(QPaintEvent *)
{
    const Theme &T = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(2, 2, -2, -2);
    p.setPen(isDown() ? pen(T.fill, 2) : pen(T.edge, 1));
    p.setBrush(isDown() ? T.hi : T.chip);
    p.drawRoundedRect(r, 10, 10);
    const QRectF box(r.left() + 16, r.top() + 12, r.width() - 32, r.height() * 0.52);
    if (m_w && m_h) {
        const qreal k = qMin(box.width() / m_w, box.height() / m_h);
        const qreal pw = m_w * k, ph = m_h * k;
        p.setPen(pen(T.edge, 1));
        p.setBrush(Qt::white);
        p.drawRect(QRectF(box.center().x() - pw / 2, box.center().y() - ph / 2, pw, ph));
    } else {
        p.setPen(pen(T.text, 2));
        QFont f = p.font();
        f.setPointSizeF(textPt(10));
        p.setFont(f);
        p.drawText(box, Qt::AlignCenter, "+");
    }
    QFont f = p.font();
    f.setPointSizeF(textPt(0.5));
    f.setBold(true);
    p.setFont(f);
    p.setPen(T.text);
    p.drawText(QRectF(r.left(), box.bottom() + 6, r.width(), 22), Qt::AlignCenter, m_name);
    f.setBold(false);
    f.setPointSizeF(textPt(-1));
    p.setFont(f);
    p.setPen(T.dim);
    p.drawText(QRectF(r.left(), box.bottom() + 28, r.width(), 20), Qt::AlignCenter, m_sub);
}

NewDocPanel::NewDocPanel(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmNewDoc");
    const int BTN = sizes().btn;
    landscape = settingBool("new_turned", false);
    transparent = settingBool("new_transparent", false);
    customW = settingInt("new_w", 2000);
    customH = settingInt("new_h", 2000);
    customDpi = settingInt("new_dpi", 300);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(16, 10, 16, 16);
    lay->setSpacing(10);
    auto *head = new QHBoxLayout;
    QLabel *t = new QLabel("New canvas");
    t->setStyleSheet(QString("font-size: %1pt; font-weight: 600;").arg(int(textPt(4))));
    head->addWidget(t);
    head->addStretch(1);
    orient = new TextButton("", "Turn every page on its side", nullptr, BTN);
    orient->setObjectName("tmNewTurn");
    orient->setIcon(icon("rot90"));
    orient->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(orient, &QToolButton::clicked, this, [this] {
        landscape = !landscape;
        setSettingBool("new_turned", landscape);
        build();
    });
    head->addWidget(orient);
    bg = new TextButton("", "White or transparent background", nullptr, BTN);
    bg->setObjectName("tmNewBackground");
    connect(bg, &QToolButton::clicked, this, [this] {
        transparent = !transparent;
        setSettingBool("new_transparent", transparent);
        build();
    });
    head->addWidget(bg);
    auto *x = new IconButton(icon("x"), "Close");
    x->setObjectName("tmNewClose");
    connect(x, &QToolButton::clicked, this, &QWidget::hide);
    head->addWidget(x);
    lay->addLayout(head);
    m_grid = new QGridLayout;
    m_grid->setSpacing(int(12 * sizes().scale));
    lay->addLayout(m_grid);
    // the custom row
    customBox = new QWidget;
    auto *cl = new QHBoxLayout(customBox);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->setSpacing(6);
    cw = new TextButton("", "Width in pixels", nullptr, BTN);
    ch = new TextButton("", "Height in pixels", nullptr, BTN);
    cd = new TextButton("", "Resolution (DPI)", nullptr, BTN);
    ca = new TextButton("", "A still picture, or an animation", nullptr, BTN);
    cw->setObjectName("tmNewW");
    ch->setObjectName("tmNewH");
    cd->setObjectName("tmNewDpi");
    ca->setObjectName("tmNewAnim");
    connect(cw, &QToolButton::clicked, this, [this] { type("w", "Width (px)", 1, 30000); });
    connect(ch, &QToolButton::clicked, this, [this] { type("h", "Height (px)", 1, 30000); });
    connect(cd, &QToolButton::clicked, this, [this] { type("dpi", "Resolution (DPI)", 1, 2400); });
    for (TextButton *b : {cw, ch, cd}) cl->addWidget(b);
    const QList<QPair<QString, QString>> units{{"px", "pixels"}, {"cm", "centimetres"}, {"in", "inches"}};
    for (const auto &u : units) {
        const QString key = u.first;
        auto *ub = new TextButton(key, "Type the size in " + u.second, nullptr, BTN);
        ub->setCheckable(true);
        connect(ub, &QToolButton::clicked, this, [this, key] { setUnit(key); });
        cl->addWidget(ub);
        m_units.insert(key, ub);
    }
    connect(ca, &QToolButton::clicked, this, [this] {
        customFps = customFps ? 0 : 24;
        customLabels();
    });
    cl->addWidget(ca);
    cl->addStretch(1);
    auto *make = new TextButton("Create", "Make the custom canvas", nullptr, BTN);
    make->setObjectName("tmNewCreate");
    make->setIcon(icon("apply"));
    make->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(make, &QToolButton::clicked, this,
            [this] { create(customW, customH, customDpi, customFps, customFrames); });
    cl->addWidget(make);
    lay->addWidget(customBox);
    customBox->hide();
    hide();
}

// ------------------------------------------------------------ tiles
QSize NewDocPanel::sizesFor(int w, int h) const
{
    if (!w) {
        const QSize s = screenPixels();
        w = s.width();
        h = s.height();
    }
    if (landscape && w != h) std::swap(w, h);          // "Turned": every page on its side
    return QSize(w, h);
}

void NewDocPanel::build()
{
    while (m_grid->count()) {
        QLayoutItem *it = m_grid->takeAt(0);
        if (it->widget()) {
            it->widget()->hide();
            it->widget()->deleteLater();
        }
        delete it;
    }
    const int cols = 5;
    const QList<CanvasPreset> &ps = canvasPresets();
    for (int i = 0; i < ps.size(); ++i) {
        const CanvasPreset &pr = ps[i];
        const QSize s = sizesFor(pr.w, pr.h);
        QString sub = QString::fromUtf8("%1 × %2").arg(s.width()).arg(s.height());
        if (pr.fps) sub += QString::fromUtf8("  ·  %1 fps").arg(pr.fps);
        auto *t = new CanvasTile(pr.name, s.width(), s.height(), sub);
        const int dpi = pr.dpi, fps = pr.fps, frames = pr.frames;
        connect(t, &QToolButton::clicked, this, [this, s, dpi, fps, frames] {
            create(s.width(), s.height(), dpi, fps, frames);
        });
        m_grid->addWidget(t, i / cols, i % cols);
    }
    const int n = ps.size();
    auto *custom = new CanvasTile("Custom", 0, 0, "your own size");
    connect(custom, &QToolButton::clicked, this, &NewDocPanel::showCustom);
    m_grid->addWidget(custom, n / cols, n % cols);
    orient->setText(landscape ? QStringLiteral("Turned") : QStringLiteral("Turn"));
    orient->setCheckable(true);
    orient->setChecked(landscape);
    bg->setText(transparent ? "Transparent" : "White background");
    customLabels();
}

void NewDocPanel::showCustom()
{
    customBox->setVisible(!customBox->isVisible());
    adjustSize();
    center();
}

// ---- units: the canvas is always made in pixels; cm / inches are converted with the DPI
QString NewDocPanel::unit() const
{
    const QString u = setting("new_unit", "px");
    return u == "px" || u == "cm" || u == "in" ? u : QString("px");
}

void NewDocPanel::setUnit(const QString &u)
{
    setSetting("new_unit", u);
    customLabels();
}

qreal NewDocPanel::toUnit(int px, const QString &uIn) const
{
    const QString u = uIn.isEmpty() ? unit() : uIn;
    const qreal dpi = qMax(1, customDpi);
    if (u == "in") return px / dpi;
    if (u == "cm") return px / dpi * 2.54;
    return px;
}

int NewDocPanel::fromUnit(qreal v, const QString &uIn) const
{
    const QString u = uIn.isEmpty() ? unit() : uIn;
    const qreal dpi = qMax(1, customDpi);
    qreal px = v;
    if (u == "in") px = v * dpi;
    else if (u == "cm") px = v / 2.54 * dpi;
    return qBound(1, qRound(px), 30000);
}

QString NewDocPanel::fmt(int px) const
{
    const QString u = unit();
    if (u == "px") return QString::number(px);
    return QString("%1 %2").arg(toUnit(px, u), 0, 'f', 1).arg(u).replace(".0 ", " ");
}

void NewDocPanel::customLabels()
{
    for (auto it = m_units.constBegin(); it != m_units.constEnd(); ++it) it.value()->setChecked(it.key() == unit());
    cw->setText("W  " + fmt(customW));
    ch->setText("H  " + fmt(customH));
    cd->setText(QString("%1 DPI").arg(customDpi));
    ca->setText(customFps ? QString("Animation  %1 fps").arg(customFps) : QString("Still picture"));
}

void NewDocPanel::type(const QString &key, const QString &title, int lo, int hi)
{
    const QString u = unit();
    QPointer<NewDocPanel> self(this);
    if ((key == "w" || key == "h") && u != "px") {
        const QString name = key == "w" ? "Width" : "Height";
        const int cur = key == "w" ? customW : customH;
        c->numberPad(QString("%1 (%2)").arg(name, u), std::round(toUnit(cur, u) * 10) / 10, 0.1,
                     std::round(toUnit(30000, u) * 10) / 10, [self, key, u](qreal v) {
                         if (!self) return;
                         const int px = self->fromUnit(v, u);
                         if (key == "w") self->customW = px;
                         else self->customH = px;
                         setSetting("new_" + key, QString::number(px));
                         self->customLabels();
                     });
        return;
    }
    const int cur = key == "w" ? customW : key == "h" ? customH : customDpi;
    c->numberPad(title, cur, lo, hi, [self, key](qreal v) {
        if (!self) return;
        const int iv = int(v);
        if (key == "w") self->customW = iv;
        else if (key == "h") self->customH = iv;
        else self->customDpi = iv;
        setSetting("new_" + key, QString::number(iv));
        self->customLabels();
    });
}

// ------------------------------------------------------------ show
void NewDocPanel::center()
{
    QWidget *par = parentWidget();
    if (par) move((par->width() - width()) / 2, qMax(10, (par->height() - height()) / 2));
}

void NewDocPanel::open()
{
    build();
    customBox->hide();
    adjustSize();
    center();
    show();
    raise();
}

// ------------------------------------------------------------ make it
KisDocument *NewDocPanel::create(int w, int h, int dpi, int fps, int frames)
{
    KisMainWindow *win = qobject_cast<KisMainWindow *>(c->qwin);
    if (!win) return nullptr;
    c->stopPlayback();
    KisDocument *doc = KisPart::instance()->createDocument();
    doc->setObjectName("Untitled");
    KisPart::instance()->addDocument(doc, false);
    const KoColorSpace *cs = KoColorSpaceRegistry::instance()->rgb8();
    if (!doc->newImage("Untitled", w, h, cs, KoColor(Qt::white, cs), KisConfig::RASTER_LAYER, 1, QString(),
                       dpi / 72.0)) {
        KisPart::instance()->removeDocument(doc);
        c->flash("Could not make the canvas");
        return nullptr;
    }
    KisImageSP image = doc->image();
    KisNodeSP root = image->root();
    KisNodeSP bgNode = root->firstChild();
    if (transparent && bgNode) image->removeNode(bgNode);
    KisPaintLayerSP layer = new KisPaintLayer(image, "Paint Layer 1", OPACITY_OPAQUE_U8, cs);
    image->addNode(layer, root);
    if (fps) {
        image->animationInterface()->setFramerate(fps);
        image->animationInterface()->setDocumentRange(KisTimeSpan::fromTimeToTime(0, qMax(1, frames - 1)));
    }
    image->initialRefreshGraph();            // nodes added directly skip the projection: draw the whole image once
    image->waitForDone();                    // the new layer arrives a moment later and would count as a change
    doc->setModified(false);
    win->newView(doc);
    c->setActiveNode(layer);
    if (fps) {
        QApplication::processEvents();
        act("add_blank_frame");              // the layer is animated: the timeline shows
    }
    image->waitForDone();
    doc->setModified(false);                 // still an untouched picture: not one to save in the gallery
    hide();
    if (c->gallery) c->gallery->hide();      // made from the gallery: the new canvas must not stay behind it
    c->keepOne(doc);
    Q_EMIT created();
    c->flash(QString::fromUtf8("New canvas  %1 × %2").arg(w).arg(h));
    c->relayout();
    return doc;
}

}
