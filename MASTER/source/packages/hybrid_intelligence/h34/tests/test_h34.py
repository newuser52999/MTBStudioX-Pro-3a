"""Actual local learning, numerical, API/GUI command and git status tests;
branch fetch and Windows cleanup are mocked where external access is absent."""
import json,os,subprocess,sys,tempfile,threading,unittest
from pathlib import Path
from unittest.mock import patch
STAGE=Path(sys.argv.pop(1)).resolve()
sys.path.insert(0,str(STAGE))
from mtb5 import Assistant
from h34_build import Desk,BuildError,Stopped,run_job,exact_test_report
from h34_github import GitDesk,REPO

class H34(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.root=Path(self.tmp.name)
        self.env=patch.dict(os.environ,{"MTB_H34_PACKAGE":"","MTB_GIT_WORKTREE":""});self.env.start()
    def tearDown(self):self.env.stop();self.tmp.cleanup()
    def test_native_calc_and_dedup_persistence(self):
        query='/math-calc {"operation":"sum","a":[1e16,1,-1e16]}'
        a=Assistant(self.root)
        try:
            first=json.loads(a.ask(query)["text"]);self.assertEqual(first["reference"],"1");self.assertEqual(first["learning"],"added")
            self.assertEqual(json.loads(a.ask(query)["text"])["learning"],"duplicate")
            self.assertEqual(a.ask("learn this Owner note, not a command")["text"],"added")
        finally:a.close()
        before=(self.root/"records.jsonl").read_bytes()
        a=Assistant(self.root)
        try:
            self.assertEqual(json.loads(a.ask(query)["text"])["learning"],"duplicate")
            self.assertIn("H3.4 maths sum",a.ask("/search maths")["text"])
            self.assertEqual(a.ask("learn this Owner note, not a command")["text"],"duplicate")
            self.assertEqual((self.root/"records.jsonl").read_bytes(),before)
        finally:a.close()
    def test_math_invalid_no_record(self):
        a=Assistant(self.root)
        try:
            with self.assertRaises(ValueError):a.ask('/math-calc {"operation":"sum","a":[true]}')
            self.assertFalse((self.root/"records.jsonl").exists())
        finally:a.close()
    def test_no_bridge_explicit(self):
        a=Assistant(self.root,bridge=False)
        try:
            self.assertIn("not saved",json.loads(a.ask('/math-calc {"operation":"norm2","a":[3,4]}')["text"])["learning"])
            self.assertFalse((self.root/"records.jsonl").exists())
        finally:a.close()
    def test_owner_note_never_executed(self):
        a=Assistant(self.root)
        try:
            with patch.object(a.build_desk,"execute",side_effect=AssertionError("unexpected build")):
                self.assertEqual(a.ask("learn this /build-start")["text"],"added")
            self.assertIn("/build-start",(self.root/"records.jsonl").read_text())
        finally:a.close()
    def test_build_commands_learning_receipt(self):
        a=Assistant(self.root)
        try:
            a.build_desk.verified_worker=lambda:STAGE/"host/mtb_generate"
            data=dict(state="verified",phase="complete",platform=sys.platform,ctest_passed=38,engine_cases_passed=48)
            with patch.object(a.build_desk,"execute",return_value=data.copy()) as f:
                r=json.loads(a.ask("START")["text"]);self.assertEqual(r["learning"],"added");f.assert_called_once_with("start")
            with patch.object(a.build_desk,"execute",return_value=data.copy()):
                self.assertEqual(json.loads(a.ask("START")["text"])["learning"],"duplicate")
            with self.assertRaises(ValueError):a.ask("/build arbitrary shell")
            self.assertEqual(a.worker,STAGE/"host/mtb_generate")
        finally:a.close()
    def test_missing_package_and_stop(self):
        d=Desk(self.root)
        r=d.execute("build")
        self.assertEqual(r["state"],"failed");self.assertIn("MTB_H34_PACKAGE",r["error"])
        d.cancel.set()
        with self.assertRaises(Stopped):run_job([sys.executable,"-c","raise SystemExit(9)"],self.root,self.root/"no.log",d.cancel,10)
        self.assertFalse((self.root/"no.log").exists())
    def test_cancel_running_owned_process(self):
        event=threading.Event();timer=threading.Timer(.25,event.set);timer.start()
        try:
            with self.assertRaises(Stopped):
                run_job([sys.executable,"-c","import time;time.sleep(30)"],self.root,self.root/"cancel.log",event,10)
        finally:timer.cancel()
    def test_ctest_exact_inventory(self):
        p=self.root/"r.xml";p.write_text("<testsuite>"+"".join('<testcase name="Master_V%02d_case" status="run"/>'%i for i in range(3,41))+"</testsuite>")
        self.assertEqual(exact_test_report(p),38)
        p.write_text(p.read_text().replace('status="run"','status="notrun"',1))
        with self.assertRaises(BuildError):exact_test_report(p)
    def test_real_local_git_status_and_invalid_remote(self):
        def git(*a):subprocess.run(["git","-C",str(self.root),*a],check=True,capture_output=True)
        git("init");git("config","user.name","Fixture");git("config","user.email","fixture@example.invalid")
        (self.root/"example.txt").write_text("fixture")
        git("add","example.txt");git("commit","-m","fixture")
        git("remote","add","origin","https://github.com/"+REPO+".git")
        d=GitDesk(self.root);r=d.status();self.assertFalse(r["network"]);self.assertEqual(r["tracked_changes"],0)
        (self.root/"example.txt").write_text("modified")
        self.assertEqual(d.status()["tracked_changes"],1)
        git("remote","set-url","origin","https://example.invalid/foo")
        with self.assertRaises(ValueError):d.status()
    def test_fetch_fixture_only_ref_update(self):
        d=GitDesk(self.root);before=dict(head="a"*40,branch="owner",tracked_changes=1)
        with patch.object(d,"verify"),patch.object(d,"status",return_value=before),patch.object(d,"_run",return_value="b"*40) as run:
            r=d.fetch("claude-development")
            self.assertEqual(r["head"],before["head"])
            call=run.call_args_list[1].args[0]
            self.assertEqual(call[0],"fetch")
            self.assertIn("refs/heads/claude-development:refs/remotes/origin/claude-development",call)
            self.assertNotIn("--force",call)
        for bad in ("--all","x..y","x.lock","foo/../bar","foo:bar"):
            with self.assertRaises(ValueError):d.fetch(bad)
    def test_git_unset(self):
        a=Assistant(self.root)
        try:
            with self.assertRaises(ValueError):a.ask("/github-status")
        finally:a.close()

if __name__=="__main__":unittest.main(verbosity=2)
