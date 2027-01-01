"""MTB private stdio tools. Launch with Python -I -B from an extracted copy."""

import json, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import MTB_Study

CARDS = MTB_Study.load()
if len(CARDS) != 112:
    raise ValueError("Expected 112 lessons")
NEW, OLD = "2026-07-28", "2025-11-25"
PREFIX = "io.modelcontextprotocol/"
INFO = {
    "serverInfo": {"name": "mtb-study", "version": "2.0.0"},
    "capabilities": {"tools": {}},
}


def tool(name, description, **props):
    return dict(
        name=name,
        description=description,
        inputSchema=dict(
            type="object",
            properties=props,
            required=list(props),
            additionalProperties=False,
        ),
        annotations=dict(
            readOnlyHint=True,
            destructiveHint=False,
            idempotentHint=True,
            openWorldHint=False,
        ),
    )


TOOLS = [
    tool("study_summary", "Count bundled lessons, independent of user progress."),
    tool(
        "search_lessons",
        "Find up to eight matching practice prompts.",
        query=dict(type="string", minLength=1, maxLength=100),
    ),
    tool(
        "get_lesson",
        "Read a numbered practice prompt.",
        number=dict(type="integer", minimum=1, maximum=112),
    ),
    tool(
        "motion_cue",
        "Calculate a 120 Hz board release and camera cut.",
        tick=dict(type="integer", minimum=480, maximum=1200),
    ),
]


def card(i):
    v = CARDS[i]
    return dict(number=int(i), title=v[0], principle=v[2][6:], question=v[3][9:])


import diagnostics
import h26_tools
import h27_tools
import h28_tools

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import bridge280

TOOLS.append(bridge280.schema(tool))

TOOLS.extend(
    [
        tool(
            "engine_lessons",
            "Show lesson numbers for an engine.",
            engine=dict(type="string", enum=list(MTB_Study.ENGINES)),
        ),
        tool(
            "research_module",
            "List five research proposals for a module.",
            module=dict(type="integer", minimum=1, maximum=80),
        ),
        tool(
            "mtb_research_search",
            "Search lessons and unverified research proposals offline.",
            query=dict(type="string", minLength=1, maxLength=256),
        ),
        tool(
            "master_status", "List supported engines and modes for this private build."
        ),
        tool(
            "local_prop_preview",
            "Generate a Shape wireframe, with timing for the requested frame count at 120 Hz.",
            frames=dict(type="integer", minimum=1, maximum=120),
        ),
        tool(
            "evaluate_engines",
            "Run the eight local generators in Native and Hybrid modes. May take several minutes.",
        ),
    ]
)


TOOLS.extend(h26_tools.schemas())
TOOLS.extend(h27_tools.schemas())
TOOLS.extend(h28_tools.schemas())
for definition in TOOLS:
    name = definition["name"]
    definition["outputSchema"] = (h28_tools.output_schema() if name == h28_tools.NAME
                                  else h27_tools.output_schema(name))
h28_tools.freeze(TOOLS)

def call(name, args):
    if name == h28_tools.NAME:
        return h28_tools.call(args)
    if isinstance(name, str) and name in h27_tools.SCHEMAS:
        return h27_tools.call(name,args)
    if isinstance(name, str) and name in h26_tools.SCHEMAS:
        return h26_tools.call(name, args)
    schema = next((t["inputSchema"] for t in TOOLS if t["name"] == name), None)
    if (
        not schema
        or type(args) != dict
        or not set(schema["required"]) <= set(args) <= set(schema["properties"])
    ):
        raise ValueError()
    for k, v in args.items():
        prop = schema["properties"][k]
        if prop["type"] == "number":
            if (
                args["engine"] != "character"
                or type(v) not in (float, int)
                or not prop["minimum"] <= v <= prop["maximum"]
            ):
                raise ValueError()
        elif prop["type"] == "integer":
            if type(v) != int or not prop["minimum"] <= v <= prop["maximum"]:
                raise ValueError()
        elif (
            type(v) != str
            or not v.strip()
            or len(v) > prop.get("maxLength", 100)
            or ("enum" in prop and v not in prop["enum"])
        ):
            raise ValueError()
    if name == bridge280.TOOL:
        bridge280.plan(args["engine"], args["mode"])
        if diagnostics.context is None:
            raise RuntimeError("Attached MASTER required")
        try:
            return bridge280.render(diagnostics.context, args)
        except Exception as exc:
            raise RuntimeError("Preview unavailable") from exc
    if name == "study_summary":
        return dict(lessons=len(CARDS), progress="not accessed")
    if name == "get_lesson":
        return card(f"{args['number']:02}")
    if name == "search_lessons":
        q = args["query"].strip().casefold()
        return dict(
            matches=[
                card(i)
                for i, v in CARDS.items()
                if q in " ".join([v[0], v[2], v[3]]).casefold()
            ][:8]
        )
    if name != "motion_cue":
        return diagnostics.dispatch(name, args, CARDS)
    t = args["tick"]
    return dict(
        tick=t,
        cut=t - 110,
        sample48k=t * 400,
        sample44k=(t * 44100 + 60) // 120,
        hz=120,
    )


