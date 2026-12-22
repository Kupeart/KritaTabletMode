# Tablet Mode: Python → C++ porting notes

Source of truth for behaviour: the Python plugin in
`~/.var/app/org.kde.krita/data/krita/pykrita/tablet_mode/` (18,072 lines, 37 files).

## Conventions

- One C++ file pair per Python module: `foo.py` → `TmFoo.h/.cpp`, namespace `Tm`, same class names.
  Exceptions: `mode.py` → `TmController.*` (class `Tm::Controller`), `common.py` → `TmTheme.*`,
  `extension.py` → `TabletModePlugin.*`.
- Python `snake_case` → C++ `camelCase`. Python `pyqtSignal` → Qt signal with the same name.
- Widgets take `Controller *c` first (Python `ctrl` / `m`), then the parent.
- The panels are public `QPointer` members of `Controller` with the Python names
  (`c->top`, `c->strip`, `c->layers`, `c->row`, ...). Python `w._placed` → `Tm::placed(w)` /
  `Tm::setPlaced(w, on)` (a dynamic property).
- Settings: same kritarc group `tablet_mode` and the same keys as Python (`TmSettings.h`).
  JSON settings stay JSON (QJsonDocument), so a user's Python settings keep working.
- Python `kapi.*` → `TmKapi.h` (namespace `Tm`): `act`, `has`, `checked`, `action`, `actionIcon`,
  `menubarMenu`, `canvasWidgets`, `sendKey`, `presetTags`, `presets`, `preset`, `presetEngine`,
  `brushHas`, `walkNodes`, `blockedReason`, `opaqueAt`, ...

## Krita access (libkis View/Document/Node → Krita internals)

