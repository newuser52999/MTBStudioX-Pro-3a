"""Test actual H3.2 mode layer and private AI5 command integration.
Model callbacks are fixtures unless actual offline native retrieval is specified.
"""
import hashlib,json,sys,tempfile,unittest
from pathlib import Path
from unittest.mock import patch
STAGE=Path(sys.argv.pop(1)).resolve()
sys.path.insert(0,str(STAGE))
import h32_modes as h
from mtb5 import Assistant,HOME

class ModesTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.root=Path(self.tmp.name)
        self.path=self.root/"providers_h32.json"
        self.m=h.Modes(self.path)
    def tearDown(self):self.tmp.cleanup()
    def req(self,providers,prompt="What is mesh reconstruction?"):
        return dict(providers=providers,prompt=prompt)
    def test_default_modes_and_routes(self):
        s=self.m.status()
        self.assertEqual(s["mode"],"local")
        self.assertEqual(len(s["engine_routes"]),8)
        self.assertEqual(s["maths"],"H3.1")
        self.assertEqual(s["profile_limits_bytes"],{"compact":3700000000,"advanced":6000000000})
        self.assertEqual(s["studio_expansions"],{"App":"planned","Web":"planned"})
        self.assertEqual(s["workflows"],["Create","ReCreate","ReEdit","Clone"])
        self.m.select("mixed")
        self.assertEqual(h.Modes(self.path).mode,"local")
        self.assertFalse(self.path.exists())
        with self.assertRaises(ValueError):self.m.select("unrestricted")
    def test_local_and_online_admission(self):
        calls=[]
        def callback(r,q):calls.append(r["id"]);return "candidate"
        with self.assertRaises(ValueError):self.m.compare(self.req(["native","claude"]),callback)
        self.assertEqual(calls,[])
        self.m.select("online")
        with self.assertRaises(ValueError):self.m.compare(self.req(["native"]),callback)
        result=self.m.compare(self.req(["gemini","claude"]),callback)
        self.assertEqual([r["status"] for r in result["results"]],["not_connected"]*2)
        self.assertEqual(calls,[])
        self.assertFalse(result["network_sent"])
        self.assertFalse(self.path.exists())
    def test_mixed_sequential_and_exact_dedup(self):
        self.m.select("mixed")
        called=[]
        def f(r,q):called.append(r["id"]);return "same"
        r=self.m.compare(self.req(["native","claude","minicpm"]),f)
        self.assertEqual(called,["native","minicpm"])
        self.assertEqual(r["results"][1]["status"],"not_connected")
        self.assertEqual(r["results"][2]["same_as"],"native")
        self.assertFalse(r["network_sent"])
        self.assertFalse(r["auto_learning"])
        self.assertFalse(r["auto_merge"])
        self.assertIsNone(r["quality_winner"])
        self.assertTrue(all(not x["verified"] for x in r["results"]))
        self.assertFalse(self.path.exists())
    def test_failed_and_bounded_candidates(self):
        self.m.select("mixed")
        def f(r,q):
            if r["id"]=="native":raise RuntimeError("fixture")
            return "ü"*5000
        r=self.m.compare(self.req(["native","minicpm"]),f)
        self.assertEqual(r["results"][0]["status"],"unavailable")
        self.assertTrue(r["results"][1]["clipped"])
        self.assertLessEqual(len(r["results"][1]["text"].encode()),4096)
        self.assertEqual(r["results"][1]["sha256"],hashlib.sha256(("ü"*5000).encode()).hexdigest())
    def test_bad_comparisons(self):
        for req in [self.req([]),self.req(["a"]),self.req(["native","native"]),self.req(["native"]*5),self.req(["native"],"x"*2401),{"providers":["native"],"prompt":"x","execute":True}]:
            with self.assertRaises(ValueError):self.m.compare(req,lambda r,q:self.fail("must not dispatch"))
        with self.assertRaises(ValueError):h.parse('{"id":"a","id":"b"}')
    def test_registry_persistence_and_bounds(self):
        registry=self.m.registry
        row={"id":"qwen","kind":"ollama","tag":"qwen:local"}
        with self.assertRaises(ValueError):registry.register(row,{})
        self.assertFalse(self.path.exists())
        registry.register(row,{"qwen:local":123})
        self.assertEqual(h.Registry(self.path).all()[-1],row)
        before=self.path.read_bytes()
        for invalid in [row,{"id":"clone","kind":"ollama","tag":"qwen:local"},{"id":"wrong","kind":"online","tag":"https://example.com"},{"id":"secret","kind":"online","tag":"test","token":"x"},{"id":"bad","kind":"ollama","tag":"model:cloud"}]:
            with self.assertRaises(ValueError):registry.register(invalid,{"qwen:local":1})
            self.assertEqual(self.path.read_bytes(),before)
        for i in range(h.MAX_PROVIDERS-len(h.BUILTINS)-1):
            registry.register({"id":"p"+str(i),"kind":"online","tag":"Provider "+str(i)}, {})
        self.assertEqual(len(registry.all()),100)
        with self.assertRaises(ValueError):registry.register({"id":"overflow","kind":"online","tag":"Extra"},{})
        self.assertEqual(len(registry.all()),100)
    def test_registry_lock_and_malformed_existing(self):
        lock=self.path.with_suffix(".lock")
        lock.write_text("busy")
        row={"id":"test","kind":"online","tag":"Test"}
        with self.assertRaises(RuntimeError):self.m.registry.register(row,{})
        self.assertEqual(lock.read_text(),"busy")
        lock.unlink()
        self.path.write_text('not json')
        with self.assertRaises(ValueError):self.m.registry.register(row,{})
        self.assertEqual(self.path.read_text(),"not json")
    def test_real_assistant_modes(self):
        bot=Assistant(self.root,bridge=False)
        try:
            self.assertEqual(bot.ask("calculate 5 * 5")["text"].strip(),"25")
            s=json.loads(bot.ask("/ai-mode")["text"])
            self.assertEqual(s["mode"],"local")
            self.assertTrue(bot.ask("/ai-mode online")["ok"])
            original=bot.lookup
            bot.lookup=lambda q:self.fail("Online chat must not use local lookup")
            blocked=bot.ask("What is the model?")
            self.assertFalse(blocked["ok"])
            self.assertIn("No prompt was sent",blocked["text"])
            bot.lookup=original
            self.assertTrue(bot.ask("/ai-mode mixed")["ok"])
            r=bot.ask('/compare '+json.dumps(self.req(["native","claude"],"single-view reconstruction")))
            self.assertTrue(r["ok"],r)
            parsed=json.loads(r["text"])
            self.assertEqual(parsed["results"][0]["status"],"candidate")
            self.assertEqual(parsed["results"][1]["status"],"not_connected")
            self.assertEqual(bot.ask("calculate 12 * 3")["text"].strip(),"36")
            self.assertIn("H3.1",bot.ask("/status")["text"])
            self.assertFalse((self.root/"providers_h32.json").exists())
            row=dict(id="reviewer",kind="online",tag="Reviewer")
            self.assertTrue(bot.ask('/provider-add '+json.dumps(row))["ok"])
            self.assertIn("reviewer",[z["id"] for z in json.loads(bot.ask("/providers")["text"])])
        finally:bot.close()
        bot=Assistant(self.root,bridge=False)
        try:
            self.assertEqual(json.loads(bot.ask("/ai-mode")["text"])["mode"],"local")
            self.assertIn("reviewer",[z["id"] for z in json.loads(bot.ask("/providers")["text"])])
        finally:bot.close()
    def test_ollama_cleanup_interlock_fixture(self):
        bot=Assistant(self.root,bridge=False)
        try:
            with patch("ollama5.run",return_value="local proposal") as run:
                self.assertEqual(bot.run_local_ollama("qwen:local","test"),"local proposal")
                self.assertEqual(run.call_args.kwargs["profile"],"compact")
            self.assertTrue(bot.ollama_pending)
            with patch("ollama5.local",return_value={"models":[{"name":"qwen:local"}]}):
                with self.assertRaises(RuntimeError):bot.require_ollama_idle()
            self.assertTrue(bot.ollama_pending)
            with patch("ollama5.local",return_value={"models":[]}):
                bot.require_ollama_idle()
            self.assertFalse(bot.ollama_pending)
        finally:bot.close()
    def test_minicpm_session_restoration_fixture(self):
        class ModelFixture:
            def __init__(self):self.session=object();self.usage={"old":1};self.closed=0
            def reply(self,job,question,refs):
                self.usage={"new":1}
                self.session.turns.append(("q","a"))
                return "proposal"
            def close(self):self.closed+=1
        bot=Assistant(self.root,bridge=False)
        model=ModelFixture();bot.model=model
        original,usage=model.session,model.usage
        try:
            bot.lookup=lambda q:{"local":"reference"}
            val=bot.compare_candidate(h.BUILTINS[1],"review")
            self.assertEqual(val,"proposal")
            self.assertIs(model.session,original)
            self.assertIs(model.usage,usage)
            self.assertEqual(model.closed,1)
        finally:bot.close()

if __name__=="__main__":unittest.main(verbosity=2)
