"""Read-only lookup and isolated generator jobs, with no model or profile access."""

import json, tempfile
from pathlib import Path
from functools import lru_cache
import MTB_Study as study
from search import Search

context = None


def bind(build, host):
    global context
    from live160 import tools_at
    from master80 import digest

    tools = tools_at(build)
    tools.build = Path(build).resolve(strict=True)
    context = tools, host, digest(host)


@lru_cache(maxsize=1)
def research():
    p = Path(__file__).with_name("MTB_Research400.jsonl")
    rows = [json.loads(line) for line in p.read_bytes().splitlines()]
    if len({r["id"] for r in rows}) != len(rows) or len(rows) != 400:
        raise RuntimeError("Research inventory")
    return rows


index = None


def study_index(cards):
    """Single process-local base index shared with sparse retrieval."""
    global index
    if index is None:
        db = Search(research())
        db.add([
            dict(id="study-" + k, module=v[0], lesson=v[2][6:],
                 proposed_check=v[4][6:])
            for k, v in cards.items()
        ])
        index = db
    return index


def dispatch(name, args, cards):
    if name == "master_status":
        return dict(
            engines=study.ENGINES,
            modes=["Native", "AI", "Hybrid"],
            format="MTBHYBRID 9",
            attached=context is not None,
            liveProfile="unread",
            hardware="unverified",
        )
    if name == "engine_lessons":
        return dict(
            numbers=[int(k) for k in cards if args["engine"] in study.engines(k)]
        )
    if name == "research_module":
        return dict(
            proposals=[r for r in research() if r["module_id"] == args["module"]],
            verified=False,
        )
    if name == "mtb_research_search":
        db = study_index(cards)
        return dict(
            scope="Study lessons and unverified research proposals",
            count=len(db.rows),
            matches=db.find(args["query"]),
        )
    if context is None:
        raise RuntimeError("MASTER required")
    from master80 import digest, routes, need
    from master120 import invoke

    t, host, pin = context
    need(digest(host) == pin, "Application changed")
    with tempfile.TemporaryDirectory(prefix="MTB-Study-") as tmp:
        if name == "local_prop_preview":
            from master120 import Project
            from review200 import selection, raster, W0, H0
            from viewport90 import C, G

            QByteArray, QBuffer, QIODevice = C.QByteArray, C.QBuffer, C.QIODevice
            QImage = G.QImage
            import base64

            doc = invoke(t, Path(tmp) / "prop", "native", "shape", host=host)
            ((key, mode, take, path),) = selection(Project(t.export, doc))
            data = raster(doc.parent / path)
            buf = QByteArray()
            dest = QBuffer(buf)
            need(
                dest.open(QIODevice.WriteOnly)
                and QImage(data, W0, H0, QImage.Format_RGBA8888).save(dest, "PNG"),
                "Preview encoding",
            )
            return dict(
                engine=key,
                still_png_base64=base64.b64encode(bytes(buf)).decode(),
                ticks=args["frames"],
                hz=120,
            )
        if name != "evaluate_engines":
            raise ValueError()
        rows = []
        for mode, label in [("native", "Local"), ("hybrid", "Hybrid")]:
            stats = {}
            doc = invoke(t, Path(tmp) / mode, mode, "all", host=host, stats=stats)
            need(
                digest(host) == pin
                and doc.read_bytes().splitlines()[0] == b"MTBHYBRID 9",
                "Build changed",
            )
            for route, title, n in zip(
                routes, study.ENGINES, [3, 3, 3, 2, 10, 20, 2, 2], strict=True
            ):
                r = stats[route]
                need(r["files"] == n, "Unexpected receipt")
                rows.append(
                    dict(
                        engine=title,
                        mode=label,
                        files=n,
                        student_accepted=r["learned"],
                        fallback=r["fallback"],
                    )
                )
        return dict(
            scope="MASTER generator receipts, one V9 project per mode. No MC25 numeric scores or GPU measurements.",
            rows=sorted(
                rows,
                key=lambda r: (study.ENGINES.index(r["engine"]), r["mode"] != "Local"),
            ),
        )
