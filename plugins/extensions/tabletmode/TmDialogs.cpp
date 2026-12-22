/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <cmath>

#include "TmDialogs.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGraphicsView>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QMainWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QScroller>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QToolButton>
#include <QTreeView>
#include <QWindow>

#include "TmController.h"
#include "TmIcons.h"
#include "TmTopBar.h"

namespace Tm {

namespace {

const QRegularExpression &mnemonic()
{
    static const QRegularExpression re(QStringLiteral("&(?=[^&\\s])"));
    return re;
}

QString noMnemonic(QString t)
{
    return t.remove(mnemonic());
}

const QStringList SKIP_CLASSES = {
    QStringLiteral("QTipLabel"), QStringLiteral("KisFloatingMessage"), QStringLiteral("QSplashScreen"),
    QStringLiteral("KisSplashScreen"), QStringLiteral("QComboBoxPrivateContainer"), QStringLiteral("KisPopupPalette"),
    QStringLiteral("QDesktopWidget"), QStringLiteral("QShapedPixmapWidget")};

// Krita gives these no title of their own
QString classTitle(const QString &cls)
{
    static const QHash<QString, QString> t = {
        {QStringLiteral("KisDlgImportImageSequence"), QStringLiteral("Import images as an animation")},
        {QStringLiteral("KisDlgFileLayer"), QStringLiteral("File layer")},
        {QStringLiteral("KisDlgGeneratorLayer"), QStringLiteral("Fill layer")},
        {QStringLiteral("KisMetaDataEditor"), QStringLiteral("Layer information")},
        {QStringLiteral("KoDialog"), QStringLiteral("Options")},
        {QStringLiteral("TenBrushesDialog"), QStringLiteral("Ten brushes")},
        {QStringLiteral("TenScriptsDialog"), QStringLiteral("Ten scripts")}};
    return t.value(cls);
}

const QStringList COMBO_DELEGATES = {QStringLiteral("QComboBoxDelegate"), QStringLiteral("QComboMenuDelegate"),
                                     QStringLiteral("QItemDelegate"), QStringLiteral("QStyledItemDelegate")};

QRect screenRect(QWidget *w)
{
    QScreen *s = w ? w->screen() : nullptr;
    if (!s) s = QGuiApplication::primaryScreen();
    return s ? s->availableGeometry() : QRect(0, 0, 1280, 800);
}

/// An icon file for the style sheet, painted in the theme's text colour (a style sheet cannot tint).
QString img(const QString &name)
{
    const QString src = QStringLiteral(":/tabletmode/icons/") + name;
    if (name == QLatin1String("check.svg")) return src;
    const QString out = QDir(QDir::tempPath())
                            .filePath(QStringLiteral("tablet_mode_%1_%2.png")
                                          .arg(name.left(name.size() - 4), theme().text.name().mid(1)));
    if (!QFileInfo::exists(out)) {
        const QPixmap pm = iconFilePixmap(name, 32);
        if (pm.isNull() || !pm.save(out)) return src;
    }
    return QDir::fromNativeSeparators(out);
}

bool isWidget(QObject *o) { return o && o->isWidgetType(); }

}

int touchH()
{
    return qMax(32, int(40 * sizes().scale));
}

QString dialogQss()
{
    const Theme &T = theme();
    const int h = touchH();
    const int knob = qMax(18, int(24 * sizes().scale));
    QHash<QString, QString> c;
    c[QStringLiteral("h")] = QString::number(h);
    c[QStringLiteral("hp")] = QString::number(h / 4);
    c[QStringLiteral("ht")] = QString::number(h - h / 4);
    c[QStringLiteral("hi_h")] = QString::number(h - 2);
    c[QStringLiteral("k")] = QString::number(knob);
    c[QStringLiteral("kr")] = QString::number(knob / 2);
    c[QStringLiteral("g")] = QString::number(knob / 2 + 1);
    c[QStringLiteral("m")] = QString::number((knob - knob / 2) / 2 + 1);
    c[QStringLiteral("panel")] = Theme::rgba(T.panel);
    c[QStringLiteral("chip")] = Theme::rgba(T.chip);
    c[QStringLiteral("edge")] = Theme::rgba(T.edge);
    c[QStringLiteral("bar")] = Theme::rgba(T.bar);
    c[QStringLiteral("hi")] = Theme::rgba(T.hi);
    c[QStringLiteral("sel")] = Theme::rgba(T.sel);
    c[QStringLiteral("fill")] = Theme::rgba(T.fill);
    c[QStringLiteral("text")] = Theme::rgba(T.text);
    c[QStringLiteral("dim")] = Theme::rgba(T.dim);
    c[QStringLiteral("hover")] = Theme::rgba(T.text, 22);
    c[QStringLiteral("faint")] = Theme::rgba(T.text, 12);
    c[QStringLiteral("pt")] = QString::number(textPt(), 'f', 1);
    c[QStringLiteral("tick")] = img(QStringLiteral("check.svg"));
    c[QStringLiteral("down")] = img(QStringLiteral("l_chevron-down.svg"));
    c[QStringLiteral("plus")] = img(QStringLiteral("l_plus.svg"));
    c[QStringLiteral("minus")] = img(QStringLiteral("l_minus.svg"));
    c[QStringLiteral("right")] = img(QStringLiteral("l_chevron-right.svg"));
    QString s = QStringLiteral(R"(
*[tmSkin="popup"] { background: {panel}; border: 1px solid {edge}; }
QLabel, QAbstractButton, QComboBox, QLineEdit, QAbstractSpinBox, QGroupBox, QTabBar, QAbstractItemView { font-size: {pt}pt; }
QLabel { color: {text}; background: transparent; }
QPushButton { min-height: {hi_h}px; border-radius: 8px; padding: 0px 14px; background: {chip};
    border: 1px solid {edge}; color: {text}; }
QPushButton:hover { background: {bar}; }
QPushButton:checked, QPushButton:pressed { background: {hi}; }
QPushButton:default, QPushButton[tmMain="true"] { background: {sel}; border: 1px solid {fill}; }
QPushButton:disabled { color: {dim}; background: {faint}; border: 1px solid {faint}; }
QPushButton::menu-indicator { image: url("{down}"); width: 14px; height: 14px; right: 6px; subcontrol-position: right center; }
QToolButton { min-height: {hi_h}px; min-width: {hi_h}px; border-radius: 7px; border: 1px solid transparent;
    background: transparent; color: {text}; }
QToolButton:hover { background: {hover}; }
QToolButton:pressed { background: {hi}; }
QToolButton:checked { background: {sel}; border: 1px solid {fill}; }
QToolButton::menu-indicator { image: none; }
QToolButton[popupMode="1"] { padding-right: 24px; }
QToolButton::menu-button { width: 24px; border: none; background: transparent; }
QToolButton::menu-arrow { image: url("{down}"); width: 14px; height: 14px; }
QCheckBox, QRadioButton { min-height: {h}px; spacing: 10px; color: {text}; background: transparent; }
QCheckBox:disabled, QRadioButton:disabled, QLabel:disabled { color: {dim}; }
QCheckBox::indicator, QRadioButton::indicator, QGroupBox::indicator { width: {k}px; height: {k}px; background: {chip};
    border: 1px solid {dim}; border-radius: 6px; }
QRadioButton::indicator { border-radius: {kr}px; }
QCheckBox::indicator:checked, QGroupBox::indicator:checked { background: {sel};
    border: 1px solid {fill}; image: url("{tick}"); }
QRadioButton::indicator:checked { border: 1px solid {fill}; background: qradialgradient(cx: 0.5, cy: 0.5, radius: 0.5,
    fx: 0.5, fy: 0.5, stop: 0 {text}, stop: 0.42 {text}, stop: 0.5 {sel}, stop: 1 {sel}); }
QCheckBox::indicator:disabled, QRadioButton::indicator:disabled { border: 1px solid {faint}; }
QLineEdit { min-height: {hi_h}px; border-radius: 8px; padding: 0px 8px; background: {chip}; border: 1px solid {edge};
    color: {text}; selection-background-color: {hi}; }
QAbstractSpinBox QLineEdit, QComboBox QLineEdit { min-height: 0px; border: none; background: transparent; padding: 0px; }
QComboBox { combobox-popup: 0; min-height: {hi_h}px; border-radius: 8px; padding: 0px 6px 0px 10px; background: {chip};
    border: 1px solid {edge}; color: {text}; }
QComboBox:on, QComboBox:pressed { border: 1px solid {fill}; }
QComboBox:disabled, QAbstractSpinBox:disabled, QLineEdit:disabled { color: {dim}; background: {faint}; }
QComboBox::drop-down { width: {h}px; border: none; subcontrol-origin: padding; subcontrol-position: right center; }
QComboBox::down-arrow { image: url("{down}"); width: 16px; height: 16px; }
QComboBox QAbstractItemView { background: {panel}; color: {text}; border: 1px solid {edge}; outline: 0;
    selection-background-color: {hi}; }
QComboBox QAbstractItemView::item { min-height: {h}px; padding-left: 8px; }
QAbstractSpinBox { min-height: {hi_h}px; border-radius: 8px; color: {text}; }
QAbstractSpinBox[tmDate="true"] { background: {chip}; border: 1px solid {edge}; padding: 0px 10px; }
QDateTimeEdit::drop-down { width: {h}px; border: none; image: url("{down}"); }
QAbstractSpinBox[tmStep="true"] { background: {chip}; border: 1px solid {edge}; padding: 0px;
    selection-background-color: {hi}; }
QAbstractSpinBox[tmStep="true"]::up-button { subcontrol-origin: border; subcontrol-position: center right;
    width: {h}px; height: {h}px; border: none; border-left: 1px solid {edge}; background: {hover};
    border-top-right-radius: 8px; border-bottom-right-radius: 8px; }
QAbstractSpinBox[tmStep="true"]::down-button { subcontrol-origin: border; subcontrol-position: center left;
    width: {h}px; height: {h}px; border: none; border-right: 1px solid {edge}; background: {hover};
    border-top-left-radius: 8px; border-bottom-left-radius: 8px; }
QAbstractSpinBox[tmStep="true"]::up-button:pressed, QAbstractSpinBox[tmStep="true"]::down-button:pressed { background: {hi}; }
QAbstractSpinBox[tmStep="true"]::up-arrow { image: url("{plus}"); width: 16px; height: 16px; }
QAbstractSpinBox[tmStep="true"]::down-arrow { image: url("{minus}"); width: 16px; height: 16px; }
QGroupBox { border: 1px solid {faint}; background: {faint}; border-radius: 10px; margin-top: {h}px; padding: 6px; }
QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 4px; padding: 6px 4px; color: {text}; }
QGroupBox[tmTitle="none"] { margin-top: 0px; }
QSlider::groove:horizontal { height: {g}px; border-radius: 5px; background: {chip}; border: 1px solid {edge}; }
QSlider::sub-page:horizontal { background: {hi}; border-radius: 5px; }
QSlider::handle:horizontal { width: {k}px; margin: -{m}px 0px; border-radius: {kr}px; background: {text}; }
QTabWidget::pane { border: 1px solid {faint}; border-radius: 10px; top: -1px; }
QTabWidget::tab-bar { left: 6px; }
QTabBar { background: transparent; qproperty-drawBase: 0; }
QTabBar::tab { min-height: {h}px; padding: 0px 14px; margin: 2px; border-radius: 8px; background: {chip};
    border: 1px solid {edge}; color: {text}; }
QTabBar::tab:selected { background: {sel}; border: 1px solid {fill}; }
QTabBar QToolButton { background: {chip}; }
QAbstractItemView { background: {chip}; color: {text}; border: 1px solid {edge}; border-radius: 8px; outline: 0;
    selection-background-color: {hi}; alternate-background-color: {faint}; }
QTreeView::item, QListView[tmRows="true"]::item, QTableView::item { min-height: {h}px; }
QAbstractItemView::indicator { width: {k}px; height: {k}px; background: {chip}; border: 1px solid {dim}; border-radius: 6px; }
QAbstractItemView::indicator:checked { background: {sel}; border: 1px solid {fill}; image: url("{tick}"); }
QHeaderView::section { min-height: {h}px; background: {bar}; color: {text}; border: none; border-right: 1px solid {edge};
    padding: 0px 8px; }
QFileDialog QHeaderView::section { min-height: {ht}px; padding-top: {hp}px; }
QTextEdit, QPlainTextEdit, QTextBrowser { background: {chip}; color: {text}; border: 1px solid {edge}; border-radius: 8px; }
QScrollArea, QScrollArea > QWidget#qt_scrollarea_viewport, QScrollArea > QWidget > QWidget { background: transparent; border: none; }
QSizeGrip { image: none; width: 0px; height: 0px; }
KTitleWidget QFrame, KTitleWidget QLabel { background: transparent; border: none; }
KisColorButton, KColorButton { padding: 2px; }
QSlider[tmBi="true"]::sub-page:horizontal { background: transparent; }
QScrollBar:vertical { background: transparent; width: 16px; margin: 0px; border: none; }
QScrollBar:horizontal { background: transparent; height: 16px; margin: 0px; border: none; }
QScrollBar::handle { background: {dim}; border-radius: 5px; margin: 3px; }
QScrollBar::handle:vertical { min-height: 44px; }
QScrollBar::handle:horizontal { min-width: 44px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0px; height: 0px; border: none; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QProgressBar { min-height: 18px; border-radius: 8px; background: {chip}; border: 1px solid {edge}; color: {text}; text-align: center; }
QProgressBar::chunk { background: {sel}; border-radius: 7px; }
QSplitter::handle { background: transparent; }
)");
    for (auto it = c.constBegin(); it != c.constEnd(); ++it) {
        s.replace(QLatin1Char('{') + it.key() + QLatin1Char('}'), it.value());
    }
    return s;
}

// ================================================================ header, backdrop, corner

DialogHeader::DialogHeader(QWidget *win)
    : QWidget(win)
    , m_win(win)
{
    setObjectName(QStringLiteral("tmHeader"));
    const int b = touchH();
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(8 + b, 10, 8, 2);
    lay->setSpacing(0);
    label = new QLabel();
    label->setAlignment(Qt::AlignCenter);
    label->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    label->setStyleSheet(QStringLiteral("font-size: %1pt; font-weight: bold;").arg(textPt(1.0), 0, 'f', 1));
    lay->addWidget(label, 1);
    auto *closeBtn = new IconButton(icon(QStringLiteral("x")), QStringLiteral("Close"), nullptr, QString(), false, b);
    connect(closeBtn, &QAbstractButton::clicked, m_win, &QWidget::close);   // like the desktop X
    lay->addWidget(closeBtn);
    setFixedHeight(b + 12);
    sync();
}

void DialogHeader::sync()
{
    static const QRegularExpression appName(QStringLiteral("\\s*[-–—]\\s*Krita\\s*$"));
    QString text = m_win->windowTitle().remove(QStringLiteral("[*]"));
    text.remove(appName);
    text = noMnemonic(text);
    if (text.startsWith(QLatin1String("Filter: "))) {
        text = text.mid(8);
        while (text.endsWith(QLatin1Char('.')) || text.endsWith(QChar(0x2026))) text.chop(1);
    }
    if (text.isEmpty() || text.toLower() == QLatin1String("krita")) {
        text = classTitle(QString::fromLatin1(m_win->metaObject()->className()));
    }
    label->setText(text);
}

void DialogHeader::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        m_down = true;
        m_p = e->globalPos() - m_win->pos();
    }
}

