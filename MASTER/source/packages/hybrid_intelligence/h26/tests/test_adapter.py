import copy, json, math, random, subprocess, sys, unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"StudyMCP"))
import h26_tools as h
def math_args(op="sum",a=None,**kwargs):
    return dict(operation=op,tier="guarded",realtime=False,allow_offline_exact=True,
                relative_tolerance=1e-13,a=[1.,2.,3.] if a is None else a,**kwargs)
def graph(mode="native"):
    origin={"native":"native","hybrid":"hybrid_proposal","ai":"model_proposal"}[mode]
    def node(i,gen,deps):
        return dict(id=i,identity=i,seed=i,revision=1,generator=gen,origin=origin,locked=False,
                    reserved_bytes=1000,scale_milli=1000,start={"num":0,"den":1},duration={"num":0,"den":1},
                    dependencies=deps,receipt="0"*64)
    return dict(project=9,schema=1,mode=mode,profile="none",local_players=0,human_players=0,seed=22,
                budget_bytes=100000,nodes=[node(2,"asset",[1]),node(1,"character",[])])
def memory(profile="compact",n=h.COMPACT):
    return dict(profile=profile,weights=n,kv_cache=0,workspace=0,sidecar_host=0,other_uma=0,
                active_weight_banks=1,available_uma=h.ADVANCED)
class Test(unittest.TestCase):
    def test_math(self):
        cases=[("sum",[1e16,1.,-1e16],None,1.),("dot",[1.,2.],[3.,4.],11.),
               ("norm2",[3.,4.],None,5.),("expm1",[1e-8],None,math.expm1(1e-8)),
               ("log1p",[1e-8],None,math.log1p(1e-8)),("hypot",[3.],[4.],5.),("multiply",[3.],[4.],12.)]
        for op,a,b,want in cases:
            with self.subTest(op=op):
                x=math_args(op,a)
                if b is not None:x["b"]=b
                got=h.call("h26_math",x)
                self.assertTrue(got["ok"],got)
                self.assertTrue(math.isclose(got["hi"]+got["lo"],want,rel_tol=1e-13,abs_tol=1e-15),got)
        rng=random.Random(260)
        for _ in range(50):
            a=[rng.uniform(-1e5,1e5) for _ in range(20)]
            got=h.call("h26_math",math_args("sum",a))
            self.assertTrue(got["ok"],got)
            self.assertTrue(math.isclose(got["hi"]+got["lo"],math.fsum(a),rel_tol=1e-13,abs_tol=1e-10))
        x=math_args();x.update(tier="exact",realtime=True)
        self.assertFalse(h.call("h26_math",x)["ok"])
        x.update(tier="fast",realtime=True)
        self.assertTrue(h.call("h26_math",x)["ok"])
    def test_memory(self):
        for profile,cap in (("compact",h.COMPACT),("advanced",h.ADVANCED)):
            for delta in (-1,0,1):
                result=h.call("h26_memory",memory(profile,cap+delta))
                self.assertEqual(result["ok"],delta<=0)
                self.assertEqual(result["limit_bytes"],cap)
        x=memory();x["active_weight_banks"]=2;self.assertFalse(h.call("h26_memory",x)["ok"])
        x=memory();x["available_uma"]=1;self.assertFalse(h.call("h26_memory",x)["ok"])
        x=memory();x["other_uma"]=2**64-1;self.assertFalse(h.call("h26_memory",x)["ok"])
        x=memory();x["weights"]=0;x["active_weight_banks"]=0;x["kv_cache"]=1
        self.assertFalse(h.call("h26_memory",x)["ok"])
    def test_graph(self):
        for mode in h.MODES:
            base=graph(mode);v=h.call("h26_graph",{"graph":base})
            self.assertTrue(v["ok"],v);self.assertEqual(v["order"],[1,2])
            self.assertTrue(v["canonical_ir_hex"].startswith("4d54425047495201"))
            base["nodes"].reverse()
            self.assertEqual(h.call("h26_graph",{"graph":base}),v)
        for edit in ("cycle","missing","duplicate","budget","origin","player_limit","noncanonical_time"):
            base=graph()
            if edit=="cycle":base["nodes"][1]["dependencies"]=[2]
            if edit=="missing":base["nodes"][0]["dependencies"]=[99]
            if edit=="duplicate":base["nodes"][1]["id"]=2
            if edit=="budget":base["budget_bytes"]=1
            if edit=="origin":base["nodes"][0]["origin"]="model_proposal"
            if edit=="player_limit":base.update(profile="survival_horror",human_players=3)
            if edit=="noncanonical_time":base["nodes"][0]["duration"]={"num":2,"den":2}
            self.assertFalse(h.call("h26_graph",{"graph":base})["ok"],edit)
        for engine in h.GENERATORS:
            base=graph();base["nodes"][0]["generator"]=engine
            self.assertTrue(h.call("h26_graph",{"graph":base})["ok"],engine)
    def test_edit(self):
        base=graph("hybrid");before=copy.deepcopy(base)
        args={"graph":base,"edits":[{"id":1,"expected_revision":1,"scale_milli":1500}]}
        answer=h.call("h26_reedit",args)
        self.assertTrue(answer["ok"],answer);self.assertEqual(answer["changed"],[1])
        self.assertIn(2,answer["invalidated"]);self.assertEqual(base,before)
        args["edits"][0]["expected_revision"]=2
        self.assertFalse(h.call("h26_reedit",args)["ok"])
        args["edits"][0]["expected_revision"]=1;base["nodes"][1]["locked"]=True
        self.assertFalse(h.call("h26_reedit",args)["ok"])
    def test_direct_worker(self):
        for wire in ("shell this\n","math 255 0 0 0 0.1 0\n","memory -1 0 0 0 0 1 0 3700000000\n",
                     "memory 0 0 0 0 0 0 2 3700000000\n","graph 9 1 0 0 0 0 1 4 513\n",
                     "math 0 0 0 0 0.1 0\nmath 0 0 0 0 0.1 0\n",
                     "x"*1048577+"\n"):
            with self.subTest(wire=wire[:40]):
                out=subprocess.run([str(h.WORKER)],input=wire.encode(),capture_output=True,timeout=10)
                self.assertNotEqual(out.returncode,0)
                self.assertFalse(json.loads(out.stdout)["ok"])
    def test_invalid(self):
        base=math_args()
        for key,value in [("a",[True]),("a",[float("nan")]),("a",[float("inf")]),("a",[10**400]),
                          ("a",[1]*4097),("realtime",1),("relative_tolerance",0),("tier","unknown"),
                          ("b",[1]),("path","x")]:
            with self.subTest(key=key,value=str(value)[:20]):
                x=dict(base);x[key]=value
                with self.assertRaises(ValueError):h.call("h26_math",x)
        g=graph();g["nodes"][0]["receipt"]="x"*64
        with self.assertRaises(ValueError):h.call("h26_graph",{"graph":g})
        with self.assertRaises(ValueError):h.call("arbitrary",{})
if __name__=="__main__":
    h.WORKER=Path(sys.argv.pop(1)).resolve()
    unittest.main(verbosity=2)
