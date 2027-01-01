"""Local actual H2.5 maths/graph calls, studio disk writes, remote fixture only."""
import ast,hashlib,json,os,sys,tempfile,unittest
from pathlib import Path
from unittest.mock import patch
STAGE=Path(sys.argv.pop(1)).resolve()
sys.path.insert(0,str(STAGE))
from mtb5 import Assistant,ROUTES
from h33_modes import Modes,math_score,validate_engine_plan
import h33_online as online
import h33_studio as studio
from decimal import Decimal

KEYS={k:"fixture-not-a-real-key" for _,_,k,_ in online.SPECS.values()}
KEYS.update({m:"fixture-model" for _,_,_,m in online.SPECS.values()})
class H33(unittest.TestCase):
    def setUp(self):
        self.env=patch.dict(os.environ,{k:"" for k in KEYS});self.env.start()
        self.tmp=tempfile.TemporaryDirectory();self.root=Path(self.tmp.name)
        self.bot=Assistant(self.root,bridge=False)
        self.bot.takes=self.root/"takes"
        self.m=self.bot.design
    def tearDown(self):
        self.bot.close();self.tmp.cleanup();self.env.stop()
    def best(self,**kw):
        return json.loads(self.bot.ask("/best "+json.dumps(kw))["text"])
    def fail_call(self,*a,**k):self.fail("Unexpected candidate dispatch")
    def test_math_actual_cancel(self):
        with patch.object(self.bot,"compare_candidate",side_effect=self.fail_call):
            result=self.best(task="math",math={"operation":"sum","a":[1e16,1,-1e16]})
        self.assertEqual(result["reference"],"1")
        self.assertEqual(result["selected_provider"],"native")
        self.assertTrue(result["results"][0]["verified"])
        self.assertEqual(result["network_attempted"],[])
    def test_math_actual_dot_norm_zero(self):
        for op,a,b,expect in [("dot",[1,2],[3,4],"11"),("norm2",[3,4],None,"5"),("sum",[1,-1],None,"0")]:
            d=dict(operation=op,a=a)
            if b is not None:d["b"]=b
            r=self.best(task="math",math=d)
            self.assertEqual(Decimal(r["reference"]),Decimal(expect));self.assertTrue(r["results"][0]["verified"])
    def test_numeric_oracle_rejects_wrong_and_text(self):
        spec=dict(task="math",math=dict(operation="sum",a=[1e16,1,-1e16]),providers=["minicpm","native"])
        with patch.object(self.bot,"compare_candidate",return_value='{"value":0}'):
            r=self.best(**spec)
        self.assertEqual(r["selected_provider"],"native")
        self.assertFalse(r["results"][0]["verified"])
        for val in ['{"value": true}','{"value": NaN}','{"value": 1e9999}','{"value": 1,"value": 1}','{"value":1,"exec":"do"}','1','result 1']:
            with self.assertRaises((ValueError,TypeError)):math_score(val,Decimal(1))
        self.assertTrue(math_score('{"value":1.0000000000001}',Decimal(1))[0])
        self.assertFalse(math_score('{"value":1.0000000000002}',Decimal(1))[0])
        self.assertFalse(math_score('{"value":1e-20}',Decimal(0))[0])
    def test_bad_math_never_dispatches(self):
        for d in [dict(operation="sum",a=[]),dict(operation="dot",a=[1],b=[]),dict(operation="sum",a=[True]),dict(operation="sum",a=[1]*65),dict(operation="multiply",a=[1,2],b=[3,4])]:
            with self.assertRaises(ValueError):self.m.best(dict(task="math",math=d,providers=["native"]),self.fail_call,self.fail_call)
    def test_online_consent_and_mode(self):
        with patch.dict(os.environ,KEYS):
            with self.assertRaises(ValueError):self.best(task="text",prompt="hello",providers=["claude"],send_prompt=True)
            self.m.select("online")
            with self.assertRaises(ValueError):self.best(task="text",prompt="hello")
            with patch("h33_online.request",side_effect=self.fail_call):
                r=self.best(task="text",prompt="hello",providers=["claude"])
            self.assertEqual(r["results"][0]["status"],"consent_required")
            self.assertEqual(r["network_attempted"],[])
            self.assertFalse(self.bot.ask("hello")["ok"])
            with self.assertRaises(ValueError):self.best(task="text",prompt="hello",providers=["native"],send_prompt=True)
    def test_four_provider_fixture_wire(self):
        self.m.select("online")
        def fixture(pid,prompt,consent):
            self.assertTrue(consent);self.assertEqual(prompt,"Only this supplied text")
            return "identical"
        with patch.dict(os.environ,KEYS):
            with patch("h33_online.request",side_effect=fixture) as call,patch.object(self.bot,"lookup",side_effect=self.fail_call):
                r=self.best(task="text",prompt="Only this supplied text",providers=list(online.SPECS),send_prompt=True)
        self.assertEqual(call.call_count,4)
        self.assertEqual(r["network_attempted"],list(online.SPECS))
        self.assertEqual(len([x for x in r["results"] if x["text"]]),1)
        self.assertIsNone(r["selected_provider"])
        self.assertFalse(r["auto_learning"])
        self.assertFalse(r["auto_execute"])
    def test_mixed_math_remote_fixture(self):
        self.m.select("mixed")
        with patch.dict(os.environ,KEYS),patch("h33_online.request",return_value='{"value": 2}'):
            r=self.best(task="math",math=dict(operation="sum",a=[1e16,1,-1e16]),providers=["claude","native"],send_prompt=True)
        self.assertEqual(r["selected_provider"],"native")
        self.assertFalse(r["results"][0]["verified"])
    def test_transport_shapes_all_four(self):
        with patch.dict(os.environ,KEYS):
            for pid,(host,path,keyvar,modelvar) in online.SPECS.items():
                def post(h,p,headers,b):
                    self.assertEqual((h,p),(host,path))
                    self.assertEqual(b["messages"],[{"role":"user","content":"private-approved text"}])
                    self.assertNotIn("tools",b);self.assertEqual(b["model"],"fixture-model")
                    if pid=="claude":
                        self.assertEqual(headers["x-api-key"],KEYS[keyvar])
                        return dict(stop_reason="end_turn",content=[dict(type="text",text="answer")])
                    self.assertEqual(headers["Authorization"],"Bearer "+KEYS[keyvar])
                    return dict(choices=[dict(finish_reason="stop",message=dict(content="answer"))])
                self.assertEqual(online.request(pid,"private-approved text",True,post=post),"answer")
        with self.assertRaises(ValueError):online.request("openai","test",False,post=self.fail_call)
        with self.assertRaises(online.RemoteError):online.request("openai","test",True,post=self.fail_call)
    def test_transport_refusal_truncation_and_tools(self):
        with patch.dict(os.environ,KEYS):
            for row in [
                dict(choices=[dict(finish_reason="length",message=dict(content="unfinished"))]),
                dict(choices=[dict(finish_reason="stop",message=dict(tool_calls=[{}],content="bad"))]),
                dict(choices=[dict(finish_reason="stop",message=dict(content=""))])]:
                with self.assertRaises(online.RemoteError):online.request("openai","test",True,post=lambda *a:row)
            with self.assertRaises(online.RemoteError):online.request("claude","test",True,post=lambda *a:dict(stop_reason="tool_use",content=[]))
    def test_provider_failures_no_private_error_leak(self):
        self.m.select("mixed")
        with patch.dict(os.environ,KEYS),patch("h33_online.request",side_effect=RuntimeError("secret-fixture-text")):
            r=self.best(task="text",prompt="test",providers=["claude"],send_prompt=True)
        self.assertEqual(r["results"][0]["status"],"unavailable")
        self.assertNotIn("secret-fixture-text",json.dumps(r))
    def test_engine_contract_selection(self):
        for route in ROUTES:
            with patch.object(self.bot,"compare_candidate",return_value=json.dumps(dict(route=route,seed=8,brief=""))):
                r=self.best(task="engine",route=route,prompt="owner brief",providers=["minicpm","native"])
            self.assertEqual(r["selected_provider"],"minicpm")
            self.assertEqual(r["proposal"]["seed"],8)
            self.assertTrue(all(len(x["graph_sha256"])==64 for x in r["results"]))
        with patch.object(self.bot,"compare_candidate",return_value='{"route":"stage","seed":-1,"brief":"bad"}'):
            r=self.best(task="engine",route="stage",prompt="owner brief",providers=["minicpm","native"])
        self.assertEqual(r["selected_provider"],"native")
        for p in [dict(route="stage",seed=1,brief="--weights"),dict(route="character",seed=True,brief="bad"),dict(route="stage",seed=1,brief="a",size=.1),dict(route="stage",seed=1,brief="a",cmd="x")]:
            with self.assertRaises(ValueError):validate_engine_plan(p["route"],p)
    def test_native_recipe_preflight_and_defaults(self):
        r=self.best(task="engine",route="stage",prompt="low neutral calm rooms",providers=["native"])
        self.assertEqual(r["proposal"]["brief"],"low neutral calm rooms")
        self.assertFalse(r["results"][0]["default_recipe"])
        r=self.best(task="engine",route="stage",prompt="unrepresentable custom request",providers=["native"])
        self.assertEqual(r["proposal"]["brief"],"")
        self.assertTrue(r["results"][0]["default_recipe"])
        with patch.object(self.bot,"compare_candidate",return_value='{"route":"stage","seed":8,"brief":"low low calm rooms"}'):
            r=self.best(task="engine",route="stage",prompt="owner brief",providers=["minicpm","native"])
        self.assertEqual(r["selected_provider"],"native")
        with self.assertRaises(ValueError):
            self.bot.ask('/build-engine {"mode":"hybrid","proposal":{"route":"character","seed":1,"brief":"arbitrary text"}}')
        self.assertFalse(self.bot.takes.exists())
    def test_studio_full_workflow_dedup_export(self):
        for kind in ("app","web"):
            spec=dict(title="Example <script>",description="Owner's text",items=["Item 1","Item 2"])
            def action(**r):return json.loads(self.bot.ask("/studio-project "+json.dumps(r))["text"])
            a=action(action="create",kind=kind,spec=spec);pid=a["project"]
            self.assertEqual(action(action="reopen",project=pid),a)
            c=action(action="clone",project=pid);rr=action(action="recreate",project=pid)
            self.assertEqual(len({pid,c["project"],rr["project"]}),3)
            self.assertEqual(a["record"]["content"],c["record"]["content"])
            self.assertEqual(a["record"]["content"],rr["record"]["content"])
            edited=action(action="reedit",project=pid,changes={"title":"Replacement"})
            self.assertEqual(edited["spec"]["title"],"Replacement")
            self.assertEqual(action(action="reopen",project=pid),a)
            x=action(action="export",project=pid);p=Path(x["export"])
            self.assertEqual(hashlib.sha256(p.read_bytes()).hexdigest(),x["sha256"])
            self.assertEqual(x,action(action="export",project=pid))
            if kind=="web":
                self.assertIn("&lt;script&gt;",p.read_text());self.assertNotIn("<script>",p.read_text())
            else:
                tree=ast.parse(p.read_text());compile(tree,str(p),"exec")
                literal=next(n.value for n in tree.body if isinstance(n,ast.Assign) and n.targets[0].id=="SPEC")
                self.assertEqual(ast.literal_eval(literal),spec)
            self.assertFalse(x["executed"])
        self.assertEqual(len(list((self.root/"StudioProjectsH33/specs").glob("*.json"))),4)
    def test_studio_persist_tamper_and_path(self):
        store=self.bot.studios
        r=store.action(dict(action="create",kind="web",spec=studio.native_spec("web","brief")))
        self.assertEqual(studio.Store(store.root).open(r["project"]),r)
        p=store.root/"specs"/(r["record"]["content"]+".json")
        p.write_text("corrupted")
        with self.assertRaises(ValueError):store.open(r["project"])
        with self.assertRaises(ValueError):store.open("../secret")
        with self.assertRaises(ValueError):store.action(dict(action="create",kind="web",spec=dict(title="T",description="D",items=["a","a"])))
    def test_studio_selection_fixture(self):
        spec=dict(title="Custom",description="Owner task",items=["One","Two"])
        with patch.object(self.bot,"compare_candidate",return_value=json.dumps(spec)):
            r=self.best(task="app",prompt="Owner task",providers=["minicpm","native"])
        self.assertEqual(r["selected_provider"],"minicpm");self.assertEqual(r["proposal"],spec)
        self.assertFalse((self.root/"StudioProjectsH33").exists())
    def test_switching_preference_and_auto_inventory(self):
        self.assertEqual(self.bot.ask("/model")["text"],"auto")
        self.bot.ask("/model native")
        self.assertEqual(self.bot.ask("/model")["text"],"native")
        self.assertIn("Local retrieval",self.bot.ask("single-view reconstruction")["via"])
        with self.assertRaises(ValueError):self.bot.ask("/model claude")
        with patch("ollama5.inventory",return_value={"tiny:local":100000000,"large:local":9000000000}):
            for ident in ("tiny","large"):
                self.bot.ask('/provider-add '+json.dumps(dict(id=ident,kind="ollama",tag=ident+":local")))
            self.bot.ask("/model auto")
            with patch("ollama5.run",return_value="fixture answer") as run:
                r=self.bot.ask("short question")
                self.assertEqual(r["text"],"fixture answer")
                self.assertEqual(run.call_args.args[0],"tiny:local")
        self.assertTrue(self.bot.ollama_pending)
        with patch("ollama5.local",return_value={"models":[{"name":"tiny:local"}]}):
            with self.assertRaises(RuntimeError):self.bot.ask("/generate hybrid stage")
        with patch("ollama5.local",return_value={"models":[]}):self.bot.require_ollama_idle()
        self.assertFalse(self.bot.ollama_pending)
    def test_registry_limit_reused(self):
        self.assertEqual(self.m.status()["max_registered"],100)
        self.assertEqual(self.m.status()["max_comparison"],4)
        self.assertEqual(self.m.status()["maths"],"H3.1")
        self.assertEqual(self.m.status()["profile_limits_bytes"],{"compact":3700000000,"advanced":6000000000})
        self.assertEqual(Modes(self.root/"providers_h32.json").mode,"local")

if __name__=="__main__":unittest.main(verbosity=2)