void DialogHeader::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    const QPoint at = e->globalPos() - m_p;
    const QRect area = screenRect(m_win);
    m_win->move(qMax(area.left() - m_win->width() + 120, qMin(at.x(), area.right() - 120)),
                qMax(area.top(), qMin(at.y(), area.bottom() - height())));
}

void DialogHeader::mouseReleaseEvent(QMouseEvent *) { m_down = false; }

void DialogHeader::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(theme().dim);
    p.drawRoundedRect(QRectF((width() - 36) / 2, 5, 36, 4), 2, 2);
}

DialogBackdrop::DialogBackdrop(QWidget *win, bool round)
    : QWidget(win)
    , m_r(round ? 14 : 0)
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
}

void DialogBackdrop::place()
{
    setGeometry(parentWidget()->rect());
    lower();
}

void DialogBackdrop::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(pen(theme().edge, 1));
    p.setBrush(theme().panel);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), m_r, m_r);
}

DialogCorner::DialogCorner(QWidget *win)
    : QWidget(win)
    , m_win(win)
{
    setFixedSize(S, S);
    setCursor(Qt::SizeFDiagCursor);
}

void DialogCorner::place()
{
    move(m_win->width() - S - 1, m_win->height() - S - 1);
    raise();
}

void DialogCorner::mousePressEvent(QMouseEvent *e)
{
    m_down = true;
    m_p = e->globalPos();
    m_size = m_win->size();
}

