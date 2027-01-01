"""H2.7 patched existing AI5/StudyMCP verification, no real LLM or GPU required."""
import json,os,subprocess,sys,tempfile,time,unittest
from pathlib import Path
from unittest.mock import patch
root=Path(sys.argv.pop(1)).resolve()
sys.path.insert(0,str(root))
import model5,engine5,mtb5,ollama5
import h26_tools as h26
import h27_runtime as h
import h27_tools as tools
from Bridge.host.chat import Bridge

class H27(unittest.TestCase):
    def test_profiles_memory(self):
        self.assertEqual(h.cap("compact"),3_700_000_000)
        self.assertEqual(h.cap("advanced"),6_000_000_000)
        self.assertEqual(h.memory_plan("compact",1_561_318_368,300_000_000,10_000_000_000,"text")["context"],16384)
        # Force smaller context by excluding OS/engine reserves from measured available memory.
        self.assertEqual(h.memory_plan("compact",1_561_318_368,300_000_000,4_700_000_000,"text")["context"],4096)
        with self.assertRaises(MemoryError):
            h.memory_plan("compact",3_300_000_000,300_000_000,10_000_000_000,"text")
        self.assertEqual(h.memory_plan("advanced",3_300_000_000,300_000_000,10_000_000_000,"text")["context"],16384)
        with self.assertRaises(MemoryError):
            h.memory_plan("advanced",1_561_318_368,300_000_000,2_000_000_000,"text")
        with self.assertRaises(ValueError):h.cap("unknown")
        with patch.dict(os.environ,{"MTB_OLLAMA_BUDGET_MB":"6001"}):
            with self.assertRaises(ValueError):ollama5.budget("advanced")
        with patch.dict(os.environ,{"MTB_OLLAMA_BUDGET_MB":"3500"}):
            self.assertEqual(ollama5.budget("compact"),3_500_000_000)
    def test_model_lifecycle_fixture(self):
        # Test real Model.start, close, profile and task switching with fixture
        # processes. This is NOT evidence of real inference or actual model size.
        live=[];calls=[]
        class Fake:
            def __init__(self,args,*a,**k):
                self.dead=False
                if any(not x.dead for x in live):raise AssertionError("two resident model processes")
                live.append(self);calls.append([str(x) for x in args])
            def poll(self):return 0 if self.dead else None
            def terminate(self):self.dead=True
            def wait(self,*a,**k):return 0
            def kill(self):self.dead=True
        with tempfile.TemporaryDirectory() as td:
            p=Path(td);bin=p/"llama-server";bin.touch()
            for name in (model5.FILE,*model5.VISION_FILES):(p/name).write_bytes(b"test fixture only")
            m=model5.Model(bin,p/model5.FILE)
            def send(path,*a,**k):
                return {"status":"ok"} if path=="/health" else {"data":[{"id":"mtb5"}]}
            with patch('model5.verify'),patch('model5.verify_vision'),patch('model5.rss',return_value=300_000_000), \
                 patch('model5.psutil.virtual_memory',return_value=type('VM',(),{'available':10_000_000_000})()), \
                 patch('model5.subprocess.Popen',side_effect=Fake),patch('model5.shutil.which',return_value=None),patch.object(m,'send',side_effect=send), \
                 patch('model5.h27.memory_plan',return_value={'context':16384,'reply':2560,'estimate':2000000000,'limit':3700000000}):
                try:
                    self.assertEqual(m.switch_for("chat"),"text")
                    self.assertEqual(m.switch_for("maths"),"text")
                    self.assertEqual(len(live),1)
                    self.assertEqual(m.switch_for("image_caption"),"vision")
                    self.assertTrue(live[0].dead)
                    self.assertEqual(m.switch_for("design"),"text")
                    self.assertTrue(live[1].dead)
                    m.set_profile("advanced")
                    self.assertTrue(live[2].dead)
                    self.assertEqual(m.cap,6_000_000_000)
                    self.assertEqual(m.switch_for("review"),"text")
                    self.assertEqual(m.switch_for("native"),None)
                    self.assertTrue(all(x.dead for x in live))
                    self.assertEqual(len(live),4)
                    self.assertTrue(all(a[a.index("-ngl")+1]=="0" for a in calls))
                finally:m.close()
    def test_sparse(self):
        rows=h.ledger_rows()
        self.assertGreaterEqual(len(rows),12)
        self.assertEqual(len({r['id'] for r in rows}),len(rows))
        raw=h.LEDGER.read_bytes()
        with tempfile.TemporaryDirectory() as td:
            p=Path(td)/"bad"
            p.write_bytes(raw.replace(b"MTBHI",b"XXXHI",1))
            with self.assertRaises(ValueError):h.ledger_rows(p)
        a=tools.call("h27_retrieve",dict(query="precision arithmetic graph maths",profile="compact"))
        b=tools.call("h27_retrieve",dict(query="precision arithmetic graph maths",profile="advanced"))
        self.assertGreater(len(a["results"]),0)
        self.assertLessEqual(len(a["results"]),3);self.assertLessEqual(len(b["results"]),6)
        self.assertEqual(a["results"],b["results"][:len(a["results"])])
        self.assertTrue(any(x["source"]=="maths-ledger" for x in b["results"]))
        hits={"one":"same text","two":"same  text","three":"different"}
        self.assertEqual(list(h.compact_refs(hits,"advanced")),["one","three"])
        self.assertEqual(h.LEDGER.read_bytes(),raw)
    def test_routes(self):
        for route in h.ROUTES:
            for mode in h.MODES:
                for profile in h.CAPS:
                    out=tools.call("h27_route",dict(engine=route,mode=mode,source="image",profile=profile,seed=42))
                    self.assertTrue(out["ok"])
                    self.assertEqual(out["model_stages"],[] if mode=="native" else ["vision","text"])
                    self.assertEqual(out["inference_backend"],"cpu")
                    self.assertFalse(out["live_generation"])
        self.assertNotEqual(h.engine_graph("character","native",size=0.2)["graph_sha256"],
                            h.engine_graph("character","native",size=0.8)["graph_sha256"])
        self.assertNotEqual(h.engine_graph("asset","native",brief="blue")["graph_sha256"],
                            h.engine_graph("asset","native",brief="red")["graph_sha256"])
        with self.assertRaises(ValueError):h.engine_graph("unlisted","native")
        with tempfile.TemporaryDirectory() as td:
            dst=Path(td)/"no_output"
            with self.assertRaises(ValueError):engine5.generate("missing","missing",dst,"bad","native")
            self.assertFalse(dst.exists())
    def test_backend(self):
        p=h.probe()
        self.assertTrue(p["cpu"])
        self.assertEqual(p["inference"],"cpu_only")
        self.assertEqual(h.preview_backend("auto",{"amd_d3d12":False}),"cpu")
        self.assertEqual(h.preview_backend("auto",{"amd_d3d12":True}),"radeon")
        with self.assertRaises(RuntimeError):h.preview_backend("radeon",{"amd_d3d12":None})
    def test_actual_console(self):
        with tempfile.TemporaryDirectory() as td:
            a=mtb5.Assistant(Path(td),bridge=False)
            try:
                self.assertIn("3700000000",a.ask("/profile")["text"])
                self.assertIn("6000000000",a.ask("/profile advanced")["text"])
                result=a.ask('/h26_math {"operation":"sum","tier":"exact","realtime":false,"allow_offline_exact":true,"relative_tolerance":1e-13,"a":[1e16,1,-1e16]}')
                self.assertEqual(json.loads(result["text"])["hi"],1)
                result=a.ask("/h27_device {}")
                self.assertTrue(json.loads(result["text"])["cpu"])
                result=a.ask("/search precision arithmetic graph maths")
                self.assertTrue(result["ok"],result)
                self.assertLessEqual(len(result["refs"]),6)
                with self.assertRaises(ValueError):a.ask("/profile invalid")
                self.assertEqual(a.h27_profile,"advanced")
                with self.assertRaises(ValueError):a.ask('/h27_device {"a":1,"a":2}')
            finally:a.close()
    def test_existing_rust_bridge(self):
        with tempfile.TemporaryDirectory() as td:
            b=Bridge(Path(td))
            # Test the original bundled executable, not newly compiled Rust.
            r=b.call("precise",dict(op="div",a="1",b="3"))
            self.assertTrue(r["ok"],r)
            self.assertIn("3.3333",r["text"])
            r=b.call("studio",dict(formula_id="catmull_rom",values=[0,1,2,3,0.5]))
            self.assertTrue(r["ok"]);self.assertIn("1.5",r["text"])
            data=dict(problem="H2.7 disposable fixture",cause="test",fix="no changes",evidence="fixture")
            self.assertTrue(b.call("record",data,800_000_000)["ok"])
            self.assertIn("fixture",b.call("search",dict(query="fixture",limit=2))["text"])
    def test_gui_profiles(self):
        os.environ["QT_QPA_PLATFORM"]="offscreen"
        from panel5 import Panel,W
        app=W.QApplication.instance() or W.QApplication([])
        with tempfile.TemporaryDirectory() as td:
            panel=Panel(Path(td))
            try:
                panel.show()
                buttons={b.text():b for b in panel.findChildren(W.QPushButton)}
                for title,expect in (("Advanced 6 GB","6000000000"),("Compact 3.7 GB","3700000000"),("Devices","cpu_only")):
                    buttons[title].click()
                    deadline=time.monotonic()+10
                    while panel.busy and time.monotonic()<deadline:
                        app.processEvents();time.sleep(.005)
                    self.assertFalse(panel.busy)
                    self.assertIn(expect,panel.result.toPlainText())
            finally:
                panel.close()
                deadline=time.monotonic()+10
                while panel.bg.isRunning() and time.monotonic()<deadline:
                    app.processEvents();time.sleep(.005)
                self.assertFalse(panel.bg.isRunning())
    def test_mcp(self):
        host=root/"MASTER280/StudyMCP/mtb_mcp.py"
        meta={"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}
        for modern in (False,True):
            requests=[]
            def req(method,params=None):
                p=dict(params or {})
                if modern:p["_meta"]=meta
                requests.append(json.dumps(dict(jsonrpc="2.0",id=len(requests)+1,method=method,params=p)))
            req("server/discover" if modern else "initialize",{} if modern else {"protocolVersion":"2025-11-25"})
            req("tools/list")
            req("tools/call",dict(name="study_summary",arguments={}))
            req("tools/call",dict(name="h26_memory",arguments=dict(profile="compact",weights=3700000000,kv_cache=0,workspace=0,sidecar_host=0,other_uma=0,active_weight_banks=1,available_uma=6000000000)))
            req("tools/call",dict(name="h27_route",arguments=dict(engine="music",mode="hybrid",source="image",profile="advanced",seed=42)))
            req("tools/call",dict(name="h27_retrieve",arguments=dict(query="precision arithmetic graph maths",profile="compact")))
            req("tools/call",dict(name="h27_device",arguments={}))
            req("tools/call",dict(name="h27_route",arguments=dict(engine="not-an-engine",mode="native",source="text",profile="compact",seed=42)))
            requests.append('{"jsonrpc":"2.0","id":90,"id":91,"method":"ping"}')
            extra=[("search_lessons",{"query":"math"}),("get_lesson",{"number":1}),("motion_cue",{"tick":480}),
                   ("engine_lessons",{"engine":"Character"}),("research_module",{"module":1}),
                   ("mtb_research_search",{"query":"precision"}),("master_status",{}),
                   ("h26_math",dict(operation="sum",tier="exact",realtime=False,allow_offline_exact=True,relative_tolerance=1e-13,a=[1e16,1,-1e16]))]
            node=dict(id=1,identity=1,seed=1,revision=1,generator="asset",origin="native",locked=False,reserved_bytes=0,
                      scale_milli=1000,start={"num":0,"den":1},duration={"num":0,"den":1},dependencies=[],receipt="0"*64)
            graph=dict(project=9,schema=1,mode="native",profile="none",local_players=0,human_players=0,seed=1,budget_bytes=1000,nodes=[node])
            extra.extend([("h26_graph",{"graph":graph}),("h26_reedit",{"graph":graph,"edits":[{"id":1,"expected_revision":1,"scale_milli":1500}]})])
            for name,args in extra:req("tools/call",dict(name=name,arguments=args))
            p=subprocess.run([sys.executable,"-I","-B",str(host)],input="\n".join(requests)+"\n",text=True,capture_output=True,timeout=30)
            self.assertEqual(p.returncode,0,p.stderr)
            rows=[json.loads(x) for x in p.stdout.splitlines()]
            self.assertEqual(len(rows),9+len(extra))
            self.assertEqual(rows[0]["result"]["serverInfo"]["version"],"2.0.0")
            names={t["name"] for t in rows[1]["result"]["tools"]}
            self.assertEqual(len(names),18)
            self.assertTrue(set(tools.SCHEMAS)|set(h26.SCHEMAS)<=names)
            self.assertTrue(all(t.get("outputSchema")==tools.output_schema(t["name"]) for t in rows[1]["result"]["tools"]))
            def data(i):
                result=rows[i]["result"]
                text=json.loads(result["content"][0]["text"])
                self.assertEqual(result["structuredContent"],text)
                return text
            self.assertEqual(data(2)["lessons"],112)
            self.assertTrue(data(3)["ok"])
            self.assertEqual(data(4)["model_stages"],["vision","text"])
            self.assertTrue(data(5)["results"])
            self.assertTrue(data(6)["cpu"])
            self.assertEqual(rows[7]["error"]["code"],-32602)
            self.assertEqual(rows[8]["error"]["code"],-32700)
            for i,(name,args) in enumerate(extra,9):
                self.assertIn("result",rows[i],(name,rows[i]))
                self.assertTrue(isinstance(data(i),dict),name)
            print("MCP", "2026-07-28" if modern else "2025-11-25",len(names),"tools listed; 15 callable without attached desktop, structured/text parity")
if __name__=="__main__":unittest.main(verbosity=2)
