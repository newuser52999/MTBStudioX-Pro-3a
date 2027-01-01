"""Run against H2.7 and H2.8 extracted, patched stages. No live profile accesses."""
import json, pathlib, subprocess, sys, time
from hashlib import sha256

def canonical(x):
    return json.dumps(x,sort_keys=True,ensure_ascii=True,separators=(",",":"),allow_nan=False).encode()
def digest(x):return sha256(canonical(x)).hexdigest()
def measure(root, modern):
    sys.path.insert(0,str(pathlib.Path(root).resolve()/"MASTER280/StudyMCP"))
    import mtb_mcp as m
    import diagnostics as d
    import h27_tools as h
    from search import ALIASES
    queries=list(dict.fromkeys(ALIASES+[v[0] for v in m.CARDS.values()]+
        ["precision arithmetic graph maths","copyright licence source","AMD GPU NPU", "the and a","zzzzzz_no_match_8472","x"*256,"120 Hz", "O'Hara: quoted!"]))
    queries=[q[:256] for q in queries]
    t=time.perf_counter()
    first=m.call("mtb_research_search",{"query":"precision"})
    a=m.call("h27_retrieve",{"query":"precision arithmetic graph maths","profile":"compact"})
    init_ms=(time.perf_counter()-t)*1000
    assert first["count"]==512 and a["results"]
    if modern:
        import h28_search as s, h28_tools as p
        assert d.index is s.base_index()
        second=s.ledger_index()
    else:
        second=h.index()
    def bytes_db(index):
        return index.db.execute("PRAGMA page_count").fetchone()[0]*index.db.execute("PRAGMA page_size").fetchone()[0]
    stats={"legacy_results_sha256":digest([m.call("mtb_research_search",{"query":q}) for q in queries]),
           "queries":len(queries),"tools":len(m.TOOLS),"existing_schema_sha256":digest(m.TOOLS[:18]),
           "base_rows":len(d.index.rows),"other_rows":len(second.rows),
           "sqlite_pages_bytes":bytes_db(d.index)+bytes_db(second),"cold_pair_ms":round(init_ms,3)}
    if modern:
        ledger_count=len(second.rows)
        assert ledger_count<32
        assert not set(d.index.entries)&set(second.entries)
        for q in queries:
            c=m.call("h27_retrieve",{"query":q,"profile":"compact"})["results"]
            a=m.call("h27_retrieve",{"query":q,"profile":"advanced"})["results"]
            assert c==a[:len(c)] and len(c)<=3 and len(a)<=6
            assert len({r["id"] for r in a})==len(a)
            assert all(r["id"] in d.index.entries or r["id"] in second.entries for r in a)
        assert any(x["source"]=="maths-ledger" for x in m.call("h27_retrieve",{"query":"precision arithmetic graph maths","profile":"compact"})["results"])
        def page(group,detail,cursor,cap):
            result=m.call(p.NAME,dict(group=group,detail=detail,cursor=cursor,max_bytes=cap))
            assert len(canonical(result))<=cap
            assert p.validate_output(result)==result
            return result
        full_bytes=len(canonical(m.TOOLS))
        compact=page("all","names",0,1024)
        assert compact["ok"] and compact["next_cursor"] is None
        assert [x["name"] for x in compact["items"]]==[x["name"] for x in m.TOOLS]
        assert compact["catalog_sha256"]==digest(m.TOOLS)
        stats.update(full_schema_bytes=full_bytes,compact_names_page_bytes=len(canonical(compact)),
                     catalogue_sha256=compact["catalog_sha256"])
        for group in ["all",*p.GROUPS]:
            expected=[x for x in m.TOOLS if group=="all" or x["name"] in p.GROUPS[group]]
            for detail in ("names","schemas"):
                for initial_cap in (1024,4096,32768):
                    gathered=[]; cursor=0; cap=initial_cap
                    for _ in range(40):
                        row=page(group,detail,cursor,cap)
                        if not row["ok"]:
                            assert row["next_cursor"] is None and row["required_bytes"]>cap
                            cap=row["required_bytes"]
                            assert cap<=32768
                            continue
                        gathered+=row["items"]
                        if row["next_cursor"] is None:break
                        assert row["next_cursor"]>cursor
                        cursor=row["next_cursor"]
                    else:raise AssertionError("Infinite paging")
                    assert gathered==(expected if detail=="schemas" else [{"name":x["name"]} for x in expected])
        bad=[dict(group="unknown",detail="names",cursor=0,max_bytes=1024),
             dict(group="all",detail="names",cursor=True,max_bytes=1024),
             dict(group="all",detail="names",cursor=20,max_bytes=1024),
             dict(group="all",detail="names",cursor=0,max_bytes=1023)]
        for args in bad:
            try:m.call(p.NAME,args)
            except ValueError:pass
            else:raise AssertionError("Invalid page accepted")
        # No external mutation of the underlying tool definitions via returned page.
        returned=page("all","schemas",0,32768)
        returned["items"][0]["name"]="corrupted"
        assert page("all","schemas",0,32768)["items"][0]["name"]==m.TOOLS[0]["name"]
        stats["sparse_queries_checked"]=len(queries)
        stats["paging_cases"]=5*2*3
    print(json.dumps(stats))
if __name__=="__main__":
    if sys.argv[1]=="--stage":measure(sys.argv[2],sys.argv[3]=="new")
    else:
        old,new=sys.argv[1:3]
        results=[]
        for path,kind in ((old,"old"),(new,"new")):
            process=subprocess.run([sys.executable,"-B",__file__,"--stage",path,kind],text=True,capture_output=True,check=True)
            results.append(json.loads(process.stdout))
        before,after=results
        assert before["legacy_results_sha256"]==after["legacy_results_sha256"]
        assert before["existing_schema_sha256"]==after["existing_schema_sha256"]
        assert after["sqlite_pages_bytes"]<before["sqlite_pages_bytes"]
        report=dict(before=before,after=after,legacy_results_identical=True,previous_tool_contracts_identical=True,
                    sqlite_allocated_page_bytes_reduction=before["sqlite_pages_bytes"]-after["sqlite_pages_bytes"],
                    note="SQLite allocated index pages, not process RSS; cold timings are single observations, not guaranteed throughput.")
        print(json.dumps(report,indent=2))
