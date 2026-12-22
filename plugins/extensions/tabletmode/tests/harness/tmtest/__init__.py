"""Test runner plugin: once Krita's window is up, imports the module named in $TM_TEST, calls its
__main__(), prints the results and ends Krita (no "save changes?" questions)."""
import importlib
import os
import sys
import traceback

from krita import Extension, Krita
from PyQt5.QtCore import QTimer


class TmTest(Extension):
    def setup(self):
        QTimer.singleShot(int(os.environ.get("TM_DELAY", "4000")), self.run)

    def createActions(self, window):
        pass

    def run(self):
        code = 0
        try:
            mod = importlib.import_module(os.environ.get("TM_TEST", "tm_stage1"))
            mod.__main__([])
            if any(not ok for _, ok in getattr(mod, "RESULTS", [])):
                code = 1
        except Exception:
            traceback.print_exc()
            code = 2
        sys.stdout.flush()
        sys.stderr.flush()
        os._exit(code)


Krita.instance().addExtension(TmTest(Krita.instance()))
