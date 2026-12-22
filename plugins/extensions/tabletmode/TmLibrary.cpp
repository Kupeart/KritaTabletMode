/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmLibrary.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCursor>
#include <QDrag>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QScroller>
#include <QScrollBar>
#include <QVBoxLayout>

#include <kis_canvas_resource_provider.h>

#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmPreviews.h"
#include "TmSettings.h"
#include "TmWheel.h"

namespace Tm {

const QString MY_WHEEL = QStringLiteral("My wheel");
const QString RECENT = QStringLiteral("Recent");
const QString UNTAGGED = QStringLiteral("Untagged");
const QString ALL_BRUSHES = QStringLiteral("All brushes");
const QString MYPAINT_SET = QStringLiteral("mypaint");
const QString OLD_SET = QStringLiteral("cat:?");

namespace {
const QString NEW_GROUP = QStringLiteral("new-group");
const int NAME_ROLE = Qt::UserRole;
const int COUNT_ROLE = Qt::UserRole + 1;
const int KEY_ROLE = Qt::UserRole + 2;
const int HEADING = 1;          // KEY_ROLE invalid = a heading

int setsW() { return int(178 * sizes().scale); }

int rowHeightFor(const QString &key)
{
    const qreal s = sizes().scale;
    if (key == "S") return int(62 * s);
    if (key == "L") return int(112 * s);
    return int(86 * s);
}

// Krita's own brush categories: the letter in front of the brush name
QString categoryName(QChar ch)
{
    static const char *names[] = {"Erasers", "Basic", "Pencils", "Inks", "Markers", "Bristles", "Dry brushes",
                                  "Chalk & charcoal", "Wet paint", "Watercolor", "Blenders", "Adjust",
                                  "Thick paint (RGBA)", "Pastels", "Oil", "Pixel", "Airbrush", "Rakes", "Splats",
                                  "Shapes", "Pixel art", "Distort & FX", "Normal map", "Filters",
                                  "Textures & screentones", "Stamps"};
    const int i = ch.toLatin1() - 'a';
    if (i >= 0 && i < 26) return QString::fromUtf8(names[i]);
    return QString(ch).toUpper();
}

QStringList everyPreset()
{
    QStringList every = presetNames();
    std::sort(every.begin(), every.end(), [](const QString &a, const QString &b) {
        return a.toLower() < b.toLower();
    });
    return every;
}

/// The keys of the top-level JSON object in the order they are written (QJsonObject sorts them).
QStringList orderedKeys(const QByteArray &text)
{
    QStringList keys;
    int depth = 0;
    for (int i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (ch == '"') {
            int j = i + 1;
            while (j < text.size() && text[j] != '"') j += text[j] == '\\' ? 2 : 1;
            if (depth == 1) {
                int k = j + 1;
                while (k < text.size() && QChar(text[k]).isSpace()) ++k;
                if (k < text.size() && text[k] == ':') {
                    const QJsonDocument d = QJsonDocument::fromJson("[" + text.mid(i, j - i + 1) + "]");
                    if (d.isArray()) keys << d.array().at(0).toString();
                }
            }
            i = j;
        } else if (ch == '{' || ch == '[') {
            ++depth;
        } else if (ch == '}' || ch == ']') {
            --depth;
        }
    }
    return keys;
}

int groupIndex(const QList<QPair<QString, QStringList>> &groups, const QString &name)
{
    for (int i = 0; i < groups.size(); ++i)
        if (groups[i].first == name) return i;
    return -1;
}
}

QString categoryOf(const QString &name)
{
    if (name.size() > 2 && name[1] == ')' && name[0].isLetter()) return "cat:" + name[0].toLower();
    return OLD_SET;
}

QString categoryTitle(const QString &key)
{
    return key.size() > 4 ? categoryName(key[4]) : key;
}

QList<QPair<QString, QStringList>> brushGroups()
{
    QList<QPair<QString, QStringList>> out;
    const QByteArray text = setting("brush_groups", "{}").toUtf8();
    const QJsonDocument d = QJsonDocument::fromJson(text);
    if (!d.isObject()) return out;
    const QJsonObject o = d.object();
    QStringList keys = orderedKeys(text);
    for (const QString &k : o.keys())
        if (!keys.contains(k)) keys << k;
    for (const QString &k : keys) {
        if (!o.contains(k) || groupIndex(out, k) >= 0) continue;
        QStringList names;
        for (const QJsonValue &v : o.value(k).toArray()) names << v.toString();
        out << qMakePair(k, names);
    }
    return out;
}

void saveGroups(const QList<QPair<QString, QStringList>> &groups)
{
    // written by hand so the order of the groups is kept (like Python's json.dumps of a dict)
    QStringList parts;
    for (const auto &g : groups) {
        const QByteArray key = QJsonDocument(QJsonArray{g.first}).toJson(QJsonDocument::Compact);
        const QByteArray val = QJsonDocument(QJsonArray::fromStringList(g.second)).toJson(QJsonDocument::Compact);
        parts << QString::fromUtf8(key.mid(1, key.size() - 2)) + ": " + QString::fromUtf8(val);
    }
    setSetting("brush_groups", "{" + parts.join(", ") + "}");
}

// ================================================================ model and delegates
int BrushModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : names.size();
}

