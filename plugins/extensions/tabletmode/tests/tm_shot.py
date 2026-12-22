import time
from krita import Krita
from PyQt5.QtWidgets import QApplication
def wait(ms):
    end = time.time() + ms / 1000.0
    while time.time() < end:
        QApplication.processEvents(); time.sleep(0.01)
def __main__(args):
    k = Krita.instance(); win = k.activeWindow() or k.windows()[0]; q = win.qwindow()
    doc = k.createDocument(1200, 800, "Shot", "RGBA", "U8", "", 120.0); win.addView(doc); wait(1500)
    k.action("tablet_mode_toggle").setChecked(True); wait(1500)
    q.grab().save("/home/appimage/persistent/stage1-shot.png")
    print("PASS  shot saved", flush=True)
