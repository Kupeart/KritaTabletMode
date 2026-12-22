/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmWebRefs.h"

#include "TmTheme.h"

#include <QStringList>

#ifdef Q_OS_ANDROID
#include <QAndroidJniEnvironment>
#include <QAndroidJniObject>
#include <QtAndroid>
#else
#include <QDesktopServices>
#include <QUrl>
#endif

namespace Tm {
namespace WebRefs {

#ifdef Q_OS_ANDROID
static const char *const CLS = "org/krita/android/WebRefActivity";

static void clearJavaError()
{
    QAndroidJniEnvironment env;
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
}

bool available()
{
    return true;
}

bool online()
{
    const jboolean on = QAndroidJniObject::callStaticMethod<jboolean>(
        CLS, "isOnline", "(Landroid/content/Context;)Z", QtAndroid::androidContext().object());
    clearJavaError();
    return on;
}

QString dir()
{
    const QAndroidJniObject s = QAndroidJniObject::callStaticObjectMethod(
        CLS, "dir", "(Landroid/content/Context;)Ljava/lang/String;", QtAndroid::androidContext().object());
    clearJavaError();
    return s.isValid() ? s.toString() : QString();
}

int basketCount()
{
    const jint n = QAndroidJniObject::callStaticMethod<jint>(CLS, "basketCount", "(Landroid/content/Context;)I",
                                                             QtAndroid::androidContext().object());
    clearJavaError();
    return n;
}

void open(const QString &url)
{
    const Theme &T = theme();
    const QString colors = QStringList{T.bar.name(), T.panel.name(), T.chip.name(), T.text.name(), T.dim.name(),
                                       T.fill.name()}.join(',');
    QAndroidJniObject::callStaticMethod<void>(
        CLS, "open", "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;)V",
        QtAndroid::androidActivity().object(), QAndroidJniObject::fromString(url).object<jstring>(),
        QAndroidJniObject::fromString(colors).object<jstring>());
    clearJavaError();
}

#else

bool available()
{
    return false;
}

bool online()
{
    return true;
}

QString dir()
{
    return qEnvironmentVariable("TM_WEBREFS_DIR");
}

int basketCount()
{
    return 0;
}

void open(const QString &url)
{
    if (!url.isEmpty()) QDesktopServices::openUrl(QUrl(url));       // a source page: the normal web browser
}

#endif

}
}