QVariant BrushModel::data(const QModelIndex &index, int role) const
{
    if (index.isValid() && index.row() < names.size() && (role == Qt::DisplayRole || role == NAME_ROLE))
        return names[index.row()];
    return QVariant();
}

void BrushModel::setNames(const QStringList &n)
{
    beginResetModel();
    names = n;
    endResetModel();
}

BrushRowDelegate::BrushRowDelegate(BrushLibrary *lib)
    : QStyledItemDelegate(lib)
    , m_lib(lib)
{
}

QSize BrushRowDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    return QSize(200, m_lib->rowHeight());
}

void BrushRowDelegate::paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const Theme &T = theme();
    const QString name = index.data(NAME_ROLE).toString();
    const QRectF r = QRectF(option.rect).adjusted(4, 2, -4, -2);
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    const bool current = name == m_lib->current;
    p->setPen(Qt::NoPen);
    p->setBrush(current ? T.sel : T.chip);
    p->drawRoundedRect(r, 8, 8);

    qreal x = r.left() + 10;
    const QPixmap thumb = presetPixmap(name, 40);
    if (!thumb.isNull()) {
        p->drawPixmap(QRect(int(x), int(r.top() + 5), 18, 18), thumb);
        x += 25;
    }
    QFont f(p->font());
    f.setPointSizeF(textPt());
    p->setFont(f);
    p->setPen(T.text);
    const qreal right = r.right() - (m_lib->selecting ? 44 : 10);
    const QRectF box(x, r.top() + 4, right - x, 20);
    p->drawText(box, Qt::AlignLeft | Qt::AlignVCenter,
                p->fontMetrics().elidedText(name, Qt::ElideRight, int(box.width())));

    const QRectF stroke(r.left() + 8, r.top() + 24, r.width() - 16, r.height() - 28);
    const QPixmap pm = m_lib->maker->get(name);
    if (!pm.isNull()) {
        const qreal k = qMin(stroke.width() / pm.width(), stroke.height() / pm.height() * 1.35);
        qreal w = pm.width() * k;
        const qreal h = qMin(pm.height() * k, stroke.height());
        w = qMin(stroke.width(), qMax(w, stroke.width() * 0.8));
        p->drawPixmap(QRectF(stroke.center().x() - w / 2, stroke.center().y() - h / 2, w, h), pm,
                      QRectF(pm.rect()));
    } else if (m_lib->maker->failed(name) && !thumb.isNull()) {
        const QPixmap big = presetPixmap(name, 56);
        const qreal h = qMin(56.0, stroke.height());
        p->drawPixmap(QRectF(stroke.center().x() - h / 2, stroke.center().y() - h / 2, h, h), big,
                      QRectF(big.rect()));
    } else {
        p->setPen(pen(T.dim, 2));
        const qreal y = stroke.center().y();
        p->drawLine(int(stroke.left() + 20), int(y), int(stroke.right() - 20), int(y));
    }

    if (m_lib->selecting) {
        const QRectF cr(r.right() - 34, r.top() + 6, 22, 22);
        const bool on = m_lib->selected.contains(name);
        p->setPen(pen(T.text, 1.5));
        p->setBrush(on ? QBrush(T.fill) : QBrush(Qt::NoBrush));
        p->drawEllipse(cr);
        if (on) {
            p->setPen(pen(T.text, 2.5));
            p->drawLine(int(cr.left() + 6), int(cr.center().y()), int(cr.center().x() - 1), int(cr.bottom() - 6));
            p->drawLine(int(cr.center().x() - 1), int(cr.bottom() - 6), int(cr.right() - 5), int(cr.top() + 7));
        }
    }
    p->restore();
}

QSize SetRowDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    return QSize(100, sizes().row);
}

void SetRowDelegate::paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const Theme &T = theme();
    const QRectF r = QRectF(option.rect).adjusted(3, 2, -3, -2);
    const QVariant key = index.data(KEY_ROLE);
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    if (!key.isValid()) {                       // a heading
        QFont f(p->font());
        f.setPointSizeF(textPt(-1));
        f.setBold(true);
        p->setFont(f);
        p->setPen(T.dim);
        p->drawText(r.adjusted(8, 4, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, index.data(Qt::DisplayRole).toString());
        p->restore();
        return;
    }
    if (key.toString() == NEW_GROUP) {
        QFont f(p->font());
        f.setPointSizeF(textPt());
        p->setFont(f);
        p->setPen(T.fill);
        p->drawText(r.adjusted(10, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                    index.data(Qt::DisplayRole).toString());
        p->restore();
        return;
    }
    if (option.state & QStyle::State_Selected) {
        p->setPen(Qt::NoPen);
        p->setBrush(T.sel);
        p->drawRoundedRect(r, 8, 8);
    }
    QFont f(p->font());
    f.setPointSizeF(textPt());
    p->setFont(f);
    const QString count = QString::number(index.data(COUNT_ROLE).toInt());
    const int cw = p->fontMetrics().horizontalAdvance(count) + 8;
    p->setPen(T.dim);
    p->drawText(r.adjusted(0, 0, -8, 0), Qt::AlignRight | Qt::AlignVCenter, count);
    p->setPen(T.text);
    const QRectF box = r.adjusted(10, 0, -8 - cw, 0);
    p->drawText(box, Qt::AlignLeft | Qt::AlignVCenter,
                p->fontMetrics().elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight,
                                            int(box.width())));
    p->restore();
}

