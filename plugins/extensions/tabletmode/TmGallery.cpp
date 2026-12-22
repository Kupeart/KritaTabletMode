/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmGallery.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

#include <KConfigGroup>
#include <KSharedConfig>
#include <KisDocument.h>
#include <KisMainWindow.h>
#include <KisPart.h>
#include <KisView.h>
#include <KoStore.h>

#include "TmController.h"
#include "TmIcons.h"
#include "TmSettings.h"

namespace Tm {

namespace {
const QStringList EXTS = {".kra", ".ora", ".png", ".jpg", ".jpeg", ".psd", ".tif", ".tiff", ".webp", ".bmp", ".gif"};
const int HOLD_MS = 380;

qint64 mtimeOf(const QString &p)
{
    const QFileInfo fi(p);
    return fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;
}

QString newId()
{
    return QUuid::createUuid().toString(QUuid::Id128).left(10);
}
}

QImage thumbImage(const QString &path, int size)
{
    const QString ext = "." + QFileInfo(path).suffix().toLower();
    QImage img;
    if (ext == ".kra" || ext == ".ora") {
        QScopedPointer<KoStore> store(KoStore::createStore(path, KoStore::Read));
        if (store && !store->bad()) {
            for (const QString &name : {QString("preview.png"), QString("Thumbnails/thumbnail.png"),
                                        QString("mergedimage.png")}) {
                if (store->hasFile(name) && store->open(name)) {
                    const QByteArray data = store->read(store->size());
                    store->close();
                    if (img.loadFromData(data)) break;
                }
            }
        }
    } else {
        QImageReader r(path);
        r.setAutoTransform(true);
        const QSize s = r.size();
        if (s.isValid()) r.setScaledSize(s.scaled(size, size, Qt::KeepAspectRatio));
        img = r.read();
    }
    if (!img.isNull() && qMax(img.width(), img.height()) > size)
        img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return img;
}

bool moveToTrash(const QString &path, QString *target)
{
    QString base;
#ifdef Q_OS_ANDROID
    // no desktop trash on Android: a ".trash" folder in the app's own data keeps it for a while
    base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
#else
    // Qt's own moveToTrash fails inside a Flatpak (the trash it picks is on another mount), so this follows the
    // freedesktop layout in the real home folder
    base = qEnvironmentVariable("HOST_XDG_DATA_HOME");
    if (base.isEmpty()) base = QDir::homePath() + "/.local/share";
#endif
    const QString files = base + "/Trash/files", info = base + "/Trash/info";
    QDir().mkpath(files);
    QDir().mkpath(info);
    const QFileInfo fi(path);
    const QString stem = fi.completeBaseName(), ext = fi.suffix().isEmpty() ? QString() : "." + fi.suffix();
    QString note, dest;
    for (int n = 1;; ++n) {
        const QString name = stem + (n == 1 ? QString() : QString(" %1").arg(n)) + ext;
        note = info + "/" + name + ".trashinfo";
        dest = files + "/" + name;
        if (QFile::exists(dest) || QFile::exists(note)) continue;
        QFile f(note);
        if (!f.open(QIODevice::NewOnly | QIODevice::WriteOnly)) continue;
        f.write(QString("[Trash Info]\nPath=%1\nDeletionDate=%2\n")
                    .arg(QString::fromUtf8(QUrl::toPercentEncoding(fi.absoluteFilePath(), "/")),
                         QDateTime::currentDateTime().toString("yyyy-MM-ddTHH:mm:ss"))
                    .toUtf8());
        f.close();
        break;
    }
    if (!QFile::rename(path, dest)) {
        // another file system: copy, then remove
        if (!QFile::copy(path, dest) || !QFile::remove(path)) {
            QFile::remove(dest);
            QFile::remove(note);
            return false;
        }
    }
    if (target) *target = dest;
    return true;
}

QStringList recentDocuments()
{
    KConfigGroup grp = KSharedConfig::openConfig()->group(QString("RecentFiles"));
    const QStringList keys = grp.keyList();
    QStringList out;
    for (int i = 0; i <= keys.filter("File").count(); ++i) {
        const QString p = grp.readEntry(QString("File%1").arg(i), QString());
        if (!p.isEmpty() && QFileInfo(p).isFile()) out << p;
    }
    return out;
}

// ====================================================================== the grid
GalleryGrid::GalleryGrid(Gallery *gallery, QScrollArea *area)
    : g(gallery)
    , m_area(area)
{
    setObjectName("tmGalleryGrid");
    const qreal S = sizes().scale;
    tileW = int(230 * S);
    tileH = int(tileW * 0.78);
    textH = int(42 * S);
    gap = int(18 * S);
    m_hold.setSingleShot(true);
    connect(&m_hold, &QTimer::timeout, this, &GalleryGrid::lift);
}

void GalleryGrid::setItems(const QList<GalleryItem> &it)
{
    items = it;
    relayout();
}

int GalleryGrid::cols() const
{
    return qMax(1, (m_area->viewport()->width() - gap) / (tileW + gap));
}

void GalleryGrid::relayout()
{
    const int n = cols();
    const int rows = (items.size() + n - 1) / n;
    setFixedSize(m_area->viewport()->width(),
                 qMax(m_area->viewport()->height() - 2, rows * (tileH + textH + gap) + gap));
    update();
}

QRectF GalleryGrid::rectOf(int i) const
{
    const int n = cols();
    const int left = (width() - (n * tileW + (n - 1) * gap)) / 2;
    const int r = i / n, cc = i % n;
    return QRectF(left + cc * (tileW + gap), gap + r * (tileH + textH + gap), tileW, tileH);
}

int GalleryGrid::indexAt(const QPoint &p) const
{
    for (int i = 0; i < items.size(); ++i)
        if (rectOf(i).adjusted(0, 0, 0, textH).contains(QPointF(p))) return i;
    return -1;
}

int GalleryGrid::slot(const QPoint &p) const
{
    // where a dragged tile would be put between the others: index 0..len (reading order)
    const int rh = tileH + textH + gap;
    const int row = qMax(0, int((p.y() - gap / 2) / rh));
    int n = 0;
    for (int j = 0; j < items.size(); ++j) {
        if (j == m_lifted) continue;
        const QRectF r = rectOf(j);
        const int rj = int((r.top() - gap / 2) / rh);
        if (rj < row || (rj == row && r.center().x() < p.x())) n = j + 1;
    }
    return n;
}

void GalleryGrid::aim(const QPoint &p)
{
    // over the middle of another tile = put them together; anywhere else = move between tiles
    m_target = m_insert = -1;
    const int t = indexAt(p);
    if (t >= 0 && t != m_lifted && g->stackOpen < 0) {
        const QRectF r = rectOf(t);
        if (std::abs(p.x() - r.center().x()) < r.width() * 0.3 && p.y() < r.bottom()) {
            m_target = t;
            return;
        }
    }
    m_insert = slot(p);
}

// ------------------------------------------------------------ paint
void GalleryGrid::drawThumb(QPainter &p, const QRectF &rect, const QString &path, qreal alpha)
{
    const Theme &T = theme();
    const QPixmap pm = path.isEmpty() ? QPixmap() : g->thumb(path);
    p.setOpacity(alpha);
    p.setPen(Qt::NoPen);
    p.setBrush(T.chip);
    p.drawRoundedRect(rect, 8, 8);
    if (!pm.isNull()) {
        const QSize s = pm.size().scaled(rect.size().toSize(), Qt::KeepAspectRatio);
        const QRectF r(rect.center().x() - s.width() / 2.0, rect.center().y() - s.height() / 2.0, s.width(), s.height());
        p.drawPixmap(r, pm, QRectF(pm.rect()));
        p.setPen(pen(T.edge, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(r);
    }
    p.setOpacity(1.0);
}

void GalleryGrid::paintEvent(QPaintEvent *e)
{
    const Theme &T = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QFont f = p.font();
    f.setPointSizeF(textPt(0));
    p.setFont(f);
    for (int i = 0; i < items.size(); ++i) {
        const QRectF rect = rectOf(i);
        if (!rect.intersects(QRectF(e->rect()).adjusted(0, -textH, 0, textH))) continue;
        const bool lifted = m_lifted == i;
        const GalleryItem &it = items[i];
        QString name, sub;
        if (it.stack) {
            const QStringList files = g->stackFiles(it.index);
            for (int k = qMin(3, files.size()) - 1; k >= 0; --k) {
                const int off = 8 * k;
                drawThumb(p, rect.adjusted(off, -off, off - 16, -off), files[k], lifted ? 0.35 : 1.0);
            }
            name = g->stacks[it.index].name;
            sub = QString("%1 pictures").arg(files.size());
        } else {
            drawThumb(p, rect, it.path, lifted ? 0.35 : 1.0);
            name = QFileInfo(it.path).completeBaseName();
            sub = QDateTime::fromMSecsSinceEpoch(mtimeOf(it.path)).toString("dd MMM yyyy");
        }
        if (g->isSelected(it)) {
            p.setPen(pen(T.fill, 4));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(rect.adjusted(-5, -5, 5, 5), 10, 10);
            p.setPen(Qt::NoPen);
            p.setBrush(T.fill);
            p.drawEllipse(QPointF(rect.right() - 18, rect.top() + 18), 14, 14);
            p.setPen(pen(QColor(255, 255, 255), 3));
            const QPointF tick[3] = {QPointF(rect.right() - 25, rect.top() + 18),
                                     QPointF(rect.right() - 19, rect.top() + 24),
                                     QPointF(rect.right() - 10, rect.top() + 11)};
            p.drawPolyline(tick, 3);
        }
        if (m_target == i) {
            p.setPen(pen(T.fill, 3));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(rect.adjusted(-4, -4, 4, 4), 10, 10);
        }
        p.setPen(T.text);
        const QRectF tr(rect.left(), rect.bottom() + 4, rect.width(), textH / 2.0);
        p.drawText(tr, Qt::AlignLeft | Qt::AlignVCenter,
                   p.fontMetrics().elidedText(name, Qt::ElideRight, int(rect.width())));
        p.setPen(T.dim);
        p.drawText(tr.translated(0, textH / 2.0 - 4), Qt::AlignLeft | Qt::AlignVCenter, sub);
    }
    if (m_lifted >= 0 && m_insert >= 0 && !items.isEmpty()) {
        const int j = m_insert;
        QRectF r;
        qreal x;
        if (j < items.size()) {
            r = rectOf(j);
            x = r.left() - gap / 2.0;
        } else {
            r = rectOf(items.size() - 1);
            x = r.right() + gap / 2.0;
        }
        p.setPen(pen(T.fill, 4));
        p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
    }
    if (m_lifted >= 0 && m_lifted < items.size() && m_liftPosSet) {
        const GalleryItem &it = items[m_lifted];
        QString path = it.path;
        if (it.stack) {
            const QStringList fs = g->stackFiles(it.index);
            path = fs.isEmpty() ? QString() : fs.first();
        }
        QRectF r(0, 0, tileW * 0.8, tileH * 0.8);
        r.moveCenter(QPointF(m_liftPos));
        if (!it.stack || !path.isEmpty()) drawThumb(p, r, path, 0.9);
    }
}

// ------------------------------------------------------------ input
void GalleryGrid::mousePressEvent(QMouseEvent *e)
{
    m_down = true;
    m_press = e->pos();
    m_gpress = e->globalPos();
    m_scroll0 = m_area->verticalScrollBar()->value();
    m_scrolling = false;
    m_idx = indexAt(e->pos());
    if (m_idx >= 0) m_hold.start(HOLD_MS);
}

void GalleryGrid::lift()
{
    if (!m_down || m_idx < 0) return;
    m_lifted = m_idx;
    m_liftPos = m_press;
    m_liftPosSet = true;
    m_liftStart = m_press;
    update();
}

void GalleryGrid::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    if (m_lifted >= 0) {
        m_liftPos = e->pos();
        m_liftPosSet = true;
        aim(e->pos());
        autoscroll(e);
        update();
        return;
    }
    const QPoint d = e->globalPos() - m_gpress;
    if (m_idx >= 0 && !m_scrolling && e->source() == Qt::MouseEventNotSynthesized && (e->buttons() & Qt::LeftButton) &&
        d.manhattanLength() > 8) {
        m_hold.stop();                    // a real mouse drags the tile at once (a finger or pen scrolls)
        lift();
        aim(e->pos());
        m_liftPos = e->pos();
        return;
    }
    if (m_scrolling || std::abs(d.y()) > 10 || std::abs(d.x()) > 10) {
        m_hold.stop();
        m_scrolling = true;
        m_area->verticalScrollBar()->setValue(m_scroll0 - d.y());
    }
}

void GalleryGrid::autoscroll(QMouseEvent *e)
{
    QWidget *vp = m_area->viewport();
    const int y = mapTo(vp, e->pos()).y();
    QScrollBar *bar = m_area->verticalScrollBar();
    if (y > vp->height() - 30) bar->setValue(bar->value() + 12);
    else if (y < 30) bar->setValue(bar->value() - 12);
}

void GalleryGrid::mouseReleaseEvent(QMouseEvent *e)
{
    m_hold.stop();
    if (!m_down) return;
    const int lifted = m_lifted, target = m_target, ins = m_insert;
    const bool moved = m_liftPosSet && lifted >= 0 && (m_liftPos - m_liftStart).manhattanLength() > 12;
    m_lifted = m_target = m_insert = -1;
    m_liftPosSet = false;
    m_down = false;
    update();
    if (lifted >= 0 && lifted < items.size()) {
        const GalleryItem item = items[lifted];
        const int vpY = mapTo(m_area->viewport(), e->pos()).y();
        if (!moved) Q_EMIT held(item, e->globalPos());
        else if (target >= 0) Q_EMIT dropped(item, items[target]);
        else if (vpY < 0 && g->stackOpen >= 0) Q_EMIT droppedOut(item);
        else if (ins >= 0) Q_EMIT this->moved(item, ins);
        return;
    }
    if (!m_scrolling && m_idx >= 0 && m_idx == indexAt(e->pos())) Q_EMIT opened(items[m_idx]);
}

// ====================================================================== the gallery
Gallery::Gallery(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmGallery");
    const int BTN = sizes().btn;
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(16, 10, 16, 10);
    lay->setSpacing(8);
    auto *head = new QHBoxLayout;
    back = new TextButton(QString::fromUtf8("‹  All pictures"),
                          "Back to all pictures (drop a picture here to take it out of the stack)", nullptr, BTN);
    back->setObjectName("tmGalleryBack");
    connect(back, &QToolButton::clicked, this, [this] { showStack(-1); });
    head->addWidget(back);
    title = new QLabel("Gallery");
    title->setStyleSheet(QString("font-size: %1pt; font-weight: 600;").arg(int(textPt(4))));
    head->addWidget(title);
    head->addStretch(1);
    folderBtn = new TextButton("Folder", "Choose the gallery folder", nullptr, BTN);
    folderBtn->setObjectName("tmGalleryFolder");
    folderBtn->setIcon(icon("folder"));
    folderBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(folderBtn, &QToolButton::clicked, this, &Gallery::chooseFolder);
    head->addWidget(folderBtn);
    newBtn = new TextButton("New", "New canvas", nullptr, BTN);
    newBtn->setObjectName("tmGalleryNew");
    newBtn->setIcon(icon("new_doc"));
    newBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(newBtn, &QToolButton::clicked, this, [this] { Q_EMIT newRequested(); });
    head->addWidget(newBtn);
    closeBtn = new IconButton(icon("x"), "Close the gallery");
    closeBtn->setObjectName("tmGalleryClose");
    connect(closeBtn, &QToolButton::clicked, this, &QWidget::hide);
    head->addWidget(closeBtn);
    lay->addLayout(head);
    bar = new QWidget;
    auto *bl = new QHBoxLayout(bar);
    bl->setContentsMargins(0, 0, 0, 0);
    selLabel = new QLabel("");
    selLabel->setStyleSheet("font-weight: 600;");
    bl->addWidget(selLabel);
    bl->addStretch(1);
    struct SB {
        const char *key, *text, *icon;
        std::function<void()> fn;
    };
    const QList<SB> sbs = {{"dup", "Duplicate", "dup", [this] { duplicateSel(); }},
                           {"rename", "Rename", "rename", [this] {
                                const int i = selStack();
                                if (i >= 0) rename(i);
                            }},
                           {"unstack", "Unstack", "ungroup", [this] {
                                const int i = selStack();
                                if (i >= 0) {
                                    sel.clear();
                                    unstack(i);
                                    syncBar();
                                }
                            }},
                           {"out", "Take out of the stack", "x", [this] { outSel(); }},
                           {"delete", "Delete", "delete", [this] { deleteSel(); }}};
    for (const SB &s : sbs) {
        auto *b = new TextButton(s.text, s.text, nullptr, BTN);
        b->setObjectName(QString("tmGallerySel_") + s.key);
        b->setIcon(icon(s.icon));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        const auto fn = s.fn;
        connect(b, &QToolButton::clicked, this, [fn] { fn(); });
        bl->addWidget(b);
        selBtns.insert(s.key, b);
    }
    auto *done = new TextButton("Done", "Clear the marks", nullptr, BTN);
    connect(done, &QToolButton::clicked, this, &Gallery::clearSelection);
    bl->addWidget(done);
    bar->hide();
    lay->addWidget(bar);
    area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setStyleSheet("QScrollArea { background: transparent; }");
    grid = new GalleryGrid(this, area);
    area->setWidget(grid);
    area->setWidgetResizable(false);
    lay->addWidget(area, 1);
    empty = new QLabel("No pictures yet. Tap New, or choose the folder where your pictures are.");
    empty->setAlignment(Qt::AlignCenter);
    empty->setProperty("dim", QStringLiteral("true"));
    lay->addWidget(empty);
    connect(grid, &GalleryGrid::opened, this, &Gallery::openItem);
    connect(grid, &GalleryGrid::dropped, this, &Gallery::dropped);
    connect(grid, &GalleryGrid::droppedOut, this, &Gallery::droppedOut);
    connect(grid, &GalleryGrid::moved, this, &Gallery::moved);
    connect(grid, &GalleryGrid::held, this, [this](const GalleryItem &it) { select(it); });
    connect(&m_loader, &QTimer::timeout, this, &Gallery::loadSome);
    stacks = readStacks();
    hide();
}

// ------------------------------------------------------------ data
QString Gallery::folder() const
{
    const QString f = setting("gallery_dir");
    if (!f.isEmpty() && QFileInfo(f).isDir()) return f;
    const QStringList rec = recentDocuments();
    if (!rec.isEmpty()) return QFileInfo(rec.first()).absolutePath();
    const QString pics = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    return QFileInfo(pics).isDir() ? pics : QDir::homePath();
}

QStringList Gallery::allFiles() const
{
    QStringList out;
    const QDir dir(folder());
    for (const QString &n : dir.entryList(QDir::Files)) {
        if (n.startsWith('.')) continue;
        const QString low = n.toLower();
        for (const QString &e : EXTS)
            if (low.endsWith(e)) {
                out << dir.absoluteFilePath(n);
                break;
            }
    }
    out += recentDocuments();
    QSet<QString> seen;
    QStringList res;
    for (const QString &p : out) {
        const QString a = QFileInfo(p).absoluteFilePath();
        if (!seen.contains(a) && QFileInfo(a).isFile() && !a.endsWith('~')) {
            seen.insert(a);
            res << a;
        }
    }
    std::sort(res.begin(), res.end(), [](const QString &a, const QString &b) { return mtimeOf(a) > mtimeOf(b); });
    return res;
}

QList<GalleryStack> Gallery::readStacks() const
{
    QList<GalleryStack> out;
    const QJsonDocument d = QJsonDocument::fromJson(setting("gallery_stacks", "[]").toUtf8());
    for (const QJsonValue &v : d.array()) {
        const QJsonObject o = v.toObject();
        if (!o.contains("files")) continue;
        GalleryStack s;
        s.name = o.value("name").toString("Stack");
        s.id = o.value("id").toString();
        if (s.id.isEmpty()) s.id = newId();
        for (const QJsonValue &f : o.value("files").toArray()) s.files << f.toString();
        out << s;
    }
    return out;
}

void Gallery::saveStacks()
{
    // a stack keeps two pictures or more; the open stack stays open if it is still there
    const QString cur = stackOpen >= 0 && stackOpen < stacks.size() ? stacks[stackOpen].id : QString();
    QList<GalleryStack> keep;
    for (const GalleryStack &s : stacks)
        if (s.files.size() >= 2) keep << s;
    stacks = keep;
    stackOpen = -1;
    for (int i = 0; i < stacks.size(); ++i)
        if (!cur.isEmpty() && stacks[i].id == cur) stackOpen = i;
    QJsonArray a;
    for (const GalleryStack &s : stacks)
        a.append(QJsonObject{{"name", s.name}, {"id", s.id}, {"files", QJsonArray::fromStringList(s.files)}});
    setSetting("gallery_stacks", QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)));
}

