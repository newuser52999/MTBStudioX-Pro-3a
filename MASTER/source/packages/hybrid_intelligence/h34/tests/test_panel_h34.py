"""Real Qt offscreen panel; STOP button exercises the shared cancellation
event with a bounded build-controller fixture, not a physical Windows UI."""
import os,sys,time,tempfile,json
from pathlib import Path
from unittest.mock import patch
os.environ["QT_QPA_PLATFORM"]="offscreen"
sys.path.insert(0,str(Path(sys.argv[1]).resolve()))
from panel5 import Panel,W
from h34_build import Desk
app=W.QApplication([])
def wait(test):
    end=time.monotonic()+10
    while test():
        app.processEvents();time.sleep(.01)
        if time.monotonic()>end:raise RuntimeError("Panel timeout")
with tempfile.TemporaryDirectory() as td:
    p=Panel(Path(td))
    try:
        p.show();buttons={x.text():x for x in p.findChildren(W.QPushButton)}
        buttons["Build status"].click();wait(lambda:p.busy)
        assert json.loads(p.result.toPlainText())["maths"]=="H3.1"
        p.input.setPlainText('/math-calc {"operation":"dot","a":[1,2],"b":[3,4]}')
        p.send.click();wait(lambda:p.busy)
        assert json.loads(p.result.toPlainText())["reference"]=="11"
        def stopped(desk,action):
            assert action=="build"
            assert desk.cancel.wait(5)
            return dict(state="stopped",phase="fixture",platform=sys.platform)
        with patch.object(Desk,"execute",stopped):
            buttons["Build"].click();assert p.stop_build.isEnabled()
            p.stop_build.click();wait(lambda:p.busy)
            assert json.loads(p.result.toPlainText())["state"]=="stopped"
        print("PASS real Qt desktop status, native calculation, stop control (build fixture)")
    finally:p.close();wait(p.bg.isRunning)