// ================================================================ the brush list
BrushView::BrushView(BrushLibrary *lib)
    : QListView(lib)
{
    setObjectName("tmLibraryList");
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSelectionMode(QAbstractItemView::NoSelection);
    setUniformItemSizes(true);
    setFocusPolicy(Qt::NoFocus);
    QScroller::grabGesture(viewport(), QScroller::TouchGesture);
    m_hold.setSingleShot(true);
    m_hold.setInterval(500);
    connect(&m_hold, &QTimer::timeout, this, &BrushView::onHeld);
}

bool BrushView::scrolling() const
{
    const QScroller::State s = QScroller::scroller(viewport())->state();
    return s == QScroller::Dragging || s == QScroller::Scrolling;
}

void BrushView::mousePressEvent(QMouseEvent *e)
{
    e->accept();
    const QModelIndex index = indexAt(e->pos());
    if (scrolling()) {
        m_down = false;
        return;
    }
    // a press between or below the rows still scrolls (user 12-18: the list did not move)
    m_down = true;
    m_start = m_last = e->pos();
    m_name = index.isValid() ? index.data(NAME_ROLE).toString() : QString();
    m_moved = false;
    if (m_name.isEmpty()) return;
    if (e->button() == Qt::RightButton) onHeld();
    else m_hold.start();
}

void BrushView::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    const QPoint d = e->pos() - m_start;
    if (!m_moved && d.manhattanLength() < 10) return;
    m_hold.stop();
    const bool first = !m_moved;
    m_moved = true;
    if (first && !m_name.isEmpty() && std::abs(d.x()) > std::abs(d.y()) * 1.3) {
        m_down = false;
        startDrag(m_name);
        return;
    }
    if (!fingerEvent(e)) {                                   // fingers are scrolled by QScroller itself
        QScrollBar *bar = verticalScrollBar();
        bar->setValue(bar->value() - (e->pos().y() - m_last.y()));
    }
    m_last = e->pos();
}

void BrushView::mouseReleaseEvent(QMouseEvent *)
{
    m_hold.stop();
    const bool was = m_down;
    m_down = false;
    if (was && !m_name.isEmpty() && !m_moved && !scrolling()) Q_EMIT tapped(m_name);
}

void BrushView::onHeld()
{
    m_hold.stop();
    if (m_down && !m_name.isEmpty() && !scrolling()) {
        const QString name = m_name;
        m_down = false;
        Q_EMIT held(name, QCursor::pos());
    }
}

void BrushView::startDrag(const QString &name)
{
    QMimeData *md = new QMimeData;
    md->setData(MIME, name.toUtf8());
    md->setText(name);
    QDrag *drag = new QDrag(this);
    drag->setMimeData(md);
    const QPixmap pm = presetPixmap(name, 56);
    if (!pm.isNull()) {
        drag->setPixmap(pm);
        drag->setHotSpot(QPoint(28, 28));
    }
    drag->exec(Qt::CopyAction);
}

// ================================================================ resize grip
LibraryCorner::LibraryCorner(BrushLibrary *lib)
    : QWidget(lib)
    , m_lib(lib)
{
    setObjectName("tmLibraryCorner");
    setFixedSize(24, 24);
    setCursor(Qt::SizeFDiagCursor);
}

void LibraryCorner::mousePressEvent(QMouseEvent *e)
{
    m_down = true;
    m_start = e->globalPos();
    m_size0 = m_lib->size();
}

void LibraryCorner::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    const QPoint d = e->globalPos() - m_start;
    QWidget *par = m_lib->parentWidget();
    if (!par) return;
    const qreal s = sizes().scale;
    const int w = qMax(int(420 * s), qMin(m_size0.width() + d.x(), par->width() - m_lib->x()));
    const int h = qMax(int(300 * s), qMin(m_size0.height() + d.y(), par->height() - m_lib->y()));
    m_lib->resize(w, h);
}

void LibraryCorner::mouseReleaseEvent(QMouseEvent *)
{
    if (!m_down) return;
    m_down = false;
    setSetting("lib_size", QString("%1,%2").arg(m_lib->width()).arg(m_lib->height()));
}

void LibraryCorner::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(pen(theme().dim, 2));
    for (int i : {8, 14}) p.drawLine(20, i, i, 20);
}

