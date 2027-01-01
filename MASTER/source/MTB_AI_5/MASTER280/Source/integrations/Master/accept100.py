"""Cumulative acceptance matrix, executed against newly generated projects."""

import sys, json, shutil, zipfile, tempfile, subprocess, hashlib, wave, csv
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from studio100 import (
    Studio,
    base,
    digest,
    modes,
    routes,
    tool,
    History,
    export,
    REPORT,
    need,
)

s = Studio(*sys.argv[1:])
count = 0


def check(label, passed):
    global count
    count += 1
    need(passed, f"V{count} failed {label}")
    print(f"V{count:03} PASS {label}", flush=True)


def fails(func):
    try:
        func()
    except (ValueError, FileNotFoundError):
        return True
    return False


def hashes(root):
    return {
        p.relative_to(root).as_posix(): digest(p)
        for p in root.rglob("*")
        if p.is_file()
    }


def verify(path, seal):
    tool(s.bridge, "verify", path, seal)
    return "45 asset records" in tool(s.project, "verify", path / "Project.mtb")


def run(tmp):
    proof = json.loads((base / "preservation.json").read_text())
    studio = base.parent / "Studio"
    check(
        "Clone Mode SHA256",
        len(proof["clone"]) == 39
        and all(digest(studio / p) == h for p, h in proof["clone"].items()),
    )
    check(
        "six weight headers",
        len(proof["weights"]) == 6
        and all(digest(base.parents[1] / p) == h for p, h in proof["weights"].items()),
    )
    stats = {m: s.generate(tmp / m, m) for m in modes}
    orig = tmp / "hybrid"
    snapshot = hashes(orig)
    sets = {m: s.inventory(tmp / m) for m in modes}
    check(
        "V9 headers",
        all(
            (tmp / m / "Project.mtb").read_bytes().startswith(b"MTBHYBRID 9")
            for m in modes
        ),
    )
    check(
        "distinct catalogue paths",
        all(len(set(items)) == len(items) == 45 for items in sets.values()),
    )
    check(
        "registered resources",
        all(set(sets[m]) == set(hashes(tmp / m)) - {"Project.mtb"} for m in modes),
    )
    check(
        "eight take directories",
        all(len(list((tmp / m / "Generated").iterdir())) == 8 for m in modes),
    )
    root = tmp / "rebuilt"
    seal = s.rebuild(orig, root)
    before = hashes(root)
    check("Core receipt and fresh reopen", verify(root, seal))
    check(
        "ReCreate document identity", before["Project.mtb"] == snapshot["Project.mtb"]
    )
    check(
        "ReCreate resource links",
        set(json.loads((root / REPORT).read_bytes())["links"]) == set(sets["hybrid"]),
    )
    check("reconstruction cannot overwrite", fails(lambda: s.rebuild(orig, root)))
    history = History(s.bridge)
    history.accept(root, seal)
    reports = []
    for route, n in zip(routes, [3, 3, 3, 2, 10, 20, 2, 2]):
        for m in modes:
            stat = stats[m][route]
            files = [p for p in sets[m] if "-" + route + "-" in p]
            check(
                route + " " + m,
                len(files) == n == stat["files"]
                and all((tmp / m / p).stat().st_size for p in files)
                and (
                    (m == "native" and stat["learned"] == 0)
                    or (m != "native" and stat["learned"] > 0)
                )
                and not stat["fallback"],
            )
        take = Path(files[0]).parent.name
        check(
            route + " reconstructed bytes", all(before[k] == snapshot[k] for k in files)
        )
        dest = tmp / ("new-" + route)
        args = (
            root,
            dest,
            seal,
            take,
            "native",
            77,
            0.8 if route == "character" else None,
        )
        prev = s.revise(*args)
        check(
            route + " preview",
            not dest.exists()
            and prev["selection"]
            and set(prev["selection"]) <= set(files),
        )
        result = s.revise(*args, approval=prev["approval"])
        reports.append(result)
        after = hashes(dest)
        diff = {p for p in sets["hybrid"] if before[p] != after[p]}
        check(
            route + " exact changed set",
            diff == set(prev["selection"])
            and result["result"] == prev["result"]
            and all(result["hashes"][k]["after"] == after[k] for k in diff),
        )
        check(
            route + " unrelated files intact",
            all(before[k] == after[k] for k in sets["hybrid"] if k not in files)
            and hashes(root) == before,
        )
        check(
            route + " receipt and V9 reload",
            verify(dest, result["receipt"]) and s.inventory(dest) == sets["hybrid"],
        )
        print("CHANGED", route, len(diff), flush=True)
        history.accept(dest, result["receipt"])
    check("distinct receipts", len(set(r["receipt"] for r in reports)) == 8)
    check(
        "selection disjoint",
        sum(len(r["selection"]) for r in reports)
        == len(set().union(*(r["selection"] for r in reports))),
    )
    check("retained original", hashes(orig) == snapshot)
    check(
        "unknown generator", fails(lambda: s.generate(tmp / "bad", "native", "missing"))
    )
    check("duplicate output", fails(lambda: s.generate(orig, "native", "shape")))
    check(
        "path escape blocked",
        fails(lambda: s.revise(root, tmp / "bad", seal, "../" + take, "native")),
    )
    check("native local only", not any(v["learned"] for v in stats["native"].values()))
    check("AI learned control", sum(v["learned"] for v in stats["ai"].values()) >= 8)
    check(
        "hybrid reports dispatch",
        all(v["fallback"] == (v["learned"] == 0) for v in stats["hybrid"].values()),
    )
    check(
        "invalid policy rejected",
        fails(lambda: s.generate(tmp / "bad", "remote", "asset")),
    )
    check(
        "invalid proportions",
        fails(lambda: s.generate(tmp / "bad", "ai", "character", size=1.1)),
    )
    check("zero allocation refused", fails(lambda: s.revise(*args, budget=0)))
    check("bounded take staging", fails(lambda: s.revise(*args, budget=1)))
    check(
        "over 512 MiB refused", fails(lambda: s.revise(*args, budget=(512 << 20) + 1))
    )
    check(
        "seed overflow",
        fails(lambda: s.generate(tmp / "bad", "native", "stage", seed=2**64)),
    )
    check(
        "refusals left no output", not (tmp / "bad").exists() and hashes(root) == before
    )
    archive = tmp / "portable.zip"
    receipt = result["receipt"]
    check("export digest", export(s.bridge, dest, receipt, archive) == digest(archive))
    restored = tmp / "restored"
    with zipfile.ZipFile(archive) as z:
        z.extractall(restored)
    check(
        "reopen extracted V9",
        verify(restored, receipt) and hashes(dest) == hashes(restored),
    )
    check(
        "refuse archive replacement",
        fails(lambda: export(s.bridge, dest, receipt, archive)),
    )
    check("history rollback", history.move(-1) == tmp / "new-movie")
    check("history redo", history.move(1) == dest)
    check("invalid receipt", fails(lambda: verify(restored, seal)))
    (restored / result["selection"][0]).write_bytes(b"damaged")
    check("tamper rejection", fails(lambda: verify(restored, receipt)))
    check(
        "stale approval rejection",
        fails(
            lambda: s.revise(
                root,
                tmp / "reject",
                seal,
                take,
                "native",
                77,
                approval=reports[0]["approval"],
            )
        )
        and not (tmp / "reject").exists(),
    )
    check(
        "original still valid",
        verify(root, seal) and hashes(root) == before and hashes(orig) == snapshot,
    )
    check(
        "all eight revisions independently recoverable",
        all(
            verify(tmp / ("new-" + route), r["receipt"])
            for route, r in zip(routes, reports)
        ),
    )
    need(count == 100, "incorrect check count")


with tempfile.TemporaryDirectory(prefix="gen100-") as folder:
    run(Path(folder))
