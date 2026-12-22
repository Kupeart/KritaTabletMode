"""Stage 3 tests for the C++ Tablet Mode plugin (the full port): every panel opens from its own button, Krita's
dialogs get the tablet look and the number pad, a new canvas and the gallery work, an animated picture gets the
timeline, and leaving the mode puts everything back. Runs like tm_stage1 (see ~/persistent/run-tests.sh)."""
import os
import shutil
import traceback

from tm_stage1 import (QApplication, QDockWidget, QEvent, QScrollArea, QTest, QWidget, Qt, RESULTS, W, H, Krita,
                       bridge, by_class, check, layout_snapshot, painted, wait)
from PyQt5.QtCore import QPoint, QTimer
from PyQt5.QtWidgets import QAbstractSpinBox, QDialog, QLineEdit, QSpinBox, QDoubleSpinBox, QToolButton

GALLERY = "/tmp/tm-test-gallery"


def shown(host, name):
    return next((w for w in host.findChildren(QWidget, name) if w.isVisible()), None)


def named(host, prop):
    return next((w for w in host.findChildren(QWidget) if w.property("tmName") == prop and w.isVisible()), None)


def tap(name, how="mouse"):
    if how == "touch":
        return bridge("touchTap", name, 10, 10)
    return bridge("mouseClick", name, -1, -1)


def action_row(host, text):
    """A row of the Actions panel by its text (they have no names): it gets a name for the test bridge."""
    panel = shown(host, "tmActions")
    if panel is None:
        return None
    for b in panel.findChildren(QToolButton):
        if b.isVisible() and b.text().strip().startswith(text):
            area = b.parentWidget()
            while area is not None and not isinstance(area, QScrollArea):
                area = area.parentWidget()
            if area is not None:
                area.ensureWidgetVisible(b)
                wait(200)
            b.setObjectName("tmTestRow")
            return b
    return None


def run_action(host, tab, text):
    if shown(host, "tmActions") is None:
        tap("tmActionsBtn")
        wait(600)
    tap("tmActionsTab_" + tab)
    wait(400)
    row = action_row(host, text)
    if row is None:
        return False
    tap("tmTestRow")
    wait(900)
    return True


def section(name, fn):
    try:
        fn()
    except Exception:
        check(name + " (no Python error)", False, traceback.format_exc().strip().splitlines()[-1])
        traceback.print_exc()