// ================================================================ the library
BrushLibrary::BrushLibrary(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmLibrary");
    const Theme &T = theme();
    const qreal S = sizes().scale;
    rowSize = setting("lib_row", "M");
    if (rowSize != "S" && rowSize != "M" && rowSize != "L") rowSize = "M";
    maker = new PreviewMaker(c, this);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(10, 2, 10, 10);
    lay->setSpacing(6);
    grip = new DragArea(this, this);
    lay->addWidget(grip);

    auto *head = new QHBoxLayout;
    title = new QLabel("Brushes");
    title->setStyleSheet(QString("font-size: %1pt; font-weight: bold;").arg(textPt(4), 0, 'f', 1));
    head->addWidget(title);
    head->addSpacing(10);
    search = new QLineEdit;
    search->setObjectName("tmLibrarySearch");
    search->setPlaceholderText(QString::fromUtf8("Search brushes…"));
    search->setClearButtonEnabled(true);
    head->addWidget(search, 1);
    newBtn = new IconButton(icon("plus"), "Edit the current brush (Krita's editor inside it saves it as a new one)");
    moreBtn = new IconButton(icon("more"), "More");
    closeBtn = new IconButton(icon("x"), "Close");
    newBtn->setObjectName("tmLibraryNew");
    moreBtn->setObjectName("tmLibraryMore");
    closeBtn->setObjectName("tmLibraryClose");
    for (IconButton *b : {newBtn, moreBtn, closeBtn}) head->addWidget(b);
    lay->addLayout(head);
    hint = new QLabel("");
    hint->setProperty("dim", QStringLiteral("true"));
    lay->addWidget(hint);

    auto *body = new QHBoxLayout;
    body->setSpacing(8);
    const QString box = QString("border: 1px solid %1; border-radius: 8px; background: %2;")
                            .arg(Theme::rgba(T.edge), Theme::rgba(T.panel));
    sets = new QListWidget;
    sets->setObjectName("tmLibrarySets");
    sets->setFixedWidth(setsW());
    sets->setItemDelegate(new SetRowDelegate(sets));
    sets->setFocusPolicy(Qt::NoFocus);
    sets->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sets->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    sets->setStyleSheet(QString("QListWidget { %1 }").arg(box));
    QScroller::grabGesture(sets->viewport(), QScroller::TouchGesture);
    new DragScroll(sets);                     // the pen scrolls the list too
    auto *column = new QVBoxLayout;
    column->setSpacing(6);
    column->addWidget(sets, 1);
    plusBtn = new TextButton("+", "New brush group", nullptr, 52);     // always there, under the groups
    plusBtn->setObjectName("tmLibraryPlus");
    plusBtn->setFixedWidth(setsW());
    plusBtn->setStyleSheet("QToolButton { background: #a8a8a8; color: #000000; border-radius: 8px; "
                           "font-size: 26pt; font-weight: bold; padding: 0px; }"
                           "QToolButton:pressed { background: #c8c8c8; }");
    connect(plusBtn, &QToolButton::clicked, this, [this] { newGroup(); });
    column->addWidget(plusBtn);
    body->addLayout(column);
    model = new BrushModel(this);
    view = new BrushView(this);
    view->setModel(model);
    view->setItemDelegate(new BrushRowDelegate(this));
    view->setStyleSheet(QString("QListView { %1 }").arg(box));
    body->addWidget(view, 1);
    lay->addLayout(body, 1);

    bar = new QFrame;
    bar->setObjectName("tmLibraryBar");
    auto *foot = new QHBoxLayout(bar);
    foot->setContentsMargins(0, 0, 0, 0);
    count = new QLabel("");
    foot->addWidget(count);
    foot->addStretch(1);
    fillBtn = new TextButton("Add to free slots", "Put the chosen brushes in empty wheel slots", nullptr, 36);
    replaceBtn = new TextButton("Put on wheel", "Put the chosen brushes on the wheel from slot 1", nullptr, 36);
    doneBtn = new TextButton("Done", QString(), nullptr, 36);
    groupBtn = new TextButton("Add to group", "Put the chosen brushes in one of your groups", nullptr, 36);
    for (TextButton *b : {groupBtn, fillBtn, replaceBtn, doneBtn}) foot->addWidget(b);
    bar->hide();
    lay->addWidget(bar);

    corner = new LibraryCorner(this);
    m_anim = new QPropertyAnimation(this, "pos", this);
    m_anim->setDuration(130);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);

    connect(closeBtn, &QToolButton::clicked, this, &BrushLibrary::closeLibrary);
    connect(newBtn, &QToolButton::clicked, this, [this] { c->openBrushEditor(); });
    connect(moreBtn, &QToolButton::clicked, this, &BrushLibrary::moreMenu);
    connect(sets, &QListWidget::currentItemChanged, this, [this] { fill(); });
    connect(sets, &QListWidget::itemClicked, this, &BrushLibrary::setTapped);   // a real tap only
    connect(search, &QLineEdit::textChanged, this, [this] { fill(); });
    connect(view, &BrushView::tapped, this, &BrushLibrary::tap);
    connect(view, &BrushView::held, this, &BrushLibrary::brushMenu);
    connect(fillBtn, &QToolButton::clicked, this, &BrushLibrary::addToFree);
    connect(replaceBtn, &QToolButton::clicked, this, &BrushLibrary::putOnWheel);
    connect(doneBtn, &QToolButton::clicked, this, [this] { setSelecting(false); });
    connect(groupBtn, &QToolButton::clicked, this, &BrushLibrary::groupFromSelection);
    connect(maker, &PreviewMaker::ready, this, [this] { view->viewport()->update(); });
    maker->busy = [this] { return view->scrolling(); };
    m_watch.setInterval(300);                   // keeps the highlighted row on Krita's current brush
    connect(&m_watch, &QTimer::timeout, this, &BrushLibrary::syncCurrent);
    resize(int(640 * S), int(560 * S));
    reload();
}

int BrushLibrary::rowHeight() const
{
    return rowHeightFor(rowSize);
}