| Python (libkis)                     | C++                                                        |
|-------------------------------------|------------------------------------------------------------|
| `ctrl.view()`                       | `c->view()` → `KisView*` (window's active view with a doc)  |
| `ctrl.doc()`                        | `c->doc()` → `KisDocument*`                                |
| `v.brushSize()/setBrushSize`        | `c->rp()->size()/setSize()`                                |
| `v.paintingOpacity()/Flow`          | `c->rp()->opacity()/flow()`                                |
| `v.currentBrushPreset()`            | `c->rp()->currentPreset()` (`KisPaintOpPresetSP`)          |
| `v.activateResource(r)`             | `Tm::activatePreset(vm, preset)` → `paintOpBox()->resourceSelected` |
| `kapi.fg_qcolor(v)` / `set_fg`      | `Tm::fgColor(c)` / `Tm::setFg(c, QColor)`                   |
| `doc.activeNode()`                  | `c->activeNode()` (`KisNodeSP`)                            |
| `doc.setActiveNode(n)`              | `c->setActiveNode(n)` (node manager)                       |
| `node.uniqueId()`                   | `node->uuid()`                                             |
| `doc.rootNode().uniqueId()`         | `Tm::docKey(doc)` (root uuid)                              |
| `kapi.current_tool` (toolbox scan)  | `KoToolManager::instance()->activeToolId()`                |
| preset XML regex for engine         | `preset->paintOp().id()`                                   |
| sqlite3 on resourcecache.sqlite     | `QSqlQuery` on Krita's own connection, same SQL            |
| `doc.pixelData` / sample            | `image->projection()->pixel(x, y)` → `KoColor::toQColor`   |

## Status (2026-12-21)

All seven rounds are ported (Smart Cutout stays Python-only, by decision). One Tm*.h/.cpp per Python file, except:
settings.py -> TmSettingsPanel (TmSettings is the kritarc helper), dialogs.py -> TmDialogs, mode.py -> TmController.

Tests (desktop, `~/persistent/run-tests.sh [module]` in krita-dev):
- tm_stage1 (47 checks): F9, layout save/restore, sliders by finger/mouse, pen pressure, undo/redo, exit, start_on.
- tm_stage3 (41 checks): every panel from its button and with its panel background, Krita dialogs in the tablet
  look + number pad, timeline on an animated picture, new canvas (drawn whole; old picture auto-saved into the
  gallery folder and closed), gallery (opaque; a canvas made from it is not left behind it), clean exit.
- tm_diag: which step leaves the pen without input after leaving the mode (kept as a regression check).

Differences from the Python version, on purpose:
- Leaving the mode gives the canvas the keyboard focus back (the panel button that had it is gone; Krita's
  canvas input only came back when the pointer entered the canvas).
- "One picture at a time" closes the other pictures by their own MDI window (bringing a view to the front does
  not always make its window the current one).
- Keyframe moves / deletes are one undo step each; previews never touch the user's brush.
- A canvas made from the gallery hides the gallery (Python left it open behind a see-through gallery).

Android notes (checked in the emulator):
- Panels style themselves by the property `tmPanel`, not by object name: most panels rename themselves, and a
  `#tmPanel` rule left them without a background (invisible on desktop over a dark UI, obvious on Android).
- Roboto has none of ✓ ▸ ▾ ★ ☆ ⌫ ↳ ↻ →, and Qt on Android does not fall back to a symbols font (substitutions
  and font family lists did not help). UI marks are icons (`setDropMark`, star icons, rotate icon), lines drawn
  with `drawMark`, or characters Roboto has (› • ×). Keep new UI text inside Roboto's range.
- New images built with direct `addNode` / `removeNode` need `initialRefreshGraph()`, or the canvas shows only
  the painted areas.

## App-only feature: references from the web (2026-12-22)

Agreed 2026-12-16 for the tablet app only (the Python plugin has no browser). Changes against reference.py:

- **Kept inside the picture.** The board is no longer the global `ref_items` setting (file paths): each picture
  has its own board, stored in the .kra as the image annotation `tabletmode-references` (Krita already saves
  custom annotations with their data, `annotations/<type>` in the .kra; stock Krita keeps them untouched).
  Blob = QDataStream: magic "TMRF", version 1, JSON (view + items x/y/s/m/r/src/url), then each picture's bytes
  (PNG / JPEG, at most 2048 px; files that already are one are kept as they are). Adding / removing / moving
  pictures marks the picture as changed; only panning or zooming the board does not.
- **+ is a menu:** From device… (KoFileDialog, several files at once → laid out in a grid), From web… (Android;
  greyed "no internet" when offline, shows how many are waiting in the basket), and for a picture collected
  from the web: Open the source page / Copy the source link.
- **From web** = `org.krita.android.WebRefActivity` (packaging/android/apk/src/…): a WebView with Krita's colours,
  saved site shortcuts (Pinterest, ArtStation, "+ Save this site", hold to remove), address / image search bar,
  Open in browser (Google sign-in is not allowed in WebViews), a + button on every picture (Collected ✓, tap
  again removes), large versions fetched (Pinterest originals/736x, ArtStation 4k/large, Wikimedia full size),
  a basket that is kept when the window is closed, and Apply. Hand-over: `<files>/webrefs/applied.json`, read
  every 2 s and when Krita comes back to the front (TmWebRefs.cpp, JNI). Pictures shared to Krita from other
  apps go there too. Desktop: no browser; `TM_WEBREFS_DIR` points the hand-over folder somewhere for the tests.
- Not done (agreed): duplicate detection.

## Tablet fixes (2026-12-22, from the first day on the MovinkPad)
- Eraser: always its own brush (Krita's "a) Eraser Circle" until another one is picked while erasing) and its
  own size (settings eraser_size / paint_size). Krita loads a per-device "last brush" the first time the pen
  touches a new picture (each picture starts as 'mouse'); Controller::inputDeviceChanged puts the brush, size
  and eraser mode back inside that switch, before the stroke. Long press on the top bar's Eraser opens all the
  brushes (in eraser mode) instead of the short menu.
- Layers: LayerList takes the pen as tablet events (Android delivered its copies as touches or not at all, so
  pen drags never lifted a layer).
- Warp, "draw your own points": Krita core fix in libs/image/kis_warptransform_worker.cc: with no points the
  worker returned an empty layer, so everything vanished until the first point was placed.
- Reference window (12-22 evening): fingers only navigate (one = move, two = zoom + turn the view like the
  canvas, snapping straight within 4°); the pen (or a desktop mouse) moves, scales and turns the pictures.
  The view's turn is kept with the board ("rot"). From web: Google sign-in windows open over the page.