def __main__(args):
    k = Krita.instance()
    shutil.rmtree(GALLERY, ignore_errors=True)
    os.makedirs(GALLERY)
    for key, value in (("start_on", "false"), ("active", "false"), ("fullscreen", "true"), ("gallery_dir", GALLERY),
                       ("gallery_start", "false"), ("info_toasts", "false")):
        k.writeSetting("tablet_mode", key, value)
    win = k.activeWindow() or k.windows()[0]
    q = win.qwindow()
    q.showNormal()
    q.resize(1600, 1000)
    q.show()
    wait(1500)
    doc = k.createDocument(W, H, "stage3", "RGBA", "U8", "", 120.0)
    view = win.addView(doc)
    wait(1500)
    layer = doc.createNode("Ink", "paintlayer")
    doc.rootNode().addChildNode(layer, None)
    doc.setActiveNode(layer)
    k.action("KritaShape/KisToolBrush").trigger()
    view.setBrushSize(12.0)
    wait(500)
    before = layout_snapshot(q)
    act = k.action("tablet_mode_toggle")
    act.setChecked(True)
    wait(1500)
    host = q.centralWidget()
    check("Tablet Mode on", act.isChecked() and q.menuBar().isHidden())

    # ---------------------------------------------------------------- every panel is built
    def built():
        names = ["tmLayers", "tmWheel", "tmPuck", "tmLibrary", "tmTimeline", "tmFlipBox", "tmReference",
                 "tmDockPicker", "tmSettings", "tmActions", "tmDPad", "tmNumberPad", "tmGallery", "tmNewDoc",
                 "tmBrushEditor", "tmActionRow", "tmTools"]
        missing = [n for n in names if not host.findChildren(QWidget, n)]
        check("all panels are built", not missing, "missing %s" % missing if missing else len(names))
        bare = [w.objectName() for w in host.findChildren(QWidget) if w.inherits("Tm::Panel") and not w.property("tmPanel")]
        check("every panel keeps the panel style", not bare, bare)
    section("panels built", built)

    # ---------------------------------------------------------------- layers
    def layers():
        tap("tmLayersBtn")
        wait(800)
        panel = shown(host, "tmLayers")
        check("Layers button opens the layers panel", panel is not None)
        if panel is not None:
            texts = [w.property("text") or "" for w in panel.findChildren(QWidget)] + \
                    [getattr(w, "text", lambda: "")() for w in panel.findChildren(QWidget) if hasattr(w, "text")]
            lst = shown(host, "tmLayerList")
            check("layers panel lists the picture's layers", lst is not None and lst.height() > 20,
                  lst.geometry() if lst else None)
        tap("tmLayersBtn")
        wait(600)
        check("Layers button closes it again", shown(host, "tmLayers") is None)
    section("layers", layers)

    # ---------------------------------------------------------------- brush library
    def library():
        tap("tmBrushBtn")
        wait(500)
        if shown(host, "tmLibrary") is None:
            tap("tmBrushBtn")              # first tap picks the brush tool, a second opens the brushes
            wait(1200)
        lib = shown(host, "tmLibrary")
        check("Brush button opens the brush library", lib is not None)
        lst = shown(host, "tmLibraryList")
        rows = lst.model().rowCount() if lst is not None and lst.model() is not None else 0
        check("brush library lists brushes", rows > 0, rows)
        if lib is not None:
            tap("tmLibraryClose")
            wait(600)
        check("library closes", shown(host, "tmLibrary") is None)
    section("library", library)

    # ---------------------------------------------------------------- colour window
    def colour():
        tap("tmColorBtn")
        wait(800)
        check("colour button opens the colour window", named(host, "tmColorPanel") is not None)
        tap("tmColorBtn")
        wait(500)
        check("colour button closes it", named(host, "tmColorPanel") is None)
    section("colour", colour)

    # ---------------------------------------------------------------- reference window
    def reference():
        tap("tmRefBtn")
        wait(700)
        check("reference button opens the reference window", shown(host, "tmReference") is not None)
        tap("tmRefBtn")
        wait(500)
        check("reference button closes it", shown(host, "tmReference") is None)
    section("reference", reference)

    # ---------------------------------------------------------------- references: kept in the picture, web basket
    def webrefs():
        import json
        from PyQt5.QtCore import QMetaObject, Q_RETURN_ARG
        from PyQt5.QtGui import QColor, QImage
        from PyQt5.QtWidgets import QMenu
        ref = host.findChild(QWidget, "tmReference")
        check("reference window exists", ref is not None)
        if ref is None:
            return

        def state():
            return json.loads(QMetaObject.invokeMethod(ref, "state", Qt.DirectConnection, Q_RETURN_ARG(str)))

        d = "/tmp/tm-webrefs"
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d + "/basket")
        os.environ["TM_WEBREFS_DIR"] = d
        k.writeSetting("tablet_mode", "one_picture", "false")    # keep the main test picture open meanwhile
        doc2 = k.createDocument(600, 400, "refs2", "RGBA", "U8", "", 120.0)
        v2 = win.addView(doc2)
        wait(1500)
        check("a fresh picture has an empty reference board", state()["items"] == [], state())
        entries = []
        for i, (w, h, col) in enumerate(((400, 300, "red"), (3000, 1500, "green"), (300, 500, "blue"))):
            img = QImage(w, h, QImage.Format_RGB32)
            img.fill(QColor(col))
            f = "%s/basket/ref-%d" % (d, i)
            img.save(f, "PNG")
            entries.append({"file": f, "url": "https://img.example/%d.png" % i, "image": "https://img.example/%d.png" % i,
                            "page": "https://site.example/pin/%d" % i, "title": "t"})
        with open(d + "/applied.json", "w") as fh:
            json.dump(entries, fh)
        wait(2600)                      # the window looks for applied pictures every 2 s
        st = state()
        its = st["items"]
        check("pictures applied in the browser come into the reference window", len(its) == 3, len(its))
        check("the reference window opens for them", ref.isVisible())
        check("the hand-over file and the downloaded files are cleaned up",
              not os.path.exists(d + "/applied.json") and os.listdir(d + "/basket") == [], os.listdir(d + "/basket"))
        check("a big picture is kept at most 2048 px", any(it["pw"] == 2048 and it["ph"] == 1024 for it in its), its)
        check("each picture keeps its source page", sorted(it["src"] for it in its) ==
              ["https://site.example/pin/%d" % i for i in range(3)], [it["src"] for it in its])

        def overlap(a, b):
            return a["x"] < b["x"] + b["w"] - 1 and b["x"] < a["x"] + a["w"] - 1 and \
                   a["y"] < b["y"] + b["h"] - 1 and b["y"] < a["y"] + a["h"] - 1
        check("applied pictures are laid out in a grid (no overlaps)",
              not any(overlap(its[i], its[j]) for i in range(3) for j in range(i + 1, 3)), its)
        check("... inside the visible board", all(it["x"] >= -1 and it["y"] >= -1 and it["x"] + it["w"] <= st["bw"] + 1
                                                  and it["y"] + it["h"] <= st["bh"] + 1 for it in its), st)
        check("the board is stored inside the picture", st["stored"] is True)
        check("adding references marks the picture as changed", doc2.modified())

        # the + menu: from device; the source of the selected picture
        first = its[0]
        bridge("mouseClick", "tmRefBoard", int(first["x"] + first["w"] / 2), int(first["y"] + first["h"] / 2))
        wait(300)
        tap("tmRefAdd")
        wait(600)
        menu = QApplication.activePopupWidget()
        texts = [a.text() for a in menu.actions()] if isinstance(menu, QMenu) else []
        check("+ opens a menu with From device", any(t.startswith("From device") for t in texts), texts)
        check("... and the source page of the selected web picture", "Open the source page" in texts, texts)
        check("... no From web on the desktop (it needs the tablet's browser)",
              not any(t.startswith("From web") for t in texts), texts)
        if isinstance(menu, QMenu):
            menu.close()
            wait(300)

        # fingers only move / zoom / turn the view; the pen works the pictures (user 12-22)
        st0 = state()
        a0, b0 = st0["items"][0], st0["items"][1]
        cx, cy = int(a0["x"] + a0["w"] / 2), int(a0["y"] + a0["h"] / 2)
        bridge("touchDrag", "tmRefBoard", cx, cy, cx + 60, cy + 30, 12)
        wait(300)
        st1 = state()
        a1, b1 = st1["items"][0], st1["items"][1]
        check("a finger on a picture moves the whole view, not the picture",
              abs((a1["x"] - a0["x"]) - 60) < 3 and abs((b1["x"] - b0["x"]) - 60) < 3 and abs(a1["w"] - a0["w"]) < 1,
              str((a0, a1, b0, b1)))
        bw, bh = st1["bw"], st1["bh"]
        bridge("touchTwist", "tmRefBoard", bw // 2, bh // 2, 80, 40.0, 1.5, 16)
        wait(300)
        st2 = state()
        check("two fingers turn and zoom the view", abs(st2["rot"] - 40) < 3 and abs(st2["zoom"] / st1["zoom"] - 1.5) < 0.1,
              str((st2["rot"], st2["zoom"])))
        check("... the pictures keep their own size and turn", all(
            abs(st2["items"][i]["pw"] - st1["items"][i]["pw"]) == 0 for i in range(3)))
        bridge("touchTwist", "tmRefBoard", bw // 2, bh // 2, 80, -39.0, 1.0 / 1.5, 16)
        wait(300)
        st3 = state()
        check("turned back near straight, the view snaps straight", st3["rot"] == 0, str(st3["rot"]))
        p0 = st3["items"]
        tgt = p0[-1]
        fx, fy = (tgt["x"] + tgt["w"] / 2) / bw, (tgt["y"] + tgt["h"] / 2) / bh
        bridge("penStroke", "tmRefBoard", fx, fy, fx + 40.0 / bw, fy, 0.6, 0, 0, 10)
        wait(400)
        p1 = state()["items"]
        moved = [i for i in range(3) if abs(p1[i]["x"] - p0[i]["x"]) > 20]
        check("the pen moves the picture it touches, only that one", len(moved) == 1, str((p0, p1)))
        its = p1

        # saved into the .kra and back
        path = "/tmp/tm-refs.kra"
        if os.path.exists(path):
            os.remove(path)
        doc2.setBatchmode(True)
        ok = doc2.saveAs(path)
        wait(1500)
        doc2.close()
        wait(1500)
        check("the main picture shows its own (empty) board again", state()["items"] == [], state())
        doc3 = k.openDocument(path)
        check("the saved picture opens again", ok and doc3 is not None)
        if doc3 is not None:
            win.addView(doc3)
            wait(2000)
            its3 = state()["items"]
            check("its references come back from the .kra", len(its3) == 3, len(its3))
            check("... with their places and source pages",
                  sorted((round(a["x"]), round(a["y"]), a["src"]) for a in its3) ==
                  sorted((round(a["x"]), round(a["y"]), a["src"]) for a in its), str((its, its3)))
            doc3.close()
            wait(1500)
        os.environ.pop("TM_WEBREFS_DIR", None)
        ad = k.activeDocument()
        print("note  after closing the test pictures: active document %s, views %d" %
              (ad.name() if ad else None, len(win.views())))
        k.writeSetting("tablet_mode", "one_picture", "true")
        view.setVisible()                   # back to the main test picture for the next sections
        k.setActiveDocument(doc)
        wait(1000)
        if ref.isVisible():
            tap("tmRefBtn")
            wait(500)
    section("web references", webrefs)

    # ---------------------------------------------------------------- tool column
    def tools():
        was = shown(host, "tmTools") is not None
        tap("tmToolsSwitch")
        wait(700)
        check("tools switch shows / hides the tool column", (shown(host, "tmTools") is not None) != was)
        if shown(host, "tmTools") is None:
            tap("tmToolsSwitch")
            wait(500)
        groups = [w for w in host.findChildren(QWidget) if w.objectName().startswith("tmToolGroup_") and w.isVisible()]
        check("tool column has tool groups", len(groups) >= 4, len(groups))
    section("tools", tools)

    # ---------------------------------------------------------------- settings, dockers
    def settings():
        ok = run_action(host, "settings", "Tablet Mode settings")
        check("Actions > Settings opens the settings panel", ok and shown(host, "tmSettings") is not None)
        st = shown(host, "tmSettings")
        if st is not None:
            # every row fits the panel: a long check-box text once made the page wider (cut off on Android)
            areas = [a for a in st.findChildren(QScrollArea) if a.isVisible() and a.widget() is not None]
            wide = [(a.widget().width(), a.viewport().width()) for a in areas if a.widget().width() > a.viewport().width() + 1]
            check("settings page fits the panel width", areas and not wide, str(wide))
            box, text = shown(host, "tmSetBox_performance"), shown(host, "tmSetText_performance")
            if box is not None and text is not None:
                for a in areas:
                    a.ensureWidgetVisible(text)
                wait(200)
                before = box.isChecked()
                tap("tmSetText_performance")
                wait(300)
                flipped = box.isChecked() != before
                tap("tmSetText_performance")
                wait(300)
                check("a tap on a setting's text ticks its box (and again unticks it)",
                      flipped and box.isChecked() == before)
            else:
                check("a tap on a setting's text ticks its box (and again unticks it)", False, "row not found")
            st.hide()
            wait(300)
        ok = run_action(host, "settings", "Panels")
        picker = shown(host, "tmDockPicker")
        check("Actions > Panels opens the docker picker", ok and picker is not None)
        if picker is not None:
            tiles = [w for w in picker.findChildren(QWidget) if w.objectName().startswith("tmPick_")]
            check("docker picker lists Krita's dockers", len(tiles) >= 5, len(tiles))
            picker.hide()
            wait(300)
    section("settings", settings)

    # ---------------------------------------------------------------- a Krita dialog in the tablet look
    def dialog():
        seen = {}

        def look():
            d = QApplication.activeModalWidget()
            seen["dialog"] = d is not None
            if d is None:
                return
            seen["class"] = d.metaObject().className()
            seen["frameless"] = bool(int(d.windowFlags()) & int(Qt.FramelessWindowHint))
            seen["header"] = len(d.findChildren(QWidget, "tmHeader")) > 0
            spins = [s for s in d.findChildren(QAbstractSpinBox) if s.isVisible()
                     and isinstance(s, (QSpinBox, QDoubleSpinBox)) and s.property("tmStep") in (True, "true")]
            seen["steppers"] = len(spins)
            if spins:
                s = spins[0]
                edit = s.findChild(QLineEdit)
                QTest.mouseClick(edit, Qt.LeftButton, Qt.NoModifier, edit.mapFrom(s, QPoint(s.width() // 2, s.height() // 2)))
                wait(500)
                pad = next((w for w in QApplication.topLevelWidgets()
                            if w.metaObject().className() == "Tm::DialogPad" and w.isVisible()), None)
                seen["pad"] = pad is not None
                if pad is not None:
                    pad.close()
                    wait(200)
            d.reject()

        QTimer.singleShot(1500, look)
        k.action("imagesize").trigger()       # modal: returns when look() closed it
        wait(500)
        check("Krita's Image Size dialog opens", seen.get("dialog"), seen.get("class"))
        check("dialog has no desktop frame", seen.get("frameless"))
        check("dialog has the tablet header (grip, title, close)", seen.get("header"))
        check("number fields get [-] value [+]", seen.get("steppers", 0) > 0, seen.get("steppers"))
        check("tap on a number opens the number pad", seen.get("pad"))
    section("dialog", dialog)

    # ---------------------------------------------------------------- animation: timeline
    def animation():
        doc.setActiveNode(layer)
        k.action("add_blank_frame").trigger()
        wait(400)
        doc.setCurrentTime(3)
        wait(300)
        k.action("add_blank_frame").trigger()
        wait(2500)
        check("an animated picture gets the timeline", shown(host, "tmTimeline") is not None
              and shown(host, "tmFlipBox") is not None)
        strip = shown(host, "tmFrameStrip")
        check("timeline shows the frames", strip is not None and strip.width() > 100)
        doc.setCurrentTime(0)
        wait(300)
    section("animation", animation)

    # ---------------------------------------------------------------- eraser: own brush and size (12-22)
    def eraser():
        canvas = next((w for w in q.findChildren(QWidget)
                       if w.metaObject().className() == "KisOpenGLCanvas2" and w.isVisible()), None)
        Krita.instance().writeSetting("tablet_mode", "eraser_preset", "")
        view = k.activeWindow().activeView()
        erase = k.action("erase_action")
        if erase.isChecked():
            erase.trigger()
        paint = view.currentBrushPreset().name()
        view.setBrushSize(30.0)
        wait(200)
        tap("tmEraserBtn")
        wait(500)
        ename = view.currentBrushPreset().name()
        check("the eraser starts with an eraser brush of its own", erase.isChecked() and ename != paint
              and "eraser" in ename.lower(), str((paint, ename)))
        view.setBrushSize(77.0)
        wait(200)
        tap("tmEraserBtn")
        wait(500)
        check("back to the pen: its brush and size", not erase.isChecked()
              and view.currentBrushPreset().name() == paint and abs(view.brushSize() - 30.0) < 0.6,
              str((view.currentBrushPreset().name(), view.brushSize())))
        tap("tmEraserBtn")
        wait(500)
        check("the eraser again: its own brush and size", erase.isChecked()
              and view.currentBrushPreset().name() == ename and abs(view.brushSize() - 77.0) < 0.6,
              str((view.currentBrushPreset().name(), view.brushSize())))
        # long press on the Eraser opens all the brushes; a brush picked there erases (user 12-22 evening)
        eb = shown(host, "tmEraserBtn")
        QTest.mousePress(eb, Qt.LeftButton, Qt.NoModifier, QPoint(10, 10))
        wait(900)
        QTest.mouseRelease(eb, Qt.LeftButton, Qt.NoModifier, QPoint(10, 10))
        wait(600)
        lib = shown(host, "tmLibrary")
        check("long press on the Eraser opens the brushes, still erasing", lib is not None and erase.isChecked(),
              str((lib is not None, erase.isChecked(), view.currentBrushPreset().name())))
        lv = shown(host, "tmLibraryList")
        if lv is not None:
            m = lv.model()
            pick = None
            for r in range(m.rowCount()):
                nm = str(m.index(r, 0).data(Qt.DisplayRole) or "")
                if nm and "eras" not in nm.lower() and nm != ename:
                    pick = r
                    break
            if pick is not None:
                idx = m.index(pick, 0)
                lv.scrollTo(idx)
                wait(300)
                rect = lv.visualRect(idx)
                QTest.mouseClick(lv.viewport(), Qt.LeftButton, Qt.NoModifier, rect.center())
                wait(900)
                picked = view.currentBrushPreset().name()
                check("a brush picked from the long press erases with it", erase.isChecked() and picked != ename,
                      str((picked, erase.isChecked())))
                tap("tmEraserBtn")
                wait(500)
                tap("tmEraserBtn")
                wait(500)
                check("the eraser keeps that brush", erase.isChecked() and view.currentBrushPreset().name() == picked,
                      str((view.currentBrushPreset().name(), erase.isChecked())))
        if shown(host, "tmLibrary") is not None:
            tap("tmLibraryClose")
            wait(400)
        # a new picture starts as 'mouse': the first pen stroke used to load the pen's last brush and end erasing
        extra = k.createDocument(400, 300, "penswitch", "RGBA", "U8", "", 120.0)
        Krita.instance().writeSetting("tablet_mode", "one_picture", "false")
        v2 = k.activeWindow().addView(extra)
        wait(1500)
        erase2 = k.action("erase_action")
        if not erase2.isChecked():
            tap("tmEraserBtn")
            wait(500)
        before = (v2.currentBrushPreset().name(), erase2.isChecked())
        c2 = next((w for w in q.findChildren(QWidget)
                   if w.metaObject().className() == "KisOpenGLCanvas2" and w.isVisible()), None)
        bridge("penStroke", c2.metaObject().className(), 0.3, 0.5, 0.6, 0.5, 0.8, 0, 0, 10)
        wait(600)
        after = (v2.currentBrushPreset().name(), erase2.isChecked())
        check("the first pen stroke on a new picture keeps the eraser and its brush", before == after
              and after[1], str((before, after)))
        tap("tmEraserBtn")          # back to the pen for the rest
        wait(400)
        extra.setModified(False)
        extra.close()
        wait(800)
        Krita.instance().writeSetting("tablet_mode", "one_picture", "true")
        views = k.activeWindow().views()
        if views:
            k.activeWindow().showView(views[0])
            k.setActiveDocument(views[0].document())
        wait(800)
        check("erasing is off again for the rest", not k.action("erase_action").isChecked())
    section("eraser", eraser)

    # ---------------------------------------------------------------- layers move with the pen (12-22)
    def layer_drag():
        root = doc.rootNode()
        for nm in ("dragA", "dragB"):
            root.addChildNode(doc.createNode(nm, "paintlayer"), None)
        doc.refreshProjection()
        wait(300)
        if shown(host, "tmLayers") is None:
            tap("tmLayersBtn")
            wait(900)
        lst = shown(host, "tmLayerList")
        check("layers panel is open", lst is not None)
        if lst is None:
            return
        rowh = lst.property("tmRowH") or 56
        top0 = [n.name() for n in reversed(root.childNodes())]
        y0 = rowh * 0.5 / lst.height()
        y1 = rowh * 2.1 / lst.height()
        bridge("penStroke", "tmLayerList", 0.5, y0, 0.5, y1, 0.6, 0, 0, 24)
        wait(900)
        top1 = [n.name() for n in reversed(root.childNodes())]
        check("a pen drag moves a layer down the list", top1 != top0 and top1[1] == top0[0], str((top0, top1)))
        for n in list(root.childNodes()):
            if n.name() in ("dragA", "dragB"):
                n.remove()
        wait(300)
        if shown(host, "tmLayers") is not None:
            tap("tmLayersBtn")
            wait(500)
    section("layer drag with the pen", layer_drag)

    # ---------------------------------------------------------------- pen still paints in the mode
    def pen():
        canvas = next((w for w in q.findChildren(QWidget)
                       if w.metaObject().className() == "KisOpenGLCanvas2" and w.isVisible()), None)
        n0, _ = painted(doc, layer)
        bridge("penStroke", canvas.metaObject().className(), 0.3, 0.5, 0.7, 0.5, 0.8, 0, 0, 20)
        wait(600)
        n1, _ = painted(doc, layer)
        check("pen paints with all panels built", n1 > n0, "%d -> %d" % (n0, n1))
    section("pen", pen)

    # ---------------------------------------------------------------- new canvas: the old picture is saved and closed
    def newdoc():
        ok = run_action(host, "file", "New canvas")
        nd = shown(host, "tmNewDoc")
        check("Actions > New canvas opens the new-canvas panel", ok and nd is not None)
        if nd is None:
            return
        tile = next((w for w in nd.findChildren(QWidget) if w.objectName().startswith("tmCanvasTile_")
                     and w.isVisible()), None)
        check("new-canvas panel shows canvas sizes", tile is not None)
        if tile is None:
            return
        tile.setObjectName("tmTestTile")
        tap("tmTestTile")
        wait(3000)
        names = [d.name() for d in k.documents()]
        active = k.activeDocument()
        check("a new canvas is created and shown", active is not None and active.name() != "stage3", names)
        check("the old picture is closed (one picture at a time)", "stage3" not in names, names)
        if active is not None:
            # the new canvas is drawn whole: a white background shows up in the projection, not only where painted
            has_bg = any(n.name() == "Background" for n in active.rootNode().childNodes())
            img = active.projection(0, 0, 8, 8)
            px = img.pixelColor(2, 2)
            check("the new canvas is drawn whole (background in the projection)",
                  not has_bg or (px.alpha() == 255 and px.lightness() > 240),
                  "bg %s, pixel %s" % (has_bg, (px.red(), px.green(), px.blue(), px.alpha())))
        saved = [f for f in os.listdir(GALLERY) if f.endswith(".kra")]
        check("the changed old picture was saved into the gallery folder", len(saved) == 1, saved)
    section("new canvas", newdoc)

    # ---------------------------------------------------------------- gallery
    def gallery():
        tap("tmGalleryBtn")
        wait(1500)
        g = shown(host, "tmGallery")
        check("gallery button opens the gallery", g is not None)
        if g is not None:
            # the gallery covers the whole window: it must paint its own background (blank spot in the header row)
            img = g.grab().toImage()
            px = img.pixelColor(img.width() // 2, 14)
            check("gallery paints an opaque panel background", px.alpha() == 255 and px.lightness() < 120,
                  str((px.red(), px.green(), px.blue(), px.alpha())))
        grid = shown(host, "tmGalleryGrid")
        check("gallery shows the saved picture", grid is not None and grid.height() > 50)
        if g is not None:
            # a new canvas made from the gallery must not stay hidden behind it
            tap("tmGalleryNew")
            wait(800)
            nd = shown(host, "tmNewDoc")
            tile = next((w for w in nd.findChildren(QWidget) if w.objectName().startswith("tmCanvasTile_")
                         and w.isVisible()), None) if nd is not None else None
            check("gallery's New button opens the new-canvas panel", tile is not None)
            if tile is not None:
                tile.setObjectName("tmTestTile2")
                tap("tmTestTile2")
                wait(3000)
            else:
                tap("tmGalleryClose")
                wait(600)
        check("the gallery is out of the way after making a canvas from it", shown(host, "tmGallery") is None)
    section("gallery", gallery)

    # ---------------------------------------------------------------- leave
    def leave():
        q.activateWindow()
        wait(200)
        QTest.keyClick(q, Qt.Key_F9)
        wait(1500)
        check("F9 leaves Tablet Mode", not act.isChecked())
        after = layout_snapshot(q)
        check("layout back as before", after == before, after)
        left = [w.objectName() for w in host.findChildren(QWidget)
                if w.objectName().startswith("tm") and w.isVisible()]
        check("no Tablet Mode widget left on screen", not left, left)
        seen = {}

        def look():
            d = QApplication.activeModalWidget()
            seen["header"] = d is not None and any(h.isVisible() for h in d.findChildren(QWidget, "tmHeader"))
            seen["frameless"] = d is not None and bool(int(d.windowFlags()) & int(Qt.FramelessWindowHint))
            if d is not None:
                d.reject()
        QTimer.singleShot(1500, look)
        k.action("imagesize").trigger()
        wait(500)
        check("dialogs have their normal look again", not seen.get("header") and not seen.get("frameless"), seen)
    section("leave", leave)

    passed = sum(1 for _, ok in RESULTS if ok)
    print("\nRESULT: %d of %d passed" % (passed, len(RESULTS)), flush=True)