// ------------------------------------------------------------ open / close
QSize BrushLibrary::preferredSize(int width, int height) const
{
    const qreal S = sizes().scale;
    const QStringList parts = setting("lib_size").split(',');
    int w = int(640 * S), h = int(qMin(640 * S, height * 0.8));
    bool ok1 = false, ok2 = false;
    if (parts.size() == 2) {
        const int pw = parts[0].trimmed().toInt(&ok1), ph = parts[1].trimmed().toInt(&ok2);
        if (ok1 && ok2) {
            w = pw;
            h = ph;
        }
    }
    return QSize(qMin(w, width - 120), qMin(h, height - 30));
}

void BrushLibrary::openFor(int slot)
{
    targetSlot = slot;
    setSelecting(false);
    if (slot >= 0) hint->setText(QString("Tap a brush to put it in slot %1 of the wheel.").arg(slot + 1));
    hint->setVisible(slot >= 0);
    const bool wasHidden = isHidden();
    maker->stale();
    syncCurrent();
    show();
    raise();
    m_watch.start();
    if (wasHidden) {
        const QPoint end = pos();
        m_anim->stop();
        m_anim->setStartValue(end - QPoint(0, 14));
        m_anim->setEndValue(end);
        m_anim->start();
    }
    const int i = model->names.indexOf(current);
    if (i >= 0) view->scrollTo(model->index(i), QAbstractItemView::PositionAtCenter);
}

void BrushLibrary::closeLibrary()
{
    hide();
    targetSlot = -1;
    Q_EMIT closed();
}

void BrushLibrary::hideEvent(QHideEvent *e)
{
    m_watch.stop();
    maker->stop();
    Panel::hideEvent(e);
}

void BrushLibrary::resizeEvent(QResizeEvent *e)
{
    Panel::resizeEvent(e);
    corner->move(width() - 25, height() - 25);
    corner->raise();
}

void BrushLibrary::syncCurrent()
{
    if (maker->painting) return;
    QString name;
    if (c && c->view() && c->rp()) {
        KisPaintOpPresetSP p = c->rp()->currentPreset();
        if (p) name = p->name();
    }
    if (name != current) {
        current = name;
        view->viewport()->update();
    }
}

// ------------------------------------------------------------ sets and brushes
void BrushLibrary::reload()
{
    m_tags = presetTags();
    fillSets();
    fill();
}

QStringList BrushLibrary::recent() const
{
    const QStringList have = presetNames();
    QStringList out;
    for (const QString &n : setting("recent_brushes").split('|'))
        if (!n.isEmpty() && have.contains(n)) out << n;
    return out;
}

void BrushLibrary::noteRecent(const QString &name)
{
    if (name.isEmpty()) return;
    QStringList names{name};
    for (const QString &n : setting("recent_brushes").split('|'))
        if (!n.isEmpty() && n != name) names << n;
    setSetting("recent_brushes", names.mid(0, 20).join('|'));
    if (!isHidden()) fillSets();
}

QStringList BrushLibrary::setNames(const QString &key) const
{
    if (key == MY_WHEEL) {
        QStringList out;
        if (c && c->wheel)
            for (const QString &n : c->wheel->ownSlots())
                if (!n.isEmpty()) out << n;
        return out;
    }
    if (key == RECENT) return recent();
    const QStringList every = everyPreset();
    if (key == ALL_BRUSHES) return every;
    if (key == UNTAGGED) {
        QSet<QString> tagged;
        for (const auto &t : m_tags)
            for (const QString &n : t.second) tagged.insert(n);
        QStringList out;
        for (const QString &n : every)
            if (!tagged.contains(n)) out << n;
        return out;
    }
    if (key == MYPAINT_SET) {
        QStringList out;
        for (const QString &n : every) {
            if (n.toLower().contains("mypaint")) {
                out << n;
                continue;
            }
            KisPaintOpPresetSP p = preset(n);
            if (p && p->filename().endsWith(".myb")) out << n;
        }
        return out;
    }
    if (key.startsWith("cat:")) {
        QStringList out;
        for (const QString &n : every)
            if (categoryOf(n) == key) out << n;
        return out;
    }
    if (key.startsWith("grp:")) {
        const auto groups = brushGroups();
        const int gi = groupIndex(groups, key.mid(4));
        QStringList out;
        if (gi >= 0)
            for (const QString &n : groups[gi].second)
                if (every.contains(n)) out << n;
        return out;
    }
    const QString tag = key.startsWith("tag:") ? key.mid(4) : key;
    for (const auto &t : m_tags)
        if (t.first == tag) return t.second;
    return QStringList();
}

QString BrushLibrary::wheelKey(const QString &key) const
{
    if (key == MY_WHEEL) return QString();
    return key.startsWith("tag:") ? key.mid(4) : key;
}

QStringList BrushLibrary::namesForWheel(const QString &wheelSet) const
{
    if (wheelSet.isEmpty()) return setNames(MY_WHEEL);
    if (wheelSet.startsWith("grp:") || wheelSet.startsWith("cat:") || wheelSet == MYPAINT_SET)
        return setNames(wheelSet);
    return setNames("tag:" + wheelSet);
}

QStringList BrushLibrary::setKeys() const
{
    QStringList out;
    for (int i = 0; i < sets->count(); ++i) {
        const QVariant k = sets->item(i)->data(KEY_ROLE);
        if (k.isValid() && k.toString() != NEW_GROUP) out << k.toString();
    }
    return out;
}

