"""Test the real application stdio entry, including the MC26E evaluation contract."""

from pathlib import Path
import sys, subprocess, json, base64, hashlib

app = Path(sys.argv[1]).resolve(strict=True)
out = Path(sys.argv[2])
cmd = [app, "--mtb-study-mcp"]


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def need(cond, msg):
    if not cond:
        raise RuntimeError(msg)


def run(batch):
    wire = "".join(
        json.dumps(dict(jsonrpc="2.0", id=n, method=m, params=p)) + "\n"
        for n, (m, p) in enumerate(batch)
    )
    r = subprocess.run(
        cmd, input=wire, text=True, capture_output=True, timeout=1200, check=True
    )
    values = [json.loads(line) for line in r.stdout.splitlines()]
    need([x["id"] for x in values] == list(range(len(batch))), "Bad protocol framing")
    return values


def call(name, **args):
    return "tools/call", dict(name=name, arguments=args)


def unpack(row):
    need(
        "result" in row and not row["result"]["isError"],
        f"Diagnostic failed at request {row['id']}",
    )
    return json.loads(row["result"]["content"][0]["text"])


pin = sha(app)
old = "2025-11-25"
new = "2026-07-28"
meta = {
    "io.modelcontextprotocol/protocolVersion": new,
    "io.modelcontextprotocol/clientCapabilities": {},
}
rows = run(
    [
        (
            "initialize",
            dict(
                protocolVersion=old,
                capabilities={},
                clientInfo={"name": "mtb-check", "version": "1"},
            ),
        ),
        ("tools/list", {}),
        call("study_summary"),
        call("search_lessons", query="a"),
        call("get_lesson", number=112),
        call("motion_cue", tick=480),
        call("engine_lessons", engine="Movie"),
        call("research_module", module=1),
        call("mtb_research_search", query="rollback"),
        call("master_status"),
        call("local_prop_preview", frames=120),
        call("evaluate_engines", path="not-allowed"),
        call("local_prop_preview", frames=121),
        call("get_lesson", number=True),
        call("engine_lessons", engine="unlisted"),
        call("get_lesson", number=1),
    ]
)
info = rows[0]["result"]
tools = [t["name"] for t in rows[1]["result"]["tools"]]
need(
    info["protocolVersion"] == old
    and info["serverInfo"]["version"] == "2.0.0"
    and len(set(tools)) == len(tools) == 11
    and "preview_engine" in tools,
    "Discovery",
)
need(
    unpack(rows[2])["lessons"] == 112
    and unpack(rows[3])["matches"]
    and unpack(rows[4])["number"] == 112,
    "Lessons",
)
need(
    unpack(rows[5])["sample48k"] == 192000
    and unpack(rows[6])["numbers"]
    and len(unpack(rows[7])["proposals"]) == 5,
    "Module checks",
)
q = unpack(rows[8])
need(q["count"] == 512 and q["matches"], "Search")
status = unpack(rows[9])
need(status["attached"] and len(set(status["engines"])) == 8, "Engine attachment")
png = base64.b64decode(unpack(rows[10])["still_png_base64"], validate=True)
need(png.startswith(b"\x89PNG\r\n\x1a\n"), "Preview")
need(
    all(x["error"]["code"] == -32602 for x in rows[11:15])
    and unpack(rows[15])["number"] == 1,
    "Isolation",
)
print("PASS discovery, lookup, preview and rejection tests", flush=True)
batch = [("server/discover", {}), call("evaluate_engines"), call("study_summary")]
a, b, c = run([(m, dict(p, _meta=meta)) for m, p in batch])
need(
    a["result"]["supportedVersions"] == [new, old] and unpack(c)["lessons"] == 112,
    "Discovery or session recovery",
)
result = unpack(b)
expected = [(e, m) for e in status["engines"] for m in ["Local", "Hybrid"]]
need(
    [(x["engine"], x["mode"]) for x in result["rows"]] == expected,
    "Incomplete evaluation",
)
need(
    all(
        (row["student_accepted"] > 0) == (row["mode"] == "Hybrid")
        and not row["fallback"]
        for row in result["rows"]
    ),
    "Unexpected fallback",
)
need(pin == sha(app), "Host changed")
with out.open("x", encoding="utf8") as f:
    json.dump(
        dict(
            host=pin,
            tools=tools,
            server=info["serverInfo"],
            protocols=[old, new],
            records=q["count"],
            preview=hashlib.sha256(png).hexdigest(),
            evaluation=result,
        ),
        f,
        indent=2,
    )
print("PASS 8 engines x 2 modes, one generator batch per mode")
