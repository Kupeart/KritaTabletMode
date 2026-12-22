# Krita Tablet Mode

A touch- and pen-first interface for Krita on Android tablets (built and tested on the Wacom MovinkPad 14, Android 15). It is a C++ in-tree extension plugin for Krita, with an Android activity for browsing reference pictures on the web.

This repository holds only the changes, not the whole Krita source. They apply on top of Krita commit `57d0c750a094b1ad6b18227daed83d11f40837a6` (branch `krita/6.0`, listed in `BASE_COMMIT`).

## Download

The arm64 debug APK is on the [Releases page](https://github.com/Kupeart/KritaTabletMode/releases/latest) (`krita-tablet-mode-arm64-v8a-debug.apk`, about 183 MB). It installs beside the regular Krita (package `org.krita.debug`). On the tablet, allow installs from your browser or file manager first.

## What is here

- `plugins/extensions/tabletmode/` is the plugin (Qt Widgets, one class per area: top bar, side strip, layers, brushes, timeline, references, settings, and more). `PORTING.md` lists what was ported from the earlier Python plugin and what differs on purpose.
- `packaging/android/apk/src/org/krita/android/WebRefActivity.java` is the "From web" reference browser (WebView, basket, Apply).
- `krita-core.patch` changes three existing files: the plugin registration in `plugins/extensions/CMakeLists.txt`, the share-to-Krita intent filters in `AndroidManifest.xml`, and a fix in `libs/image/kis_warptransform_worker.cc` so a warp with zero custom points keeps the layer.
- `scripts/` holds the build, test and Android helper scripts used during development. They contain paths from the author's machine, so adjust them before use.

## Use it

```sh
git clone https://invent.kde.org/graphics/krita.git && cd krita
git checkout 57d0c750a094b1ad6b18227daed83d11f40837a6
git apply /path/to/krita-core.patch
cp -r /path/to/plugins/extensions/tabletmode plugins/extensions/
cp /path/to/packaging/android/apk/src/org/krita/android/WebRefActivity.java packaging/android/apk/src/org/krita/android/
```

Then build Krita as usual (Docker build env for Android). Press F9 on desktop to toggle Tablet Mode. On Android it starts automatically.

## Status

Full port done, running on the real tablet over Wi-Fi debugging. The newest fixes are still waiting for a tablet test. Smart Cutout (the AI selection tool from the Python version) is not ported.

## License

Krita is GPL. The plugin files are `GPL-2.0-or-later`, as in their headers.