QString BrushLibrary::currentSet() const
{
    QListWidgetItem *item = sets->currentItem();
    const QVariant k = item ? item->data(KEY_ROLE) : QVariant();
    return k.isValid() && k.toString() != NEW_GROUP ? k.toString() : ALL_BRUSHES;
}

void BrushLibrary::selectSet(const QString &key)
{
    for (int i = 0; i < sets->count(); ++i) {
        const QVariant k = sets->item(i)->data(KEY_ROLE);
        if (k.isValid() && (k.toString() == key || k.toString() == "tag:" + key)) {
            sets->setCurrentRow(i);
            return;
        }
    }
}

void BrushLibrary::fillSets()
{
    const QString cur = sets->count() ? currentSet() : setting("lib_set", MY_WHEEL);
    sets->blockSignals(true);
    sets->clear();

    auto add = [this](const QVariant &key, const QString &text, int cnt = -1) {
        auto *item = new QListWidgetItem(text);
        if (key.isValid()) item->setData(KEY_ROLE, key);
        if (!key.isValid()) {
            item->setFlags(Qt::NoItemFlags);
        } else if (key.toString() != NEW_GROUP) {
            item->setData(COUNT_ROLE, cnt < 0 ? setNames(key.toString()).size() : cnt);
        }
        sets->addItem(item);
    };

    add(MY_WHEEL, MY_WHEEL);
    if (!recent().isEmpty()) add(RECENT, RECENT);
    add(QVariant(), "MY GROUPS");
    for (const auto &g : brushGroups()) add(QString("grp:" + g.first), g.first);
    if (!m_tags.isEmpty()) {
        add(QVariant(), "TAGS");
        for (const auto &t : m_tags) {
            QString shown = t.first;
            while (!shown.isEmpty() && (shown[0] == '*' || shown[0] == ' ')) shown.remove(0, 1);
            add(QString("tag:" + t.first), shown, t.second.size());
        }
    }
    add(QVariant(), "CATEGORIES");
    const QStringList every = presetNames();
    QMap<QString, int> cats;
    for (const QString &n : every) cats[categoryOf(n)] += 1;
    for (auto it = cats.constBegin(); it != cats.constEnd(); ++it)
        if (it.key() != OLD_SET) add(it.key(), categoryTitle(it.key()), it.value());
    const QStringList mp = setNames(MYPAINT_SET);
    if (!mp.isEmpty()) add(MYPAINT_SET, "MyPaint", mp.size());
    if (cats.contains(OLD_SET)) add(OLD_SET, "Older Krita brushes", cats.value(OLD_SET));
    if (!setNames(UNTAGGED).isEmpty()) add(UNTAGGED, UNTAGGED);
    add(ALL_BRUSHES, ALL_BRUSHES, every.size());
    selectSet(cur);
    if (!sets->currentItem()) sets->setCurrentRow(0);
    sets->blockSignals(false);
}

void BrushLibrary::setTapped(QListWidgetItem *item)
{
    // the group you open here is the group on the wheel. Not while filling one slot or selecting.
    const QVariant k = item->data(KEY_ROLE);
    const QString key = k.toString();
    if (k.isValid() && key == NEW_GROUP) {
        QTimer::singleShot(0, this, [this] { newGroup(); });
        return;
    }
    if (!k.isValid() || targetSlot >= 0 || selecting || key == RECENT || key == UNTAGGED || key == ALL_BRUSHES ||
        key == OLD_SET)
        return;
    const QString tag = wheelKey(key);
    if (tag == setting("wheel_set")) return;
    if (c && c->wheel) {
        const QStringList names = setNames(key);
        c->wheel->chooseSet(tag, &names);
    }
    c->flash("Wheel: " + item->text());
    QTimer::singleShot(0, this, [this] { wheelChanged(); });   // not while the list is still handling the tap
}

void BrushLibrary::fill()
{
    const QString q = search->text().trimmed().toLower();
    QStringList names;
    if (!q.isEmpty()) {
        for (const QString &n : setNames(ALL_BRUSHES))
            if (n.toLower().contains(q)) names << n;
    } else {
        names = setNames(currentSet());
        QListWidgetItem *it = sets->currentItem();
        if (it && it->data(KEY_ROLE).isValid() && it->data(KEY_ROLE).toString() != NEW_GROUP)
            setSetting("lib_set", currentSet());
    }
    if (names != model->names) model->setNames(names);
    const QString shows = q.isEmpty() ? QString("set:" + currentSet()) : QString("q:" + q);
    if (!m_showsSet || shows != m_shows) {
        m_showsSet = true;
        m_shows = shows;
        view->scrollToTop();            // another search or set starts at its first brush
    }
}

// ------------------------------------------------------------ using a brush
void BrushLibrary::tap(const QString &name)
{
    if (selecting) {
        if (selected.contains(name)) selected.removeAll(name);
        else selected << name;
        updateBar();
        return;
    }
    if (targetSlot >= 0) {
        if (c->wheel) c->wheel->setSlot(targetSlot, name);
        c->flash(QString("'%1' is on the wheel").arg(name));
        closeLibrary();
        return;
    }
    syncCurrent();
    if (name == current) c->openBrushEditor();
    else use(name);
}

