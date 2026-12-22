/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_PREVIEWS_H
#define TM_PREVIEWS_H

#include <QHash>
#include <QImage>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include <functional>

#include <kis_types.h>
#include <kis_paintop_preset.h>

class KoCanvasResourceProvider;

namespace Tm {

class Controller;

/// Brush stroke previews painted by Krita's own brush engine (port of previews.py). The Python plugin
/// swapped the user's brush for a moment and painted on a hidden document; here each preset paints an S
/// curve on a private KisImage through FreehandStrokeStrategy (like Krita's brush editor preview), so the
/// user's brush, colour and modes are never touched. Results are cached as PNG files with the same names
/// as the Python plugin used, so the cache carries over.
class PreviewMaker : public QObject
{
    Q_OBJECT
public:
    static const int W = 480;
    static const int H = 88;
    static const int VERSION = 2;          ///< bump to repaint every cached preview

    PreviewMaker(Controller *c, QObject *parent = nullptr);
    ~PreviewMaker() override;

    /// The stroke for a brush, or a null pixmap while it is not painted yet (it gets queued).
    QPixmap get(const QString &name);
    /// True when this brush has no stroke to show (it cannot paint a line).
    bool failed(const QString &name) const;
    int pending() const { return m_queue.size(); }
    void forget();          ///< paint everything again
    void stale();           ///< read the preset checksums again, so edited brushes get a new preview
    void stop();

    /// Paint one preset now (also used by the tests). A null image when it paints nothing.
    QImage render(KisPaintOpPresetSP preset);

    bool painting = false;
    std::function<bool()> busy = [] { return false; };   ///< the library says when to wait (scrolling)

Q_SIGNALS:
    void ready(const QString &name);

private:
    void readBad();
    QString path(const QString &name);
    void step();
    QImage stroke(KisPaintOpPresetSP preset, bool withBase);

    Controller *c;
    QString m_dir;
    QString m_why;            ///< why the last stroke came out empty (for the log)
    QHash<QString, QPixmap> m_pix;         ///< name -> pixmap; a null pixmap = cannot be previewed
    QStringList m_queue;
    QHash<QString, QString> m_md5;
    bool m_md5Read = false;
    QSet<QString> m_bad;
    QTimer m_timer;
    KisImageSP m_image;
    KisPaintLayerSP m_layer;
    KoCanvasResourceProvider *m_res = nullptr;
};

}

#endif