QStringList Gallery::stackFiles(int i) const
{
    QStringList out;
    if (i < 0 || i >= stacks.size()) return out;
    for (const QString &p : stacks[i].files)
        if (QFileInfo(p).isFile()) out << p;
    return out;
}

int Gallery::stackOf(const QString &path) const
{
    for (int i = 0; i < stacks.size(); ++i)
        if (stacks[i].files.contains(path)) return i;
    return -1;
}

QList<GalleryItem> Gallery::itemList() const
{
    QList<GalleryItem> res;
    if (stackOpen >= 0) {
        for (const QString &p : stackFiles(stackOpen)) res << GalleryItem{false, p, -1};
        return res;
    }
    QSet<QString> stacked;
    for (const GalleryStack &s : stacks)
        for (const QString &p : s.files) stacked.insert(p);
    QList<QPair<qint64, GalleryItem>> entries;
    for (const QString &p : allFiles())
        if (!stacked.contains(p)) entries << qMakePair(mtimeOf(p), GalleryItem{false, p, -1});
    for (int i = 0; i < stacks.size(); ++i) {
        const QStringList fs = stackFiles(i);
        if (fs.isEmpty()) continue;
        qint64 newest = 0;
        for (const QString &p : fs) newest = qMax(newest, mtimeOf(p));
        entries << qMakePair(newest, GalleryItem{true, QString(), i});
    }
    std::stable_sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    const QStringList ord = order();
    QList<GalleryItem> fresh, old;
    for (const auto &e : entries) (ord.contains(key(e.second)) ? old : fresh) << e.second;
    std::stable_sort(old.begin(), old.end(), [this, &ord](const GalleryItem &a, const GalleryItem &b) {
        return ord.indexOf(key(a)) < ord.indexOf(key(b));
    });
    return fresh + old;
}

