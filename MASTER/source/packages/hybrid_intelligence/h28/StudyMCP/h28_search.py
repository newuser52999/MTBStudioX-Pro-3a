"""Share the pre-existing study corpus. Keep only the small ledger in a second index.
Rank within each corpus (BM25 scores across different corpora are not comparable).
Alternating ranks protects both study and maths evidence from starvation.
No persisted data or learning records are rewritten.
"""
from functools import lru_cache
from itertools import zip_longest
import MTB_Study
import diagnostics
import h27_runtime as r

@lru_cache(maxsize=1)
def ledger_index():
    return r.Search(r.ledger_rows())

def base_index():
    if diagnostics.index is not None:
        return diagnostics.index
    return diagnostics.study_index(MTB_Study.load())

def sparse_hits(query, profile):
    limit = 3 if r.cap(profile) == r.COMPACT else 6
    base = base_index().find(query)
    evidence = ledger_index().find(query)
    hits = []
    seen = set()
    for pair in zip_longest(base, evidence):
        for row in pair:
            if row is None or row["id"] in seen:
                continue
            seen.add(row["id"])
            hits.append(row)
            if len(hits) == limit:
                return hits
    return hits
