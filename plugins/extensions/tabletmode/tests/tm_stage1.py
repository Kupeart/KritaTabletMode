"""Stage 1 tests for the C++ Tablet Mode plugin. Runs inside a normally started Krita on a virtual screen
(see ~/persistent/run-tests.sh). Drives the plugin like a user: F9, a finger on the sliders, the mouse, a pen
with pressure on the canvas, the top bar's exit button. Finger / mouse / pen go through the plugin's test
bridge, which feeds them in at the window-system level like a real touch screen or pen."""
import time

from krita import Krita
from PyQt5.QtCore import Q_ARG, Q_RETURN_ARG, QEvent, QMetaObject, QObject, Qt
from PyQt5.QtTest import QTest
from PyQt5.QtWidgets import QApplication, QDockWidget, QScrollArea, QToolBar, QWidget

RESULTS = []
W, H = 800, 600


def check(name, ok, info=""):
    RESULTS.append((name, bool(ok)))
    print(("PASS  " if ok else "FAIL  ") + name + (("   [%s]" % info) if info != "" else ""), flush=True)


def wait(ms):
    end = time.time() + ms / 1000.0
    while time.time() < end:
        QApplication.processEvents()
        QApplication.sendPostedEvents(None, QEvent.DeferredDelete)
        time.sleep(0.01)


def by_class(root, cls):
    return [w for w in root.findChildren(QWidget) if w.metaObject().className() == cls]


def bridge(method, *args):
    b = QApplication.instance().findChild(QObject, "tmTestBridge")
    if b is None:
        raise RuntimeError("the plugin's test bridge is missing")
    qargs = []
    for a in args:
        if isinstance(a, str):
            qargs.append(Q_ARG(str, a))
        elif isinstance(a, float):
            qargs.append(Q_ARG(float, a))
        else:
            qargs.append(Q_ARG(int, a))
    ok = QMetaObject.invokeMethod(b, method, Qt.DirectConnection, Q_RETURN_ARG(bool), *qargs)
    wait(50)
    return ok


def layout_snapshot(q):
    return {
        "menubar": not q.menuBar().isHidden(),
        "statusbar": not q.statusBar().isHidden(),
        "docks": sorted(d.objectName() for d in q.findChildren(QDockWidget) if not d.isHidden()),
        "toolbars": sorted(t.objectName() for t in q.findChildren(QToolBar)
                           if t.parentWidget() is q and not t.isHidden()),
        "fullscreen": q.isFullScreen(),
    }