QString Gallery::key(const GalleryItem &item) const
{
    if (item.stack) return "stack:" + (item.index >= 0 && item.index < stacks.size() ? stacks[item.index].id : QString());
    return item.path;
}

QStringList Gallery::order() const
{
    QStringList out;
    const QJsonDocument d = QJsonDocument::fromJson(setting("gallery_order", "[]").toUtf8());
    for (const QJsonValue &v : d.array())
        if (v.isString()) out << v.toString();
    return out;
}

void Gallery::moved(const GalleryItem &item, int place)
{
    // the tile was dropped between others: remember the new order
    QList<GalleryItem> cur = itemList();
    const int i = cur.indexOf(item);
    if (i < 0) return;
    cur.removeAt(i);
    if (place > i) place -= 1;
    cur.insert(qBound(0, place, cur.size()), item);
    if (stackOpen >= 0) {
        GalleryStack &s = stacks[stackOpen];
        QStringList ordered;
        for (const GalleryItem &e : cur) ordered << e.path;
        for (const QString &f : s.files)
            if (!ordered.contains(f)) ordered << f;
        s.files = ordered;
        saveStacks();
    } else {
        QJsonArray a;
        for (const GalleryItem &e : cur) a.append(key(e));
        setSetting("gallery_order", QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)));
    }
    refresh();
}

