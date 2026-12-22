/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_TOPBAR_H
#define TM_TOPBAR_H

#include "TmTheme.h"

#include <QElapsedTimer>
#include <QMap>
#include <QTimer>

#include <functional>

class QHBoxLayout;
class QVBoxLayout;
class KisDocument;

namespace Tm {

class Controller;

/// Tap = wheel, hold and lift = previous colour, drag onto the canvas = fill there (ColorDrop). The hold acts
/// when you lift, so a slow drag still fills.
class ColorDot : public QToolButton
{
    Q_OBJECT
public:
    static const int HOLD_MS = 450;
    explicit ColorDot(QWidget *parent = nullptr);
    void setColor(const QColor &c);
    QColor color() const { return m_color; }
Q_SIGNALS:
    void held();
    void tapped();
    void dragged(const QPoint &gpos);
    void dropped(const QPoint &gpos);
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    QColor m_color = QColor(0, 0, 0);
    bool m_pressed = false;
    QPoint m_p0;
    bool m_dragging = false;
    QElapsedTimer m_since;
};

/// Top bar in Krita colours: the Actions wrench, search, gallery and adjustments on the left, the document in
/// the middle and the quick buttons on the right (port of topbar.TopBar).
class TopBar : public Panel
{
    Q_OBJECT
public:
    TopBar(Controller *c, QWidget *parent = nullptr);

    void syncTools(const QString &tool, bool eraser);
    void sync(KisDocument *doc, const QColor &color, bool animated);

    IconButton *actionsBtn, *searchBtn, *galleryBtn, *adjustBtn, *brushBtn, *eraserBtn, *clearBtn, *selectBtn,
        *transformBtn, *refBtn, *clapper, *layersBtn, *panelsBtn;
    ColorDot *colorBtn;
    QLabel *docLabel, *docInfo;
    QWidget *mid;
    void fillKritaMenu(QMenu *m, const QString &key);

Q_SIGNALS:
    void layersToggled(bool on);
    void timelineToggled(bool on);
    void panelsToggled(bool on);
    void colorClicked();
    void exitRequested();

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    IconButton *menuButton(const QIcon &icon, const QString &tip, std::function<void(QMenu *)> filler);
    void copyMenu(QMenu *target, QMenu *source);
    void fillAdjust(QMenu *m);
    void fillSelectionMenu(QMenu *m);
    void eraserClicked();
    void brushClicked();

    Controller *c;
    LongPress *m_brushHold;
    LongPress *m_eraserHold;
    bool m_erasing = false;
};

/// Clean canvas: the top bar is gone and this small button in the corner brings the panels back.
class CornerButton : public Panel
{
    Q_OBJECT
public:
    explicit CornerButton(QWidget *parent = nullptr);
    IconButton *btn;
Q_SIGNALS:
    void clicked();
};

/// A short message under the top bar ('brush · size · opacity', 'Cleared', ...), optionally with a button.
class BrushPill : public Panel
{
    Q_OBJECT
public:
    explicit BrushPill(QWidget *parent = nullptr);
    void flash(const QString &text, const QString &button = QString(), std::function<void()> callback = nullptr,
               int ms = 1400);
    QLabel *label;
    TextButton *button;
private:
    std::function<void()> m_cb;
    QTimer m_timer;
};

/// Icons at the screen edge for dockers that were dragged there (collapsed). Tap = open again.
class EdgeTabs : public QWidget
{
    Q_OBJECT
public:
    struct Item {
        QString key, title;
        QIcon icon;
    };
    explicit EdgeTabs(QWidget *parent = nullptr);
    void setTabs(const QList<Item> &items);
    int count() const { return m_keys.size(); }
Q_SIGNALS:
    void tabClicked(const QString &key);
private:
    QVBoxLayout *m_lay;
    QStringList m_keys;
    QList<IconButton *> m_tabs;
};

}

#endif
