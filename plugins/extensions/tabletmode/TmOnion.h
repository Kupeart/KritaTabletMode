/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_ONION_H
#define TM_ONION_H

#include <QHash>
#include <QImage>
#include <QPoint>
#include <QWidget>

#include <kis_types.h>
#include <kis_node.h>

#include "TmTlBridge.h"

class KisImage;

/// Our own onion skin (port of onion.py): ghosts of the neighbouring drawings of the active layer, drawn
/// over the canvas. Krita's own onion skin vanishes when the current frame is opaque (white paper); here
/// every ghost is made from the drawn lines only (white becomes see-through), tinted for before and after.
/// Counted in drawings (keyframes), from the drawing that is on screen. paintEvent only copies one ready
/// picture; it is made again only when the drawing, zoom or pan changed. Hidden while the animation plays.
namespace Tm {

class Controller;

class OnionOverlay : public QWidget
{
    Q_OBJECT
public:
    OnionOverlay(Controller *c, QWidget *parent);

    void setOn(bool on);
    void changed();            ///< drawings or keyframes changed from outside the canvas (undo, moves)
    void edited();             ///< a stroke (or Clear) changed the drawing on screen
    void optionsChanged();
    void setPlaying(bool playing);
    void follow();             ///< from the tick: show, hide, or make the picture again
    void lowerUnderBars();

    /// (active key, before keys nearest first, after keys nearest first)
    void neighbours(KisNodeSP node, KisImageSP image, const Tl::OnionOptions &opts, int *act,
                    QList<int> *before, QList<int> *after);

    bool on = false;
    bool playing = false;
    int gen = 0;

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    QList<int> keys(KisNodeSP node, KisImageSP image);
    static int activeKey(const QList<int> &keys, int cur);
    QImage ghost(KisNodeSP node, KisImageSP image, int t, const QColor &color);
    Tl::OnionOptions options();
    QWidget *canvasWidget() const;
    bool transform(QTransform *out) const;
    bool compose(KisImageSP image, KisNodeSP node, QWidget *cv);

    Controller *c;
    struct Ghost {
        QImage img;
        QRgb color;
    };
    QHash<QString, Ghost> m_ghosts;     ///< "node id|frame"
    QList<int> m_keys;
    QString m_keysOf;
    bool m_keysOfSet = false;
    int m_keysAt = -1;
    Tl::OnionOptions m_opts;
    int m_optsAge = 0;
    QImage m_comp;
    QPoint m_compAt;
    QString m_compSig;
};

}

#endif
