from pathlib import Path
import sys,subprocess,json,math,time
from decimal import Decimal
root=Path(__file__).resolve().parent
sys.path.insert(0,str(root/'source/packages/hybrid_intelligence/hm25'))
from shared.hm25 import answer
def check(ok,detail):
    if not ok: raise RuntimeError(str(detail))
cases=['1e16 3.5 -1e16','-2 1','0 1 2 3','1 1 1 1','0 1','2 4','0.5 1 0 0 0 0 0 0 1','1 0 0 0 1 0','0','1 0 0.1','0.1 0 1 0','0 1 1 2','0 4 1 2.5 2.5 2.5 2.5','3 0 0 2','1 0 0 0','0.5','1 0 0 1','2 1 2 3','2 3 1 0 0 1','0.4']
refs=[[3.5],[0,4],[-2],[1/18]*4,[math.sqrt(math.pi)*math.erf(1)/2],[3],[math.sqrt(.5),0,0,math.sqrt(.5)],[math.pi/2],[0,1],[.995,-.09975],[0,299/301,0],[1],[40/17,4/17],[3,2],[1,0]*4,[0],[1],[17],[0],[1,0]]
def verify(worker,cli=None):
    def ask(s):
        r=subprocess.run([worker],input=s+'\n',text=True,capture_output=True,timeout=30)
        return json.loads(r.stdout)
    sys.path.insert(0,str(root/'source/packages/hybrid_intelligence/h26/StudyMCP'))
    import h26_tools
    h26_tools.WORKER=Path(worker).resolve()
    start=time.perf_counter()
    if cli:
        version=subprocess.check_output([cli,'--hm-version'],text=True).strip()
        check('HM Maths 2.5 + HM AML V10' in version,version)
        print(version)
    worst=0
    for i,(s,ref) in enumerate(zip(cases,refs),1):
        values=h26_tools.call('h26_aml',{'module':i,'values':list(map(float,s.split()))})['values']
        check(len(values)==len(ref),i)
        err=max(abs(a-b) for a,b in zip(values,ref))
        check(err<1e-11,(i,values,ref))
        worst=max(worst,err)
        if cli:
            line=subprocess.check_output([cli,'--aml',str(i),*s.split()],text=True,timeout=30)
            check(list(map(float,line.split()))==values,(i,line,values))
    print('AML 20/20, max absolute error',worst,'seconds including process starts',round(time.perf_counter()-start,4),'MASTER cross-check',bool(cli))
    for s in ['aml 0 1 0','aml 21 1 1','aml 1 1 1e-500','aml 1 257 1','aml 1 1 nan','math 6 1 0 1 1e-13 1 1e-200 1e-200']:
        check(not ask(s)['ok'],s)
    check(ask('math 0 1 0 1 1e-13 2 17 25')['hi']==42,'sum')
    print('AI worker rejected 6 invalid or out-of-range requests and returned 42')
    for p in [300,500,1200]:
        x=f'1e-{p}'
        for op,a,b,expected in [('sum',['1',x,'-1'],[],x),('dot',[x],[x],f'1e-{2*p}'),('sqrt',[f'1e-{2*p}'],[],x),('norm3',['3'+x[1:],'4'+x[1:],'0'],[],'5'+x[1:]),('divide',[x],[x],'1')]:
            check(Decimal(answer(json.dumps([80,op,a,b]),40000))==Decimal(expected),(op,p))
    print('Offline decimal 15/15 at 10^-300, 10^-500 and 10^-1200')
if __name__=='__main__':verify(*sys.argv[1:])