void DialogCorner::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    const QPoint d = e->globalPos() - m_p;
    m_win->resize((m_size + QSize(d.x(), d.y())).expandedTo(m_win->minimumSizeHint()));
}

void DialogCorner::mouseReleaseEvent(QMouseEvent *) { m_down = false; }

void DialogCorner::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(pen(theme().dim, 2));
    for (int i : {10, 16}) p.drawLine(S - 7, i, i, S - 7);
}

// ================================================================ number pad over a dialog

namespace {
qreal spinValue(QAbstractSpinBox *s)
{
    if (auto *d = qobject_cast<QDoubleSpinBox *>(s)) return d->value();
    if (auto *i = qobject_cast<QSpinBox *>(s)) return i->value();
    return 0;
}
qreal spinMin(QAbstractSpinBox *s)
{
    if (auto *d = qobject_cast<QDoubleSpinBox *>(s)) return d->minimum();
    if (auto *i = qobject_cast<QSpinBox *>(s)) return i->minimum();
    return 0;
}
qreal spinMax(QAbstractSpinBox *s)
{
    if (auto *d = qobject_cast<QDoubleSpinBox *>(s)) return d->maximum();
    if (auto *i = qobject_cast<QSpinBox *>(s)) return i->maximum();
    return 0;
}
QString spinSuffix(QAbstractSpinBox *s)
{
    if (auto *d = qobject_cast<QDoubleSpinBox *>(s)) return d->suffix();
    if (auto *i = qobject_cast<QSpinBox *>(s)) return i->suffix();
    return QString();
}
}