def painted(doc, node):
    """(count of painted pixels, set of painted rows) on a layer."""
    doc.waitForDone()
    wait(100)
    data = bytes(node.pixelData(0, 0, W, H))
    alpha = data[3::4]
    count, rows = 0, set()
    for i in range(len(alpha)):
        if alpha[i] != 0:
            count += 1
            rows.add(i // W)
    return count, rows


def __main__(args):
    k = Krita.instance()
    k.writeSetting("tablet_mode", "start_on", "false")     # the test switches the mode itself
    k.writeSetting("tablet_mode", "active", "false")
    k.writeSetting("tablet_mode", "fullscreen", "true")
    win = k.activeWindow() or (k.windows()[0] if k.windows() else k.openWindow())
    q = win.qwindow()
    q.showNormal()
    q.resize(1600, 1000)
    q.show()
    wait(1500)
    doc = k.createDocument(W, H, "stage1", "RGBA", "U8", "", 120.0)
    view = win.addView(doc)
    wait(1500)
    layer = doc.createNode("Ink", "paintlayer")
    doc.rootNode().addChildNode(layer, None)
    doc.setActiveNode(layer)
    k.action("KritaShape/KisToolBrush").trigger()
    wait(500)

    # ---------------------------------------------------------------- the action
    act = k.action("tablet_mode_toggle")
    check("action exists", act is not None)
    if act is None:
        return
    check("action is checkable", act.isCheckable())
    check("shortcut is F9", act.shortcut().toString() == "F9", act.shortcut().toString())
    settings_menu = next((a.menu() for a in q.menuBar().actions()
                          if a.menu() is not None and a.menu().objectName() == "settings"), None)
    check("listed in the Settings menu", settings_menu is not None and act in settings_menu.actions())

    before = layout_snapshot(q)
    check("normal layout has menus and dockers", before["menubar"] and len(before["docks"]) > 0, before)

    # ---------------------------------------------------------------- on, with the F9 key
    q.activateWindow()
    wait(300)
    QTest.keyClick(q, Qt.Key_F9)
    wait(800)
    check("F9 turns Tablet Mode on", act.isChecked())
    if not act.isChecked():
        act.setChecked(True)
        wait(800)
    on = layout_snapshot(q)
    check("menu bar hidden", not on["menubar"])
    check("status bar hidden", not on["statusbar"])
    check("all dockers hidden", on["docks"] == [], on["docks"])
    check("toolbars hidden", on["toolbars"] == [], on["toolbars"])
    check("full screen", on["fullscreen"])
    host = q.centralWidget()
    tops, strips = by_class(host, "Tm::TopBar"), by_class(host, "Tm::SideStrip")
    check("one top bar", len(tops) == 1)
    check("one side strip", len(strips) == 1)
    if not tops or not strips:
        return
    top, strip = tops[0], strips[0]
    hr = host.rect()
    check("top bar visible, across the top", top.isVisible() and top.y() < 20 and top.width() > hr.width() - 40,
          top.geometry())
    check("side strip visible, on the left, below the bar",
          strip.isVisible() and strip.x() < 20 and strip.y() > top.geometry().bottom(), strip.geometry())
    check("overlays inside the window", hr.contains(top.geometry()) and hr.contains(strip.geometry()))
    label = top.findChild(QWidget, "tmDocLabel").text()
    check("top bar shows the picture", "stage1" in label or "Not Saved" in label, label)
    info = top.findChild(QWidget, "tmDocInfo").text()
    check("top bar shows the size", "800 × 600" in info, info)

    # ---------------------------------------------------------------- Krita brings a docker back
    layers = next(d for d in q.findChildren(QDockWidget) if d.objectName() == "KisLayerBox")
    layers.show()
    wait(500)
    check("a docker Krita shows again is hidden again", layers.isHidden())

    # ---------------------------------------------------------------- finger on the size slider
    size_slider = strip.findChild(QWidget, "tmSizeSlider")
    view.setBrushSize(20.0)
    wait(400)
    s0 = view.brushSize()
    cx, cy = size_slider.width() // 2, size_slider.height() // 2
    ok = bridge("touchDrag", "tmSizeSlider", cx, cy, cx, cy - 60, 12)
    wait(300)
    s1 = view.brushSize()
    check("finger drag up on Size makes the brush bigger", ok and s1 > s0 + 1, "%.1f -> %.1f" % (s0, s1))
    bridge("touchDrag", "tmSizeSlider", cx, cy, cx, cy + 60, 12)
    wait(300)
    s2 = view.brushSize()
    check("finger drag down makes it smaller", s2 < s1 - 1, "%.1f -> %.1f" % (s1, s2))
    view.setBrushSize(7.0)
    wait(600)
    import math
    want = math.log(7.0) / math.log(1000.0)
    got = size_slider.property("value")
    check("Size slider follows a size set elsewhere in Krita", got is not None and abs(got - want) < 0.01,
          "slider %.3f, expected %.3f, text '%s'" % (got or -1, want, size_slider.property("text")))
    view.setPaintingOpacity(0.4)
    wait(600)
    got = strip.findChild(QWidget, "tmOpacitySlider").property("value")
    check("Opacity slider follows Krita", got is not None and abs(got - 0.4) < 0.01, got)

    # ---------------------------------------------------------------- mouse on the opacity slider
    op_slider = strip.findChild(QWidget, "tmOpacitySlider")
    view.setPaintingOpacity(1.0)
    wait(400)
    cx, cy = op_slider.width() // 2, op_slider.height() // 2
    bridge("mouseDrag", "tmOpacitySlider", cx, cy, cx, cy + 80, 10)
    wait(300)
    o1 = view.paintingOpacity()
    check("mouse drag down on Opacity lowers it", o1 < 0.95, "1.00 -> %.2f" % o1)
    view.setPaintingOpacity(1.0)
    view.setBrushSize(30.0)
    wait(400)

    # ---------------------------------------------------------------- pen on the canvas
    canvas = next((w for w in q.findChildren(QWidget)
                   if w.metaObject().className() in ("KisOpenGLCanvas2", "KisQPainterCanvas") and w.isVisible()),
                  None)
    check("canvas found", canvas is not None, canvas.metaObject().className() if canvas else "")
    if canvas is None:
        return
    cname = canvas.metaObject().className()
    n0, _ = painted(doc, layer)
    bridge("penStroke", cname, 0.30, 0.35, 0.70, 0.35, 0.15, 0, 0, 30)
    wait(500)
    n1, rows1 = painted(doc, layer)
    check("pen stroke paints while Tablet Mode is on", n1 > n0, "%d -> %d px" % (n0, n1))
    bridge("penStroke", cname, 0.30, 0.65, 0.70, 0.65, 1.0, 0, 0, 30)
    wait(500)
    n2, rows2 = painted(doc, layer)
    light, heavy = len(rows1), len(rows2 - rows1)
    check("harder pen pressure makes a thicker line", heavy > light, "light %d rows, heavy %d rows" % (light, heavy))

    bridge("mouseClick", "tmUndo", -1, -1)
    wait(800)
    n3, _ = painted(doc, layer)
    check("Undo button removes the last stroke", n3 == n1, "%d -> %d px (expected %d)" % (n2, n3, n1))
    bridge("touchTap", "tmRedo", 10, 10)
    wait(800)
    n4, _ = painted(doc, layer)
    check("Redo button (finger tap) brings it back", n4 == n2, "%d px (expected %d)" % (n4, n2))

    # ---------------------------------------------------------------- off with the exit button
    before_exit = [b.objectName() for b in q.findChildren(QWidget) if b.metaObject().className() == "KoToolBoxButton"
                   and b.isChecked()]
    print("note tool before exit: %s" % before_exit, flush=True)
    # the exit button lives in the Actions panel (top bar, first button), like in the Python plugin
    bridge("touchTap", "tmActionsBtn", 10, 10)
    wait(800)
    exit_btn = next((w for w in host.findChildren(QWidget, "tmActExit") if w.isVisible()), None)
    check("Actions panel shows the exit button", exit_btn is not None)
    if exit_btn is not None:
        area = exit_btn.parentWidget()
        while area is not None and not isinstance(area, QScrollArea):
            area = area.parentWidget()
        if area is not None:
            area.ensureWidgetVisible(exit_btn)
            wait(300)
    bridge("touchTap", "tmActExit", 10, 10)
    wait(1500)
    check("exit button (finger tap) turns Tablet Mode off", not act.isChecked())
    after = layout_snapshot(q)
    check("menus back", after["menubar"])
    check("status bar as before", after["statusbar"] == before["statusbar"])
    check("same dockers as before", after["docks"] == before["docks"],
          "before %s after %s" % (before["docks"], after["docks"]))
    check("same toolbars as before", after["toolbars"] == before["toolbars"])
    check("full screen ended", after["fullscreen"] == before["fullscreen"])
    check("overlays removed", not by_class(host, "Tm::TopBar") and not by_class(host, "Tm::SideStrip"))
    n5, _ = painted(doc, layer)
    bridge("penStroke", cname, 0.30, 0.50, 0.70, 0.50, 0.6, 0, 0, 20)
    wait(500)
    n6, _ = painted(doc, layer)
    tb = [b.objectName() for b in q.findChildren(QWidget) if b.metaObject().className() == "KoToolBoxButton"
          and b.isChecked()]
    st = "tool %s, eraser %s, brush %s, size %.1f, opacity %.2f, layer %s, canvas visible %s" % (
        k.action("KritaShape/KisToolBrush").isChecked(), k.action("erase_action").isChecked(),
        view.currentBrushPreset().name() if view.currentBrushPreset() else None, view.brushSize(),
        view.paintingOpacity(), doc.activeNode().name() if doc.activeNode() else None, canvas.isVisible())
    cv = view.canvas()
    st = "%s %s; zoom %.3f rot %.1f mirror %s canvas %dx%d" % (tb, st, cv.zoomLevel(), cv.rotation(), cv.mirror(),
                                                         canvas.width(), canvas.height())
    st += "; alphaLock %s locked %s visible %s layerOp %s blend %s fg %s" % (
        layer.alphaLocked(), layer.locked(), layer.visible(), layer.opacity(), view.currentBlendingMode(),
        view.foregroundColor().colorForCanvas(view.canvas()).name())
    pop, modal, grab = QApplication.activePopupWidget(), QApplication.activeModalWidget(), QWidget.mouseGrabber()
    st += "; popup %s modal %s grabber %s" % (pop and pop.metaObject().className(), modal and modal.metaObject().className(),
                                             grab and grab.metaObject().className())
    check("pen still paints after leaving Tablet Mode", n6 > n5, "%d -> %d px; %s" % (n5, n6, st))

    # ---------------------------------------------------------------- F9 off, then many on / off rounds
    act.setChecked(True)
    wait(600)
    q.activateWindow()
    QTest.keyClick(q, Qt.Key_F9)
    wait(800)
    check("F9 turns Tablet Mode off", not act.isChecked())
    act.setChecked(False)
    wait(300)
    for i in range(5):
        act.setChecked(True)
        wait(250)
        act.setChecked(False)
        wait(250)
    wait(1300)
    again = layout_snapshot(q)
    check("5 quick on/off rounds: layout still the same", again == before, again)
    check("5 quick on/off rounds: no overlays left", not by_class(host, "Tm::TopBar"))
    check("setting 'active' is off after leaving", k.readSetting("tablet_mode", "active", "") == "false")

    # ---------------------------------------------------------------- start_on: a new window starts in Tablet Mode
    k.writeSetting("tablet_mode", "start_on", "true")
    win2 = k.openWindow()
    q2 = win2.qwindow()
    q2.show()
    wait(2500)
    check("start_on: a new window opens in Tablet Mode", len(by_class(q2.centralWidget(), "Tm::TopBar")) == 1
          and q2.menuBar().isHidden())
    check("the first window is not affected", not by_class(host, "Tm::TopBar") and not q.menuBar().isHidden())
    k.writeSetting("tablet_mode", "start_on", "false")
    check("setting 'active' is on while a window is in Tablet Mode", k.readSetting("tablet_mode", "active", "") == "true")
    q2.close()
    wait(1500)
    check("closing a window in Tablet Mode leaves the mode first (saved layout stays normal)",
          k.readSetting("tablet_mode", "active", "") == "false")
    check("the other window still works after that", q.isVisible() and not q.menuBar().isHidden())

    passed = sum(1 for _, ok in RESULTS if ok)
    print("\nRESULT: %d of %d passed" % (passed, len(RESULTS)), flush=True)
