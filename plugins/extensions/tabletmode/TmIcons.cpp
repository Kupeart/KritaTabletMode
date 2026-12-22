/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmIcons.h"
#include "TmTheme.h"

#include <QAction>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>

#include <KisMainWindow.h>
#include <KisPart.h>
#include <kactioncollection.h>
#include <kis_icon_utils.h>

namespace {

#include "TmIconMap.inc"

const QHash<QString, QString> &mapTable()
{
    static const QHash<QString, QString> h = [] {
        QHash<QString, QString> t;
        for (const auto &p : MAP) t.insert(QString::fromLatin1(p[0]), QString::fromLatin1(p[1]));
        return t;
    }();
    return h;
}

const QHash<QString, QString> &fallbackTable()
{
    static const QHash<QString, QString> h = [] {
        QHash<QString, QString> t;
        for (const auto &p : FALLBACK) t.insert(QString::fromLatin1(p[0]), QString::fromLatin1(p[1]));
        return t;
    }();
    return h;
}

QHash<QString, QIcon> &cache()
{
    static QHash<QString, QIcon> c;
    return c;
}

QPixmap svgPixmap(const QString &base, int size = 64)
{
    QFile f(QStringLiteral(":/tabletmode/icons/") + base);
    if (!f.open(QIODevice::ReadOnly)) return QPixmap();
    QByteArray data = f.readAll();
    const Tm::Theme &t = Tm::theme();
    const QByteArray col = t.text.name().toLatin1();
    if (base.startsWith("k_")) {
        if (t.dark) {
            data.replace("#373737", "#eff0f1").replace("#232629", "#eff0f1");
        }
    } else {
        data.replace("currentColor", col);
        if ((base.startsWith("m_") || base.startsWith("p_")) && !data.left(200).contains("fill=")) {
            const int i = data.indexOf("<svg ");
            if (i >= 0) data.insert(i + 5, "fill=\"" + col + "\" ");
        }
    }
    QSvgRenderer r(data);
    if (!r.isValid()) return QPixmap();
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    r.render(&p);
    p.end();
    return QPixmap::fromImage(img);
}

QIcon actionIcon(const QString &name)
{
    KisMainWindow *mw = KisPart::instance()->currentMainwindow();
    if (mw && mw->actionCollection()) {
        QAction *a = mw->actionCollection()->action(name);
        if (a && !a->icon().isNull()) return a->icon();
    }
    return KisIconUtils::loadIcon(name);
}

}

namespace Tm {

QIcon icon(const QString &key)
{
    auto it = cache().constFind(key);
    if (it != cache().constEnd()) return *it;

    QIcon ic;
    const QString src = mapTable().value(key);
    if (src.isEmpty()) {
        ic = actionIcon(key);
        if (ic.isNull() && fallbackTable().contains(key)) {
            const QPixmap pm = svgPixmap(QString("l_%1.svg").arg(fallbackTable().value(key)));
            if (!pm.isNull()) ic = QIcon(pm);
        }
    } else {
        const int colon = src.indexOf(':');
        const QString lib = src.left(colon);
        const QString name = src.mid(colon + 1);
        if (lib == "k") ic = KisIconUtils::loadIcon(name);
        if (ic.isNull()) {
            const QPixmap pm = svgPixmap(QString("%1_%2.svg").arg(lib, name));
            if (!pm.isNull()) ic = QIcon(pm);
        }
    }
    cache().insert(key, ic);
    return ic;
}

QPixmap iconFilePixmap(const QString &file, int size)
{
    return svgPixmap(file, size);
}

void clearIcons()
{
    cache().clear();
}

}
