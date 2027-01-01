"""Qt offscreen integration, including App/Web create from a brief."""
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
        p.show(); buttons={x.text():x for x in p.findChildren(W.QPushButton)}
        for label,mode in (("Local AI","local"),("Online AI","online"),("Mixed AI","mixed")):
            buttons[label].click();wait(lambda:p.busy);assert json.loads(p.result.toPlainText())["mode"]==mode
        for label,choice in (("Native","native"),("Auto Model","auto")):
            buttons[label].click();wait(lambda:p.busy);assert p.result.toPlainText()==choice
        p.task.setCurrentText("Generate");assert p.mode.count()==3 and p.route.count()==8
        buttons["Providers"].click();wait(lambda:p.busy);assert "native" in p.result.toPlainText()
        p.task.setCurrentText("Best Model");p.input.setPlainText('{"task":"math","math":{"operation":"sum","a":[1e16,1,-1e16]}}')
        p.send.click();wait(lambda:p.busy)
        assert json.loads(p.result.toPlainText())["selected_provider"]=="native"
        for label,kind in (("App Studio","app"),("Web Studio","web")):
            p.task.setCurrentText(label);p.input.setPlainText("Original test brief")
            p.send.click();wait(lambda:p.busy)
            result=json.loads(p.result.toPlainText());assert result["record"]["kind"]==kind
        print("PASS mode controls, model preference, 8 native routes, verified math, App/Web Studio create")
    finally:p.close();wait(p.bg.isRunning)
