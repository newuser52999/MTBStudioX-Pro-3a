"""Real lifecycle methods with synthetic model processes; physical Windows job test when available."""
import os, sys, tempfile, threading, time, subprocess, unittest
from pathlib import Path
from unittest.mock import patch
ROOT=Path(sys.argv.pop(1)).resolve()
sys.path.insert(0,str(ROOT))
import model5 as m, h29_process as hp
import h27_runtime as h

class Fake:
    def __init__(self):
        self.dead=False
    def poll(self):return 0 if self.dead else None
    def terminate(self):self.dead=True
    def kill(self):self.dead=True
    def wait(self,timeout=None):
        if not self.dead:raise subprocess.TimeoutExpired("fixture",timeout)
        return 0

class Runtime(unittest.TestCase):
    def setup_model(self):
        td=tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        p=Path(td.name); binary=p/"server";binary.touch()
        for n in (m.FILE,*m.VISION_FILES):(p/n).write_bytes(b"fixture")
        model=m.Model(binary,p/m.FILE)
        self.addCleanup(model.close)
        self.live=[]
        def launch(*args,**kwargs):
            self.assertTrue(all(x.dead for x in self.live),"overlapping weight banks")
            proc=Fake(); self.live.append(proc)
            return proc,None
        for target,kwargs in [
            ("model5.verify",{}),("model5.verify_vision",{}),
            ("model5.rss",{"return_value":300_000_000}),
            ("model5.psutil.virtual_memory",{"return_value":type("VM",(),{"available":10_000_000_000})()}),
            ("model5.h29_process.launch",{"side_effect":launch}),
            ("model5.shutil.which",{"return_value":None}),
            ("model5.h27.memory_plan",{"return_value":{"context":16384,"reply":2560,"estimate":2_000_000_000,"limit":3_700_000_000}})]:
            x=patch(target,**kwargs); x.start(); self.addCleanup(x.stop)
        model.send=lambda url,*a,**kw:{"status":"ok"} if url=="/health" else {"data":[{"id":"mtb5"}]}
        return model

    def test_admission_tiers_and_reserve(self):
        got=[]
        for free in (10_000_000_000,4_900_000_000,4_800_000_000,4_700_000_000):
            r=h.memory_plan("compact",1_561_318_368,300_000_000,free,"text")
            got.append(r["context"])
            self.assertLessEqual(r["estimate"],r["limit"])
        self.assertEqual(got,[16384,12288,8192,4096])
        with self.assertRaises(MemoryError):
            h.memory_plan("compact",1_561_318_368,300_000_000,2_000_000_000,"text")

    def test_concurrent_switch_and_reuse(self):
        model=self.setup_model()
        errors=[]
        def run(task):
            try:model.switch_for(task)
            except BaseException as e:errors.append(e)
        threads=[threading.Thread(target=run,args=(task,)) for task in
                 ("chat","image_caption","code","design","image_caption","chat")*4]
        for t in threads:t.start()
        for t in threads:t.join(10)
        self.assertFalse(errors,errors)
        self.assertTrue(all(not t.is_alive() for t in threads))
        self.assertEqual(sum(not x.dead for x in self.live),1)
        self.assertEqual(sum(model.loads.values())+model.reuses,24)
        self.assertIsNotNone(model.runtime_status()["last_start_ms"])
        model.close()
        self.assertTrue(all(x.dead for x in self.live))

    def test_explicit_startup_failure_cleanup(self):
        model=self.setup_model()
        def fail(*args,**kwargs):raise RuntimeError("fixture failed startup")
        model.send=fail
        with self.assertRaises(RuntimeError):model.start()
        self.assertEqual(len(self.live),1)
        self.assertTrue(self.live[0].dead)
        self.assertIsNone(model.proc)
        self.assertIsNone(model.thread)
        self.assertIsNone(model.kind)

    def test_guard_low_available_and_retry_preserves_conversation(self):
        model=self.setup_model()
        model.start()
        session=model.session
        with patch("model5.psutil.virtual_memory",return_value=type("VM",(),{"available":1_499_999_999})()):
            deadline=time.monotonic()+2
            while not model.over and time.monotonic()<deadline:time.sleep(.01)
        self.assertTrue(model.over)
        self.assertEqual(model.guard_reason,"system memory reserve")
        self.assertTrue(self.live[0].dead)
        with self.assertRaises(MemoryError):model.start()
        model.retry()
        self.assertIs(model.session,session)
        self.assertFalse(model.over)
        model.start()
        self.assertEqual(len(self.live),2)

    def test_job_unconfirmed_prevents_new_bank(self):
        model=self.setup_model()
        model.start()
        class Job:
            def __init__(self):self.fail=True
            def drain(self):
                if self.fail:raise TimeoutError("fixture job still busy")
        j=Job();model.job=j
        try:
            with self.assertRaises(TimeoutError):model.start("vision")
            self.assertEqual(len(self.live),1)
            self.assertIs(model.job,j)
        finally:
            j.fail=False
        model.start("vision")
        self.assertEqual(len(self.live),2)

    def test_gate_denies_eof_and_accepts_parent_signal(self):
        with tempfile.TemporaryDirectory() as td:
            f=Path(td)/"marker"
            args=[sys.executable,"-I","-B",hp.__file__,"--gate",sys.executable,"-I","-c",
                  "from pathlib import Path;import sys;Path(sys.argv[1]).write_text('fixture')",str(f)]
            p=subprocess.run(args,input=b"",capture_output=True,timeout=10)
            self.assertEqual(p.returncode,125);self.assertFalse(f.exists())
            p=subprocess.run(args,input=b"START\n",capture_output=True,timeout=10)
            self.assertEqual(p.returncode,0);self.assertEqual(f.read_text(),"fixture")

    @unittest.skipUnless(os.name=="nt","physical Windows required")
    def test_real_windows_job_drain(self):
        with tempfile.TemporaryDirectory() as td:
            marker=Path(td)/"child.pid"
            cmd=[sys.executable,"-I","-c",
                 "import subprocess,sys,time;from pathlib import Path;p=subprocess.Popen([sys.executable,'-I','-c','import time;time.sleep(60)']);Path(sys.argv[1]).write_text(str(p.pid));time.sleep(60)",str(marker)]
            proc,job=hp.launch(cmd,dict(os.environ))
            try:
                until=time.monotonic()+10
                while not marker.exists() and time.monotonic()<until:time.sleep(.02)
                self.assertTrue(marker.exists())
                descendant=int(marker.read_text())
                self.assertTrue(m.psutil.pid_exists(descendant))
                job.drain()
                proc.wait(timeout=5)
                self.assertFalse(m.psutil.pid_exists(descendant))
            finally:
                job.drain()
                proc.wait(timeout=5)
if __name__=="__main__":unittest.main(verbosity=2)
