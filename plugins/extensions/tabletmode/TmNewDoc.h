/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_NEWDOC_H
#define TM_NEWDOC_H

#include <QHash>
#include <QToolButton>

#include "TmTheme.h"

class QGridLayout;
class KisDocument;

/// New canvas (port of newdoc.py): tiles of ready sizes and a "Custom" tile. Each tile shows the page's
/// shape. Tap a tile = a new picture at once (a white background and an empty paint layer on top;
/// "Transparent" leaves the background out). Animation tiles also set the frame rate and length.
namespace Tm {

class Controller;

struct CanvasPreset {
    QString name;
    int w, h, dpi, fps, frames;     ///< w 0 = the screen; fps 0 = still picture
};
const QList<CanvasPreset> &canvasPresets();
QSize screenPixels();

class CanvasTile : public QToolButton
{
    Q_OBJECT
public:
    CanvasTile(const QString &name, int w, int h, const QString &sub, QWidget *parent = nullptr);
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    QString m_name, m_sub;
    int m_w, m_h;
};

class NewDocPanel : public Panel
{
    Q_OBJECT
public:
    NewDocPanel(Controller *c, QWidget *parent = nullptr);
    void build();
    void open();
    QString unit() const;
    qreal toUnit(int px, const QString &u = QString()) const;
    int fromUnit(qreal v, const QString &u = QString()) const;
    KisDocument *create(int w, int h, int dpi, int fps = 0, int frames = 0);

    bool landscape;
    bool transparent;
    int customW, customH, customDpi, customFps = 0, customFrames = 48;
    TextButton *orient, *bg;
    TextButton *cw, *ch, *cd, *ca;
    QWidget *customBox;

Q_SIGNALS:
    void created();

private:
    QSize sizesFor(int w, int h) const;
    void showCustom();
    void setUnit(const QString &u);
    QString fmt(int px) const;
    void customLabels();
    void type(const QString &key, const QString &title, int lo, int hi);
    void center();

    Controller *c;
    QGridLayout *m_grid;
    QHash<QString, TextButton *> m_units;
};

}

#endif
