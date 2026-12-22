/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_WEBREFS_H
#define TM_WEBREFS_H

#include <QString>

/// "From web" references: the built-in browser is an Android activity (packaging/android/apk/src/org/krita/android/
/// WebRefActivity.java). It collects pictures into a basket; Apply writes <dir>/applied.json (a list of
/// {file, url, image, page, title}), which the reference window reads when Krita is in front again.
/// On the desktop there is no browser: dir() is $TM_WEBREFS_DIR (used by the tests) or empty.
namespace Tm {
namespace WebRefs {

bool available();                       ///< the built-in browser exists (Android only)
bool online();                          ///< there is an internet connection
QString dir();                          ///< folder shared with the browser; empty = none
int basketCount();                      ///< pictures collected but not applied yet
void open(const QString &url = QString());    ///< opens the browser (url empty = the last page)

}
}

#endif