DialogPad::DialogPad(QAbstractSpinBox *spin, const QString &name)
    : NumberPad(spin->window())
    , m_spin(spin)
    , m_name(name)
{
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_DeleteOnClose, true);
    auto *dspin = qobject_cast<QDoubleSpinBox *>(spin);
    const int dec = dspin ? dspin->decimals() : 0;
    QString t = m_name;              // the label beside the field says what is being typed
    if (t.isEmpty()) t = spinSuffix(spin).trimmed();
    if (t.isEmpty()) t = QStringLiteral("Value");
    open(t, spinValue(spin), spinMin(spin), spinMax(spin), [this](qreal v) { put(v); });
    if (dec) {
        QString s = QString::number(spinValue(spin), 'f', qMin(dec, 3));
        if (s.contains(QLatin1Char('.'))) {
            while (s.endsWith(QLatin1Char('0'))) s.chop(1);
            if (s.endsWith(QLatin1Char('.'))) s.chop(1);
        }
        value->setText(s);
    } else {
        value->setText(QString::number(qRound64(spinValue(spin))));
    }
    adjustSize();
    QPoint at = spin->mapToGlobal(QPoint((spin->width() - width()) / 2, spin->height() + 6));
    const QRect area = screenRect(spin->window());
    if (at.y() + height() > area.bottom()) at.setY(spin->mapToGlobal(QPoint(0, 0)).y() - height() - 6);
    move(qMax(area.left() + 4, qMin(at.x(), area.right() - width() - 4)), qMax(area.top() + 4, at.y()));
}

void DialogPad::hideEvent(QHideEvent *e)
{
    NumberPad::hideEvent(e);
    deleteLater();                // one pad per tap: without this every tap left one behind
}

void DialogPad::put(qreal v)
{
    if (!m_spin) return;
    if (auto *d = qobject_cast<QDoubleSpinBox *>(m_spin)) {
        d->setValue(v);
    } else if (auto *i = qobject_cast<QSpinBox *>(m_spin)) {
        i->setValue(int(std::round(v)));
    }
    Q_EMIT m_spin->editingFinished();
}

void DialogPad::keyPressEvent(QKeyEvent *e)
{
    const int k = e->key();
    if (k == Qt::Key_Return || k == Qt::Key_Enter) {
        ok();
    } else if (k == Qt::Key_Escape) {
        close();
    } else if (k == Qt::Key_Backspace) {
        key(QStringLiteral("Del"));
    } else if (!e->text().isEmpty() && QStringLiteral("0123456789.,-").contains(e->text())) {
        key(QString(e->text()).replace(QLatin1Char(','), QLatin1Char('.')));
    }
}

// ================================================================ tall rows

TallRows::TallRows(QAbstractItemView *view)
    : QStyledItemDelegate(view)
    , old(view->itemDelegate())
{
}

QSize TallRows::sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &i) const
{
    const QSize s = old ? old->sizeHint(opt, i) : QStyledItemDelegate::sizeHint(opt, i);
    return QSize(s.width(), qMax(s.height(), touchH()));
}

void TallRows::paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &i) const
{
    if (old) {
        old->paint(p, opt, i);
    } else {
        QStyledItemDelegate::paint(p, opt, i);
    }
}

// ================================================================ the skin

DialogSkin::DialogSkin(Controller *ctrl)
    : QObject()
    , c(ctrl)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &DialogSkin::late);
}

DialogSkin::~DialogSkin()
{
    stop();
}

void DialogSkin::start()
{
    if (!on) {
        on = true;
        qApp->installEventFilter(this);
    }
}

void DialogSkin::stop()
{
    if (!on) return;
    on = false;
    m_timer.stop();
    qApp->removeEventFilter(this);
    const QList<QWidget *> keys = m_skinned.keys();
    for (QWidget *w : keys) restore(w);
    m_skinned.clear();
}

void DialogSkin::track(QWidget *w)
{
    connect(w, &QObject::destroyed, this, [this, w]() { m_skinned.remove(w); }, Qt::UniqueConnection);
}

QString DialogSkin::kind(QWidget *w) const
{
    if (!w->isWindow() || qobject_cast<QMainWindow *>(w) || qobject_cast<QDockWidget *>(w) || qobject_cast<QMenu *>(w)
        || qobject_cast<QLabel *>(w) || qobject_cast<NumberPad *>(w)) {
        return QString();
    }
    if (SKIP_CLASSES.contains(QString::fromLatin1(w->metaObject()->className()))) return QString();
    const Qt::WindowType t = w->windowType();
    if (!m_skinned.contains(w) && t != Qt::Popup && (w->windowFlags() & Qt::FramelessWindowHint)) {
        return QString();              // the little colour pop-ups: one painted area, no frame to replace
    }
    if (t == Qt::Dialog || t == Qt::Sheet || ((t == Qt::Window || t == Qt::Tool) && w->parentWidget())) {
        return QStringLiteral("window");
    }
    if (qobject_cast<QDialog *>(w) && t != Qt::Popup) return QStringLiteral("window");
    return t == Qt::Popup ? QStringLiteral("popup") : QString();
}

bool DialogSkin::eventFilter(QObject *obj, QEvent *ev)
{
    return handle(obj, ev);
}