void BrushLibrary::use(const QString &name)
{
    KisPaintOpPresetSP r = preset(name);
    if (c->view() && r) {
        c->usePreset(r);
        noteRecent(name);
        syncCurrent();
        c->flash(name);
    }
}

QMenu *BrushLibrary::buildMenu(const QString &name)
{
    QMenu *m = touchMenu(new QMenu(this));
    m->setAttribute(Qt::WA_DeleteOnClose);
    m->addSection(name);
    m->addAction("Use", this, [this, name] { use(name); });
    m->addAction(icon("editbrush"), QString::fromUtf8("Edit brush…"), this, [this, name] {
        use(name);
        c->openBrushEditor();
    });
    if (c->wheel) {
        QMenu *sub = touchMenu(m->addMenu(icon("mywheel"), "Put in wheel slot"));
        const QStringList slotList = c->wheel->slotNames;
        for (int i = 0; i < slotList.size(); ++i) {
            const QString held = slotList[i];
            sub->addAction(QString("%1   %2").arg(i + 1).arg(held.isEmpty() ? "(empty)" : held), this,
                           [this, i, name] { toSlot(i, name); });
        }
    }
    QMenu *grp = touchMenu(m->addMenu(icon("folder"), "Add to my group"));
    for (const auto &g : brushGroups()) {
        const QString gname = g.first;
        grp->addAction(gname, this, [this, gname, name] { addToGroup(gname, {name}); });
    }
    grp->addAction(icon("plus"), QString::fromUtf8("New group…"), this, [this, name] { newGroup({name}); });
    const QString cur = currentSet();
    if (cur.startsWith("grp:")) {
        const QString g = cur.mid(4);
        m->addAction(icon("minus"), "Take out of this group", this, [this, g, name] { removeFromGroup(g, name); });
    }
    m->addSeparator();
    m->addAction(QString::fromUtf8("Select brushes…"), this, [this, name] {
        setSelecting(true);
        tap(name);
    });
    return m;
}

// ------------------------------------------------------------ your own groups
void BrushLibrary::newGroup(const QStringList &names)
{
    bool ok = false;
    const QString text = QInputDialog::getText(this, "New brush group", "Name of the group:", QLineEdit::Normal,
                                               QString(), &ok).trimmed();
    if (!ok || text.isEmpty()) return;
    auto groups = brushGroups();
    if (groupIndex(groups, text) < 0) {
        groups << qMakePair(text, QStringList());
        saveGroups(groups);
    }
    if (!names.isEmpty()) addToGroup(text, names);
    fillSets();
    selectSet("grp:" + text);
    fill();
    if (names.isEmpty())
        c->flash(QString("Group '%1': hold a brush > Add to my group, or Select brushes").arg(text));
}

void BrushLibrary::addToGroup(const QString &group, const QStringList &names)
{
    auto groups = brushGroups();
    int gi = groupIndex(groups, group);
    if (gi < 0) {
        groups << qMakePair(group, QStringList());
        gi = groups.size() - 1;
    }
    int added = 0;
    for (const QString &n : names) {
        if (!groups[gi].second.contains(n)) {
            groups[gi].second << n;
            ++added;
        }
    }
    saveGroups(groups);
    wheelChanged();
    c->flash(QString("%1 added to '%2'").arg(added).arg(group));
}

void BrushLibrary::removeFromGroup(const QString &group, const QString &name)
{
    auto groups = brushGroups();
    const int gi = groupIndex(groups, group);
    if (gi >= 0 && groups[gi].second.contains(name)) {
        groups[gi].second.removeAll(name);
        saveGroups(groups);
        wheelChanged();
    }
}

void BrushLibrary::deleteGroup(const QString &group)
{
    auto groups = brushGroups();
    const int gi = groupIndex(groups, group);
    QStringList old;
    if (gi >= 0) old = groups.takeAt(gi).second;
    saveGroups(groups);
    const bool onWheel = setting("wheel_set") == "grp:" + group;
    if (onWheel && c->wheel) c->wheel->chooseSet(QString());   // its brushes cannot be looked up any more
    wheelChanged();
    QPointer<BrushLibrary> self(this);
    c->flash(QString("Group '%1' deleted").arg(group), "Undo", [self, group, old, onWheel] {
        if (!self) return;
        auto g = brushGroups();
        const int i = groupIndex(g, group);
        if (i >= 0) g[i].second = old;
        else g << qMakePair(group, old);
        saveGroups(g);
        if (onWheel && self->c->wheel) self->c->wheel->chooseSet("grp:" + group);
        self->wheelChanged();
    });
}

void BrushLibrary::renameGroup(const QString &group)
{
    bool ok = false;
    const QString text =
        QInputDialog::getText(this, "Rename group", "New name:", QLineEdit::Normal, group, &ok).trimmed();
    if (!ok || text.isEmpty() || text == group) return;
    auto groups = brushGroups();
    if (groupIndex(groups, text) >= 0) {           // one of the two would lose its brushes
        c->flash(QString("There is already a group called '%1'").arg(text), QString(), nullptr, true);
        return;
    }
    const int gi = groupIndex(groups, group);
    if (gi >= 0) groups[gi].first = text;
    saveGroups(groups);
    if (c->wheel) c->wheel->renameSet("grp:" + group, "grp:" + text);
    fillSets();
    selectSet("grp:" + text);
}