// ------------------------------------------------------------ thumbnails, a few at a time
QPixmap Gallery::thumb(const QString &path)
{
    const QString k = path + "|" + QString::number(mtimeOf(path));
    auto it = m_thumbs.constFind(k);
    if (it != m_thumbs.constEnd()) return it.value();
    if (m_noThumb.contains(k)) return QPixmap();
    if (!m_queue.contains(k)) {
        m_queue << k;
        if (!m_loader.isActive()) m_loader.start(15);
    }
    return QPixmap();
}

void Gallery::loadSome()
{
    for (int n = 0; n < 3; ++n) {
        if (m_queue.isEmpty()) {
            m_loader.stop();
            break;
        }
        const QString k = m_queue.takeFirst();
        const QString path = k.left(k.lastIndexOf('|'));
        const QImage img = thumbImage(path, int(grid->tileW * 1.4));
        if (img.isNull()) m_noThumb.insert(k);
        else m_thumbs.insert(k, QPixmap::fromImage(img));
    }
    grid->update();
}

// ------------------------------------------------------------ show
void Gallery::open()
{
    stacks = readStacks();
    sel.clear();
    syncBar();
    closeBtn->setVisible(c->doc() != nullptr);
    if (parentWidget()) setGeometry(parentWidget()->rect());
    show();
    raise();
    refresh();
}