bool DialogSkin::handle(QObject *obj, QEvent *ev)
{
    switch (ev->type()) {
    case QEvent::Timer: {
        // Krita's checker that hands every text an underlined keyboard letter again: a lone 20 ms timer.
        auto *t = qobject_cast<QTimer *>(obj);
        if (t && t->metaObject() == &QTimer::staticMetaObject && !t->parent() && t->interval() == 20
            && m_skinned.contains(QApplication::activeWindow())) {
            t->stop();
            return true;
        }
        break;
    }
    case QEvent::Polish:
        if (isWidget(obj)) polished(static_cast<QWidget *>(obj));
        break;
    case QEvent::Show:
        if (isWidget(obj) && static_cast<QWidget *>(obj)->isWindow()) {
            auto *w = static_cast<QWidget *>(obj);
            if (qobject_cast<QMenu *>(w)) {
                menu(w);
            } else {
                showing(w);
            }
        }
        break;
    case QEvent::ParentChange:             // a page made earlier is put into an open window
        if (isWidget(obj)) {
            auto *w = static_cast<QWidget *>(obj);
            if (!w->isWindow() && m_skinned.contains(w->window())) later(w->window());
        }
        break;
    case QEvent::Resize:
    case QEvent::WindowTitleChange:
        if (isWidget(obj) && static_cast<QWidget *>(obj)->isWindow()) {
            auto *w = static_cast<QWidget *>(obj);
            auto it = m_skinned.find(w);
            if (it != m_skinned.end() && it->head) {
                if (ev->type() == QEvent::WindowTitleChange) {
                    it->head->sync();
                } else {
                    if (it->corner) it->corner->place();
                    if (it->back) it->back->place();
                    QPointer<QWidget> pw(w);
                    QTimer::singleShot(0, this, [this, pw]() { if (pw) inside(pw); });
                }
            }
        }
        break;
    case QEvent::LayoutRequest:
        if (isWidget(obj) && static_cast<QWidget *>(obj)->isWindow()) {
            auto *w = static_cast<QWidget *>(obj);
            auto it = m_skinned.find(w);   // some windows build their layout again after they open;
            if (it != m_skinned.end() && it->left > 0) {      // counted: our own changes ask for a layout too
                it->left -= 1;
                later(w);
            }
        }
        break;
    case QEvent::MouseButtonPress: {
        auto *edit = qobject_cast<QLineEdit *>(obj);
        if (edit && qobject_cast<QAbstractSpinBox *>(edit->parent())) {
            return numberTap(edit, static_cast<QMouseEvent *>(ev));
        }
        break;
    }
    default:
        break;
    }
    return false;
}

void DialogSkin::polished(QWidget *w)
{
    if (qobject_cast<QMenu *>(w)) {
        menu(w);
        return;
    }
    if (w->isWindow()) {
        if (!m_skinned.contains(w) && kind(w) == QLatin1String("window")) frameless(w);
        return;
    }
    QWidget *top = w->window();
    if (m_skinned.contains(top)) later(top);        // a page or row that Krita added later
}

void DialogSkin::menu(QWidget *w)
{
    auto *m = qobject_cast<QMenu *>(w);
    if (!m) return;
    auto findStyled = [this](QMenu *x) {
        for (const auto &p : c->m_styled) {
            if (p.first == x) return true;
        }
        return false;
    };
    if (!findStyled(m) && m->styleSheet().isEmpty()) {
        c->m_styled.append({QPointer<QMenu>(m), QString()});
        touchMenu(m);
    }
    auto *view = m->findChild<QAbstractItemView *>();
    if (view && !m->property("tmSearch").toBool()) {      // the search window ("Search actions")
        m->setProperty("tmSearch", true);
        if (!findStyled(m)) c->m_styled.append({QPointer<QMenu>(m), m->styleSheet()});
        m->setStyleSheet(theme().menuQss() + dialogQss());
        view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        if (auto *tree = qobject_cast<QTreeView *>(view)) tree->setIndentation(0);
        QScroller::grabGesture(view->viewport(), QScroller::TouchGesture);
        QFont f = view->font();
        f.setPointSizeF(textPt(1.0));
        view->setFont(f);
    }
}

void DialogSkin::later(QWidget *w)
{
    if (!m_skinned.contains(w)) return;
    if (!m_queue.contains(w)) m_queue.append(w);
    if (!m_timer.isActive()) m_timer.start(0);
}

void DialogSkin::late()
{
    const QList<QPointer<QWidget>> q = m_queue;
    m_queue.clear();
    for (const QPointer<QWidget> &pw : q) {
        QWidget *w = pw.data();
        if (!w) continue;
        auto it = m_skinned.find(w);
        if (it == m_skinned.end() || !it->hasSheet) continue;
        adapt(w);
        it = m_skinned.find(w);
        if (it == m_skinned.end()) continue;
        QLayout *lay = w->layout();
        if (it->head && lay && !lay->menuBar()) {
            head(w, *it);
            fit(w);
        }
        it = m_skinned.find(w);
        if (it != m_skinned.end() && it->head && it->grow > 0 && w->isVisible()) {
            it->grow -= 1;
            grow(w);
        }
    }
}

void DialogSkin::frameless(QWidget *w)
{
    // before the window exists on screen: no desktop frame, see-through corners
    Skin s;
    s.flags = w->windowFlags();
    s.hasFlags = true;
    s.round = true;
    m_skinned.insert(w, s);
    w->setAttribute(Qt::WA_TranslucentBackground, true);
    w->setWindowFlags(s.flags | Qt::FramelessWindowHint);
    track(w);
}

void DialogSkin::showing(QWidget *w)
{
    const QString k = kind(w);
    if (k.isEmpty()) return;
    if (!m_skinned.contains(w)) {
        Skin s;
        if (k == QLatin1String("window")) {    // shown before (Tablet Mode was off then)
            s.flags = w->windowFlags();
            s.hasFlags = true;
        }
        m_skinned.insert(w, s);
        track(w);
    }
    if (k == QLatin1String("window") && !(w->windowFlags() & Qt::FramelessWindowHint)) {
        w->overrideWindowFlags(w->windowFlags() | Qt::FramelessWindowHint);
        if (QWindow *wh = w->windowHandle()) wh->setFlags(wh->flags() | Qt::FramelessWindowHint);
    }
    Skin &s = m_skinned[w];
    s.left = 4;
    const bool first = !s.hasSheet;
    if (first) {
        s.sheet = w->styleSheet();
        s.hasSheet = true;
        if (k == QLatin1String("popup")) {
            w->setProperty("tmSkin", QStringLiteral("popup"));
            w->setAttribute(Qt::WA_StyledBackground, true);
        }
        w->setStyleSheet(s.sheet + dialogQss());
    }
    if (k == QLatin1String("window")) head(w, m_skinned[w]);   // the body and the close button come first
    adapt(w);
    if (k == QLatin1String("window")) {
        if (first) fit(w);
        later(w);
        QPointer<QWidget> pw(w);
        for (int ms : {60, 250, 700}) {        // Krita hands out keyboard letters a moment after opening
            QTimer::singleShot(ms, this, [this, pw]() { if (pw) later(pw); });
        }
    }
}

