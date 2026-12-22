/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_ICONS_H
#define TM_ICONS_H

#include <QIcon>
#include <QPixmap>
#include <QString>

/// Icons (port of icons.py): our picked SVG set (Lucide, Bootstrap, Material, Phosphor, Tabler, Krita),
/// tinted with the theme's text colour; a Krita action or Krita icon name also works.
namespace Tm {
QIcon icon(const QString &key);
/// One SVG of icons/ (a file name such as l_plus.svg), tinted like icon().
QPixmap iconFilePixmap(const QString &file, int size = 64);
void clearIcons();          ///< after a theme change
}

#endif