void Gallery::refresh()
{
    back->setVisible(stackOpen >= 0);
    if (stackOpen >= 0 && stackOpen < stacks.size()) {
        title->setText(stacks[stackOpen].name);
    } else {
        stackOpen = -1;
        back->setVisible(false);
        title->setText("Gallery");
    }
    QString f = folder();
    while (f.endsWith('/') && f.size() > 1) f.chop(1);
    const QString base = QFileInfo(f).fileName();
    folderBtn->setText(base.isEmpty() ? QString("Folder") : base);
    const QList<GalleryItem> it = itemList();
    empty->setVisible(it.isEmpty());
    grid->setItems(it);
}

void Gallery::resizeEvent(QResizeEvent *e)
{
    Panel::resizeEvent(e);
    QTimer::singleShot(0, grid, &GalleryGrid::relayout);
}

void Gallery::showStack(int i)
{
    stackOpen = i;
    sel.clear();
    syncBar();
    area->verticalScrollBar()->setValue(0);
    refresh();
}

void Gallery::chooseFolder()
{
    const QString f = QFileDialog::getExistingDirectory(this, "Gallery folder", folder());
    if (!f.isEmpty()) {
        setSetting("gallery_dir", f);
        refresh();
    }
}

// ------------------------------------------------------------ marking pictures
QStringList Gallery::paths(const GalleryItem &item) const
{
    return item.stack ? stackFiles(item.index) : QStringList{item.path};
}