void DialogSkin::head(QWidget *w, Skin &s)
{
    QLayout *lay = w->layout();
    if (!s.head) {
        s.back = new DialogBackdrop(w, s.round);
        s.head = new DialogHeader(w);
        s.corner = new DialogCorner(w);
    }
    if (lay && lay->menuBar() != s.head && !lay->menuBar()) lay->setMenuBar(s.head);
    s.head->sync();
    s.head->show();
    const bool fixed = w->minimumSize() == w->maximumSize()
                       || QLatin1String(w->metaObject()->className()) == QLatin1String("QMessageBox");
    s.corner->setVisible(!fixed);
    s.corner->place();
    s.back->place();
    s.back->show();
}

void DialogSkin::fit(QWidget *w)
{
    // room for the bigger controls, inside the screen, in the middle (a filter: at the side, so the picture
    // stays visible)
    const QRect area = screenRect(c->qwin).adjusted(8, 8, -8, -8);
    if (w->layout()) w->layout()->activate();
    QSize want = w->size().expandedTo(w->sizeHint()).expandedTo(w->minimumSizeHint());
    const bool filt = QLatin1String(w->metaObject()->className()) == QLatin1String("KisDlgFilter");
    if (filt) want = w->sizeHint().expandedTo(w->minimumSizeHint());
    const Skin &s = m_skinned[w];
    if (s.head) want = want.expandedTo(QSize(s.head->sizeHint().width(), 0));     // the whole title
    if (qobject_cast<QFileDialog *>(w)) {
        want = want.expandedTo(QSize(int(area.width() * 0.68), int(area.height() * 0.74)));
    }
    if (want.height() > area.height()) {
        shrinkable(w);
        want = want.boundedTo(area.size());
    }
    w->resize(want.boundedTo(area.size()));
    place(w);
}

void DialogSkin::shrinkable(QWidget *w)
{
    // a window that cannot get as low as the screen: its page scrolls inside it
    for (QStackedWidget *st : w->findChildren<QStackedWidget *>()) {
        QWidget *par = st->parentWidget();
        if (st->window() != w || !par || qobject_cast<QTabWidget *>(par) || !par->layout()) continue;
        auto *area = new QScrollArea();
        area->setWidgetResizable(true);
        area->setFrameShape(QFrame::NoFrame);
        QLayoutItem *it = par->layout()->replaceWidget(st, area);
        if (!it) {
            area->deleteLater();
            continue;
        }
        delete it;
        area->setWidget(st);
        st->show();
        area->show();
        one(area);
        if (w->layout()) w->layout()->activate();
        return;
    }
}

void DialogSkin::grow(QWidget *w)
{
    // bigger until no option is hidden in a scroll area, up to most of the screen
    const QRect area = screenRect(c->qwin);
    int dx = 0, dy = 0;
    for (QScrollArea *box : w->findChildren<QScrollArea *>()) {
        if (box->window() == w && box->isVisible() && box->widget()) {
            dx = qMax(dx, box->horizontalScrollBar()->maximum());
            dy = qMax(dy, box->verticalScrollBar()->maximum());
        }
    }
    if (dx <= 0 && dy <= 0) return;
    const QSize want(qMin(w->width() + dx, qMax(w->width(), int(area.width() * 0.9))),
                     qMin(w->height() + dy, qMax(w->height(), int(area.height() * 0.88))));
    if (want != w->size()) {
        w->resize(want);
        place(w);
    }
}

void DialogSkin::place(QWidget *w)
{
    const QRect area = screenRect(c->qwin).adjusted(8, 8, -8, -8);
    const bool filt = QLatin1String(w->metaObject()->className()) == QLatin1String("KisDlgFilter");
    const QSize size = w->size();
    QWidget *host = c->host ? c->host.data() : c->qwin;
    if (!host) return;
    const QPoint mid = host->mapToGlobal(host->rect().center());
    int x = mid.x() - size.width() / 2, y = mid.y() - size.height() / 2;
    if (filt) {
        const QPoint top = host->mapToGlobal(QPoint(0, (c->top ? c->top->height() : 0) + 16));
        y = top.y();
        x = c->mirrored() ? area.left() + 60 : area.right() - size.width() - 8;
    }
    w->move(qMax(area.left(), qMin(x, area.right() - size.width())),
            qMax(area.top(), qMin(y, area.bottom() - size.height())));
}

void DialogSkin::adapt(QWidget *w)
{
    auto sit = m_skinned.find(w);
    if (sit == m_skinned.end()) return;
    for (QFormLayout *form : w->findChildren<QFormLayout *>()) {     // names level with their taller fields
        for (int r = 0; r < form->rowCount(); ++r) {
            QLayoutItem *a = form->itemAt(r, QFormLayout::LabelRole);
            QLayoutItem *b = form->itemAt(r, QFormLayout::FieldRole);
            if (!a || !b || !qobject_cast<QLabel *>(a->widget())) continue;
            QWidget *bw = b->widget();
            if (b->layout() || (bw && !qobject_cast<QLabel *>(bw) && !qobject_cast<QAbstractScrollArea *>(bw))) {
                a->widget()->setMinimumHeight(touchH());
            }
        }
    }
    for (QWidget *ch : w->findChildren<QWidget *>()) {
        if (ch->window() != w) continue;
        if (auto *lab = qobject_cast<QLabel *>(ch)) {
            if (lab->buddy()) {
                QString n = noMnemonic(lab->text());
                while (n.endsWith(QLatin1Char(':')) || n.endsWith(QLatin1Char(' '))) n.chop(1);
                m_skinned[w].names.insert(lab->buddy(), n);
            }
        }
        plainText(ch);
        if (ch->property("tmDone").toBool()) continue;
        ch->setProperty("tmDone", true);
        one(ch);
    }
    bool changed = false;
    QHash<QWidget *, QList<QPair<QAbstractSpinBox *, int>>> groups;   // number fields of one group: equally wide
    for (QAbstractSpinBox *sp : w->findChildren<QAbstractSpinBox *>()) {
        if (sp->window() == w && sp->property("tmStep").toString() == QLatin1String("true")) {
            groups[sp->parentWidget()].append({sp, numberWidth(sp)});
        }
    }
    Skin &s = m_skinned[w];
    for (const auto &group : groups) {
        int need = 0;
        for (const auto &g : group) need = qMax(need, g.second);
        for (const auto &g : group) {
            QAbstractSpinBox *sp = g.first;
            if (sp->maximumWidth() < need) sp->setMaximumWidth(need);
            if (sp->property("tmWide").toInt() != need) {       // through the sheet: layouts ignore a plain min
                sp->setProperty("tmWide", need);
                sp->setStyleSheet(QStringLiteral("min-width: %1px;")
                                      .arg(need - (sp->inherits("KisAngleSelectorSpinBox") ? 2 : 32)));
                s.own.append(sp);
                changed = true;
            }
        }
    }
    if (changed && w->layout()) {
        w->layout()->activate();
        if (w->isVisible() && s.head) w->resize(w->size().expandedTo(w->minimumSizeHint()));
    }
}