class Session:
    legacy = False

    def handle(self, r):
        out = dict(jsonrpc="2.0", id=None)

        def error(code, message, **data):
            e = dict(code=code, message=message)
            if data:
                e["data"] = data
            return dict(out, error=e)

        if type(r) != dict or r.get("jsonrpc") != "2.0" or type(r.get("method")) != str:
            return error(-32600, "Invalid request")
        if "id" not in r:
            return None
        if type(r["id"]) not in (str, int):
            return error(-32600, "Invalid id")
        out["id"] = r["id"]
        m = r["method"]
        p = r.get("params", {})
        if type(p) != dict or type(p.get("_meta", {})) != dict:
            return error(-32602, "Invalid parameters")
        meta = p.get("_meta", {})
        version = meta.get(PREFIX + "protocolVersion")
        if m == "initialize" and version is None:
            if not isinstance(p.get("protocolVersion"), str):
                return error(-32602, "Missing version")
            self.legacy = True
            return dict(out, result=dict(INFO, protocolVersion=OLD))
        if version is not None and version != NEW:
            return error(
                -32022,
                "Unsupported protocol version",
                requested=version,
                supported=[NEW, OLD],
            )
        if version is None and not self.legacy:
            return error(-32602, "Missing protocol metadata")
        if version == NEW and type(meta.get(PREFIX + "clientCapabilities")) != dict:
            return error(-32602, "Missing capabilities")
        if m == "server/discover":
            result = dict(INFO, supportedVersions=[NEW, OLD])
        elif m == "ping":
            result = {}
        elif m == "tools/list":
            result = dict(tools=TOOLS)
        elif m == "tools/call":
            try:
                data = call(p.get("name"), p.get("arguments", {}))
            except ValueError:
                return error(-32602, "Unknown tool or invalid arguments")
            except Exception:
                return error(-32603, "Local diagnostic unavailable")
            images = []
            if p.get("name") == bridge280.TOOL:
                data, images = data
            try:
                data = (h28_tools.validate_output(data) if p.get("name") == h28_tools.NAME
                        else h27_tools.validate_output(p.get("name"),data))
            except (ValueError,KeyError,TypeError):
                return error(-32603,"Tool output schema mismatch")
            result = dict(
                structuredContent=data,
                content=[
                    dict(type="text", text=json.dumps(data, ensure_ascii=True)),
                    *images,
                ],
                isError=False,
            )
        else:
            return error(-32601, "Method not found")
        return dict(out, result=result)


def reject_constant(value):
    raise ValueError("Non-finite number")


def unique_object(pairs):
    out = {}
    for key, value in pairs:
        if key in out:
            raise ValueError("Duplicate JSON key")
        out[key] = value
    return out

def main():
    session = Session()
    while True:
        raw = sys.stdin.buffer.readline(65537)
        if not raw:
            return
        if len(raw) > 65536:
            while raw and not raw.endswith(b"\n"):
                raw = sys.stdin.buffer.readline(65537)
            response = dict(
                jsonrpc="2.0",
                id=None,
                error=dict(code=-32600, message="Message too large"),
            )
        else:
            try:
                response = session.handle(
                    json.loads(raw.decode("utf8"), parse_constant=reject_constant, object_pairs_hook=unique_object)
                )
            except (ValueError, RecursionError):
                response = dict(
                    jsonrpc="2.0",
                    id=None,
                    error=dict(code=-32700, message="Parse error"),
                )
        if response is not None:
            print(json.dumps(response, allow_nan=False), flush=True)


def serve(build, host):
    diagnostics.bind(build, host)
    main()


if __name__ == "__main__":
    main()