bool Gallery::isSelected(const GalleryItem &item) const
{
    const QStringList ps = paths(item);
    if (ps.isEmpty()) return false;
    for (const QString &p : ps)
        if (!sel.contains(p)) return false;
    return true;
}

void Gallery::select(const GalleryItem &item)
{
    // hold on a picture: mark it (or unmark). Marked pictures can be duplicated or deleted.
    const QStringList ps = paths(item);
    if (isSelected(item)) {
        for (const QString &p : ps) sel.removeAll(p);
    } else {
        for (const QString &p : ps)
            if (!sel.contains(p)) sel << p;
    }
    syncBar();
}

void Gallery::clearSelection()
{
    sel.clear();
    syncBar();
}

int Gallery::selStack() const
{
    // the stack that is marked as a whole (when exactly that is marked)
    const QSet<QString> s(sel.begin(), sel.end());
    for (int i = 0; i < stacks.size(); ++i) {
        const QStringList fs = stackFiles(i);
        if (!fs.isEmpty() && QSet<QString>(fs.begin(), fs.end()) == s) return i;
    }
    return -1;
}

void Gallery::syncBar()
{
    const int n = sel.size();
    bar->setVisible(n > 0);
    selLabel->setText(QString("%1 marked").arg(n));
    const bool oneStack = selStack() >= 0;
    selBtns["rename"]->setVisible(oneStack);
    selBtns["unstack"]->setVisible(oneStack);
    bool allStacked = n > 0;
    for (const QString &p : sel)
        if (stackOf(p) < 0) allStacked = false;
    selBtns["out"]->setVisible(n > 0 && !oneStack && allStacked);
    grid->update();
}