void DialogSkin::one(QWidget *ch)
{
    const int h = touchH();
    if (qobject_cast<QAbstractScrollArea *>(ch) && !ch->property("tmDrag").toBool()) {
        addDragScroll(ch->parentWidget() ? ch->parentWidget() : ch);
    }
    const bool control = qobject_cast<QAbstractButton *>(ch) || qobject_cast<QAbstractSpinBox *>(ch)
                         || qobject_cast<QComboBox *>(ch) || qobject_cast<QLineEdit *>(ch);
    if (control && ch->maximumHeight() < h) ch->setMaximumHeight(h);
    if (ch->inherits("KoAspectButton")) {           // the little chain
        ch->setFixedSize(h, h);
        if (auto *b = qobject_cast<QAbstractButton *>(ch)) b->setIconSize(QSize(h - 4, h - 4));
    } else if (ch->inherits("KisAngleGauge")) {
        ch->setFixedSize(h, h);
    } else if (auto *tb = qobject_cast<QToolButton *>(ch)) {
        if (!tb->icon().isNull() && tb->iconSize().width() < 20) tb->setIconSize(QSize(20, 20));
    } else if (auto *pb = qobject_cast<QPushButton *>(ch)) {
        auto *box = qobject_cast<QDialogButtonBox *>(pb->parentWidget());
        if (box && box->buttonRole(pb) == QDialogButtonBox::RejectRole) {
            pb->setAutoDefault(false);              // the blue button is never Cancel
            pb->setDefault(false);
        } else if (box && box->buttonRole(pb) == QDialogButtonBox::AcceptRole) {
            retag(pb, "tmMain", QStringLiteral("true"));
        } else if (pb->maximumWidth() < pb->minimumSizeHint().width() && !pb->text().isEmpty()) {
            pb->setMaximumWidth(pb->sizeHint().width());
        }
    } else if (auto *gb = qobject_cast<QGroupBox *>(ch)) {
        if (gb->title().isEmpty() && !gb->isCheckable()) retag(gb, "tmTitle", QStringLiteral("none"));
    } else if (auto *sp = qobject_cast<QAbstractSpinBox *>(ch)) {
        if (qobject_cast<QDateTimeEdit *>(sp)) {
            retag(sp, "tmDate", QStringLiteral("true"));
        } else if (!isSliderSpin(sp)) {
            sp->setAlignment(Qt::AlignCenter);
            auto *edit = sp->findChild<QLineEdit *>();
            if (edit && (sp->inherits("KisDoubleParseSpinBox") || sp->inherits("KisIntParseSpinBox"))) {
                edit->setTextMargins(14, 0, 0, 0);  // Krita's own fields leave room on one side only
            }
            retag(sp, "tmStep", QStringLiteral("true"));
        } else {
            sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
        }
    } else if (auto *sl = qobject_cast<QSlider *>(ch)) {
        if (sl->minimum() < 0) retag(sl, "tmBi", QStringLiteral("true"));
    } else if (auto *cb = qobject_cast<QComboBox *>(ch)) {
        QAbstractItemDelegate *d = cb->itemDelegate();
        if (d && COMBO_DELEGATES.contains(QString::fromLatin1(d->metaObject()->className()))) {
            cb->setItemDelegate(new QStyledItemDelegate(cb));
        }
        if (cb->view()) QScroller::grabGesture(cb->view()->viewport(), QScroller::TouchGesture);
    } else if (auto *sa = qobject_cast<QAbstractScrollArea *>(ch)) {
        if (qobject_cast<QGraphicsView *>(sa)) return;
        QScroller::grabGesture(sa->viewport(), QScroller::TouchGesture);
        auto *lv = qobject_cast<QListView *>(sa);
        if (lv && lv->viewMode() == QListView::ListMode) {
            retag(lv, "tmRows", QStringLiteral("true"));
            if (lv->inherits("KisCategorizedListView") && !qobject_cast<TallRows *>(lv->itemDelegate())) {
                auto it = m_skinned.find(lv->window());
                if (it != m_skinned.end()) {
                    it->rows.append({QPointer<QAbstractItemView>(lv), QPointer<QAbstractItemDelegate>(lv->itemDelegate())});
                    lv->setItemDelegate(new TallRows(lv));
                }
            }
        } else if (auto *tv = qobject_cast<QTreeView *>(sa)) {
            tv->header()->setMinimumHeight(h);
            tv->header()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        } else if (auto *tab = qobject_cast<QTableView *>(sa)) {
            tab->horizontalHeader()->setMinimumHeight(h);
            tab->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        }
    }
}

bool DialogSkin::numberTap(QLineEdit *edit, QMouseEvent *ev)
{
    // a tap on a number opens the number pad
    auto *spin = qobject_cast<QAbstractSpinBox *>(edit->parent());
    if (!spin || ev->button() != Qt::LeftButton || !m_skinned.contains(spin->window()) || isSliderSpin(spin)
        || spin->isReadOnly() || !spin->isEnabled()
        || !(qobject_cast<QSpinBox *>(spin) || qobject_cast<QDoubleSpinBox *>(spin))) {
        return false;
    }
    const int x = spin->mapFromGlobal(ev->globalPos()).x();
    const int h = touchH();
    if (x < h || x > spin->width() - h) {
        step(spin, x < h ? -1 : 1);
        return true;
    }
    QString name = m_skinned[spin->window()].names.value(spin);
    if (name.isEmpty()) name = besideText(spin);
    new DialogPad(spin, name);
    return true;
}

