"""Actual Qt offscreen mode controls, not physical Windows verification."""
import os,sys,time,tempfile,json
from pathlib import Path
os.environ["QT_QPA_PLATFORM"]="offscreen"
sys.path.insert(0,str(Path(sys.argv[1]).resolve()))
from panel5 import Panel,W
app=W.QApplication([])
def wait(test):
    end=time.monotonic()+30
    while test():
        app.processEvents();time.sleep(.01)
        if time.monotonic()>end:raise RuntimeError("Panel timed out")
with tempfile.TemporaryDirectory() as td:
    p=Panel(Path(td))
    try:
        p.show()
        buttons={x.text():x for x in p.findChildren(W.QPushButton)}
        for label,mode in (("Local AI","local"),("Online AI","online"),("Mixed AI","mixed")):
            buttons[label].click();wait(lambda:p.busy)
            assert json.loads(p.result.toPlainText())["mode"]==mode
        p.task.setCurrentText("Generate")
        assert p.mode.count()==3 and p.route.count()==8
        buttons["Providers"].click();wait(lambda:p.busy)
        assert "not_connected" in p.result.toPlainText()
        print("PASS three top-level modes, eight creator routes, three internal modes, provider catalogue and offline default")
    finally:
        p.close();wait(p.bg.isRunning)