QString Gallery::uniqueCopy(const QString &path) const
{
    const QFileInfo fi(path);
    const QString base = fi.absolutePath() + "/" + fi.completeBaseName();
    const QString ext = fi.suffix().isEmpty() ? QString() : "." + fi.suffix();
    for (int n = 1;; ++n) {
        const QString cand = QString("%1 copy%2%3").arg(base, n == 1 ? QString() : QString(" %1").arg(n), ext);
        if (!QFile::exists(cand)) return cand;
    }
}

void Gallery::duplicateSel()
{
    QStringList made;
    for (const QString &p : sel) {
        const QString dst = uniqueCopy(p);
        if (QFile::copy(p, dst)) {
            made << dst;
            const int si = stackOf(p);
            if (si >= 0) stacks[si].files << dst;
        } else {
            c->flash("Could not copy " + QFileInfo(p).fileName());
        }
    }
    if (!made.isEmpty()) saveStacks();
    sel = made;
    refresh();
    syncBar();
    c->flash(made.isEmpty() ? QString("Nothing was copied") : QString("Duplicated %1").arg(made.size()));
}

void Gallery::deleteSel()
{
    const int n = sel.size();
    if (!n) return;
    if (QMessageBox::question(this, "Delete",
                              QString("Delete %1 picture%2? They go to the trash.").arg(n).arg(n > 1 ? "s" : ""),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    for (const QString &p : QStringList(sel)) {
        if (!moveToTrash(p)) {
            c->flash("Could not delete " + QFileInfo(p).fileName());
            continue;
        }
        c->closeDeleted(p);      // else the open picture is saved again and comes back
        removeFromStacks(p);
    }
    sel.clear();
    saveStacks();
    QJsonArray a;
    for (const QString &k : order())
        if (QFile::exists(k) || k.startsWith("stack:")) a.append(k);
    setSetting("gallery_order", QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)));
    refresh();
    syncBar();
}