void DialogSkin::step(QAbstractSpinBox *spin, int by)
{
    // - or + ; held down it keeps counting
    spin->stepBy(by);
    auto *t = new QTimer(spin);
    QPointer<QAbstractSpinBox> ps(spin);
    connect(t, &QTimer::timeout, t, [t, ps, by]() {
        if (ps && (QApplication::mouseButtons() & Qt::LeftButton)) {
            ps->stepBy(by);
            t->setInterval(70);
        } else {
            t->stop();
            t->deleteLater();
            if (ps) Q_EMIT ps->editingFinished();
        }
    });
    t->start(400);
}

void DialogSkin::inside(QWidget *w)
{
    // a window that grew over the edge of the screen (the list of filters opened) comes back in
    if (!w->isVisible() || QApplication::mouseButtons()) return;
    const QRect area = screenRect(c->qwin).adjusted(4, 4, -4, -4);
    if (w->width() > area.width() || w->height() > area.height()) w->resize(w->size().boundedTo(area.size()));
    const int x = qMax(area.left(), qMin(w->x(), area.right() - w->width()));
    const int y = qMax(area.top(), qMin(w->y(), area.bottom() - w->height()));
    if (x != w->x() || y != w->y()) w->move(x, y);
}

void DialogSkin::restore(QWidget *w)
{
    auto it = m_skinned.find(w);
    if (it == m_skinned.end()) return;
    Skin s = *it;
    const bool seen = w->isVisible();
    for (const auto &o : s.own) {
        if (o) {
            o->setStyleSheet(QString());
            o->setProperty("tmWide", 0);
        }
    }
    for (const auto &r : s.rows) {
        if (r.first && r.second) {
            QAbstractItemDelegate *mine = r.first->itemDelegate();
            r.first->setItemDelegate(r.second);
            if (qobject_cast<TallRows *>(mine)) mine->deleteLater();
        }
    }
    if (s.head) {
        if (w->layout() && w->layout()->menuBar() == s.head) w->layout()->setMenuBar(nullptr);
        s.head->hide();
        s.head->deleteLater();
        for (QWidget *part : {static_cast<QWidget *>(s.corner.data()), static_cast<QWidget *>(s.back.data())}) {
            if (part) {
                part->hide();
                part->deleteLater();
            }
        }
    }
    for (QWidget *ch : w->findChildren<QWidget *>()) {
        if (ch->property("tmDone").toBool()) ch->setProperty("tmDone", false);   // Tablet Mode may come back
    }
    if (s.hasSheet) {
        w->setProperty("tmSkin", QString());
        w->setStyleSheet(s.sheet);
    }
    if (s.hasFlags) {
        const QPoint at = w->pos();
        w->setAttribute(Qt::WA_TranslucentBackground, false);
        w->setAttribute(Qt::WA_NoSystemBackground, false);
        w->setWindowFlags(s.flags);
        if (seen) {
            w->move(at);
            w->show();
        }
    }
}

// ================================================================ helpers

QString besideText(QAbstractSpinBox *spin)
{
    const QPoint at = spin->mapToGlobal(QPoint(0, spin->height() / 2));
    int best = 400;
    QString name;
    for (QLabel *lab : spin->window()->findChildren<QLabel *>()) {
        if (lab->isVisible() && !lab->text().isEmpty() && !lab->text().startsWith(QLatin1Char('<'))) {
            const QPoint p = lab->mapToGlobal(QPoint(lab->width(), lab->height() / 2));
            const int d = at.x() - p.x() + 6;
            if (qAbs(p.y() - at.y()) < 14 && d >= 0 && d < best) {
                best = d;
                name = lab->text();
                while (name.endsWith(QLatin1Char(':')) || name.endsWith(QLatin1Char(' '))) name.chop(1);
            }
        }
    }
    return name;
}

void retag(QWidget *c, const char *name, const QString &value)
{
    c->setProperty(name, value);
    c->style()->unpolish(c);
    c->style()->polish(c);
}

void plainText(QWidget *c)
{
    auto *lab = qobject_cast<QLabel *>(c);
    if (auto *b = qobject_cast<QAbstractButton *>(c)) {
        const QString t = b->text();
        if (t.contains(QLatin1Char('&')) && t.contains(mnemonic())) b->setText(noMnemonic(t));
    } else if (lab && lab->buddy()) {
        const QString t = lab->text();
        if (t.contains(QLatin1Char('&')) && t.contains(mnemonic())) lab->setText(noMnemonic(t));
    } else if (auto *g = qobject_cast<QGroupBox *>(c)) {
        const QString t = g->title();
        if (t.contains(QLatin1Char('&')) && t.contains(mnemonic())) g->setTitle(noMnemonic(t));
    } else if (auto *tb = qobject_cast<QTabBar *>(c)) {
        for (int i = 0; i < tb->count(); ++i) {
            const QString t = tb->tabText(i);
            if (t.contains(QLatin1Char('&')) && t.contains(mnemonic())) tb->setTabText(i, noMnemonic(t));
        }
    }
}

int numberWidth(QAbstractSpinBox *c)
{
    // room for the longest number and its unit between the two buttons
    QString text = c->text();
    QString alt;
    if (auto *d = qobject_cast<QDoubleSpinBox *>(c)) {
        if (d->maximum() < 1e5) alt = d->prefix() + QString::number(d->maximum(), 'f', d->decimals()) + d->suffix();
    } else if (auto *i = qobject_cast<QSpinBox *>(c)) {
        if (i->maximum() < 1e5) alt = i->prefix() + QString::number(i->maximum()) + i->suffix();
    }
    if (alt.size() > text.size()) text = alt;
    return c->fontMetrics().horizontalAdvance(text) + 2 * touchH() + 26;
}

bool isSliderSpin(QWidget *spin)
{
    // Krita's slider fields paint their own bar; they only get the height
    return spin->inherits("KisSliderSpinBox") || spin->inherits("KisDoubleSliderSpinBox");
}

}