void BrushLibrary::groupFromSelection()
{
    QMenu *m = touchMenu(new QMenu(this));
    m->setAttribute(Qt::WA_DeleteOnClose);
    for (const auto &g : brushGroups()) {
        const QString gname = g.first;
        m->addAction(gname, this, [this, gname] {
            addToGroup(gname, selected);
            setSelecting(false);
        });
    }
    m->addAction(icon("plus"), QString::fromUtf8("New group…"), this, [this] {
        newGroup(selected);
        setSelecting(false);
    });
    m->exec(groupBtn->mapToGlobal(QPoint(0, groupBtn->height())));
}

void BrushLibrary::brushMenu(const QString &name, const QPoint &gpos)
{
    buildMenu(name)->exec(gpos);
}

void BrushLibrary::toSlot(int i, const QString &name)
{
    if (c->wheel) c->wheel->setSlot(i, name);
    c->flash(QString("'%1' is in slot %2").arg(name).arg(i + 1));
    wheelChanged();
}

void BrushLibrary::wheelChanged()
{
    fillSets();
    fill();
    if (c->wheel) c->wheel->update();
}

// ------------------------------------------------------------ select mode
void BrushLibrary::setSelecting(bool on)
{
    selecting = on;
    selected.clear();
    bar->setVisible(on);
    corner->raise();
    updateBar();
}

void BrushLibrary::updateBar()
{
    count->setText(QString("%1 selected").arg(selected.size()));
    view->viewport()->update();
}

void BrushLibrary::setSlots(const QStringList &slotList, const QString &text)
{
    QPointer<WheelPanel> wheel = c->wheel;
    if (!wheel) return;
    const QStringList old = wheel->slotNames;
    wheel->slotNames = slotList;
    wheel->saveSlots();
    wheel->remember();
    wheelChanged();
    QPointer<BrushLibrary> self(this);
    c->flash(text, "Undo", [self, wheel, old] {
        if (!wheel) return;
        wheel->slotNames = old;
        wheel->saveSlots();
        wheel->remember();
        if (self) self->wheelChanged();
    });
}

void BrushLibrary::addToFree()
{
    if (!c->wheel) return;
    QStringList slotList = c->wheel->slotNames;
    QStringList waiting;
    for (const QString &n : selected)
        if (!slotList.contains(n)) waiting << n;
    int added = 0;
    for (int i = 0; i < slotList.size(); ++i) {
        if (slotList[i].isEmpty() && !waiting.isEmpty()) {
            slotList[i] = waiting.takeFirst();
            ++added;
        }
    }
    if (!added) {
        c->flash(!waiting.isEmpty() ? "The wheel has no free slot" : "Choose brushes first");
        return;
    }
    setSelecting(false);
    setSlots(slotList, QString("%1 added to the wheel").arg(added));
}

void BrushLibrary::putOnWheel()
{
    if (selected.isEmpty()) {
        c->flash("Choose brushes first");
        return;
    }
    if (!c->wheel) return;
    const QStringList old = c->wheel->slotNames;
    const QStringList chosen = selected.mid(0, old.size());
    QStringList out = chosen;
    for (int i = chosen.size(); i < old.size(); ++i) out << (chosen.contains(old[i]) ? QString() : old[i]);
    setSelecting(false);
    setSlots(out, QString("%1 on the wheel").arg(chosen.size()));
}

// ------------------------------------------------------------ "..." menu
void BrushLibrary::moreMenu()
{
    QMenu *m = touchMenu(new QMenu(this));
    m->setAttribute(Qt::WA_DeleteOnClose);
    m->addAction(QString::fromUtf8("Select brushes…"), this, [this] { setSelecting(true); });
    m->addAction(icon("plus"), QString::fromUtf8("New group…"), this, [this] { newGroup(); });
    const QString cur = currentSet();
    if (cur.startsWith("grp:")) {
        const QString g = cur.mid(4);
        m->addAction(icon("rename"), QString::fromUtf8("Rename '%1'…").arg(g), this, [this, g] { renameGroup(g); });
        m->addAction(icon("delete"), QString("Delete '%1'").arg(g), this, [this, g] { deleteGroup(g); });
    }
    QMenu *size = touchMenu(m->addMenu("Row size"));
    const QList<QPair<QString, QString>> sizesList{{"S", "Small"}, {"M", "Medium"}, {"L", "Large"}};
    for (const auto &kv : sizesList) {
        const QString k = kv.first;
        QAction *a = size->addAction(kv.second, this, [this, k] { setRowSize(k); });
        a->setCheckable(true);
        a->setChecked(k == rowSize);
    }
    m->addSeparator();
    m->addAction(icon("import"), QString::fromUtf8("Import brushes…"), this, [] { act("manage_bundles"); });
    m->addAction(icon("resources"), QString::fromUtf8("Manage resources (tags, delete…)"), this,
                 [] { act("manage_resources"); });
    m->addAction(icon("reload"), "Redraw previews", this, &BrushLibrary::redraw);
    m->exec(moreBtn->mapToGlobal(QPoint(0, moreBtn->height())));
}

void BrushLibrary::setRowSize(const QString &key)
{
    rowSize = key;
    setSetting("lib_row", key);
    model->setNames(model->names);
}

void BrushLibrary::redraw()
{
    maker->forget();
    reload();
    view->viewport()->update();
}

}