void Gallery::outSel()
{
    for (const QString &p : sel) removeFromStacks(p);
    saveStacks();
    refresh();
    syncBar();
}

void Gallery::openItem(const GalleryItem &item)
{
    if (!sel.isEmpty()) {                       // something is marked: a tap marks more instead of opening
        select(item);
        return;
    }
    if (item.stack) {
        showStack(item.index);
        return;
    }
    openPath(item.path);
}

void Gallery::openPath(const QString &path)
{
    KisMainWindow *w = qobject_cast<KisMainWindow *>(c->qwin);
    if (!w) return;
    c->stopPlayback();
    const QString abs = QFileInfo(path).absoluteFilePath();
    for (QPointer<KisView> v : KisPart::instance()->views()) {
        if (!v || !v->document() || v->mainWindow() != w) continue;
        const QString p = v->document()->path();
        if (!p.isEmpty() && QFileInfo(p).absoluteFilePath() == abs) {
            v->setVisible(true);
            w->setActiveView(v);
            hide();
            c->keepOne(v->document());
            return;
        }
    }
    KisDocument *d = KisPart::instance()->createDocument();
    if (!d->openPath(path, KisDocument::DontAddToRecent)) {
        delete d;
        c->flash(QString("Could not open %1").arg(QFileInfo(path).fileName()));
        return;
    }
    KisPart::instance()->addDocument(d);
    w->newView(d);
    hide();
    c->keepOne(d);
    c->relayout();
}

void Gallery::dropped(const GalleryItem &item, const GalleryItem &target)
{
    const QStringList files = item.stack ? stackFiles(item.index) : QStringList{item.path};
    if (target.stack) {
        for (const QString &f : files) removeFromStacks(f);
        for (const QString &f : files)
            if (!stacks[target.index].files.contains(f)) stacks[target.index].files << f;
    } else {
        if (stackOpen >= 0) return;          // inside a stack: two pictures cannot stack again
        for (const QString &f : files) removeFromStacks(f);
        GalleryStack s;
        s.name = "Stack";
        s.id = newId();
        s.files = QStringList{target.path} + files;
        stacks << s;
    }
    if (item.stack) stacks[item.index].files.clear();
    saveStacks();
    refresh();
}

void Gallery::removeFromStacks(const QString &path)
{
    for (GalleryStack &s : stacks) s.files.removeAll(path);
}

void Gallery::droppedOut(const GalleryItem &item)
{
    if (stackOpen >= 0 && !item.stack) {
        removeFromStacks(item.path);
        saveStacks();
        refresh();
        c->flash("Taken out of the stack");
    }
}

void Gallery::rename(int i)
{
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, "Rename the stack", "Name", QLineEdit::Normal, stacks[i].name, &ok).trimmed();
    if (ok && !name.isEmpty()) {
        stacks[i].name = name;
        saveStacks();
        refresh();
    }
}

void Gallery::unstack(int i)
{
    stacks[i].files.clear();
    saveStacks();
    refresh();
}

}
