"""Temporary V9 generation and verified RGBA previews over the existing MASTER stdio entry."""

from pathlib import Path
import base64, json, subprocess, tempfile, os
from master80 import need, digest, routes, modes
from windows_host import exe

OPTIONS = routes + ["all"]
COUNTS = dict(zip(routes, (3, 3, 3, 2, 10, 20, 2, 2), strict=True))
TOOL = "preview_engine"
NEW = "2026-07-28"
OLD = "2025-11-25"
META = {
    "io.modelcontextprotocol/protocolVersion": NEW,
    "io.modelcontextprotocol/clientCapabilities": {},
}


def schema(tool):
    definition = tool(
        TOOL,
        "Preview a local V9 generator or compare Native and Hybrid at one seed. No workspace changes.",
        engine=dict(type="string", enum=OPTIONS),
        mode=dict(type="string", enum=modes + ["compare"]),
        seed=dict(type="integer", minimum=0, maximum=4294967295),
        device=dict(type="string", enum=["cpu", "auto", "radeon"]),
    )

    definition["inputSchema"]["properties"]["size"] = dict(
        type="number",
        minimum=0,
        maximum=1,
        description="Character proportion only, default 0.5",
    )
    return definition


def differences(rows):
    a, b = rows
    return sorted(
        k
        for k in a["resources"].keys() | b["resources"].keys()
        if a["resources"].get(k) != b["resources"].get(k)
    )


def plan(engine, mode):
    need(engine in OPTIONS and mode in modes + ["compare"], "Unknown route")
    need(mode != "compare" or engine != "all", "Compare one engine at a time")
    return [
        (k, m)
        for m in (["native", "hybrid"] if mode == "compare" else [mode])
        for k in (routes if engine == "all" else [engine])
    ]


def png(raw):
    from viewport90 import C, G

    buf = C.QByteArray()
    dest = C.QBuffer(buf)
    need(
        dest.open(C.QIODevice.WriteOnly)
        and G.QImage(raw, 512, 288, 2048, G.QImage.Format_RGBA8888).save(dest, "PNG"),
        "Cannot encode thumbnail",
    )
    return dict(
        type="image",
        mimeType="image/png",
        data=base64.b64encode(bytes(buf)).decode("ascii"),
    )


def changed(a, b):
    need(len(a) == len(b) == 512 * 288 * 4, "Bad comparison dimensions")
    return sum(
        x != y
        for x, y in zip(memoryview(a).cast("I"), memoryview(b).cast("I"), strict=True)
    )


def render(ctx, args):
    from live160 import run, pin_source, command
    from review200 import selection, raster, process, sha

    t, host, pin = ctx
    gen = t.s.gen
    preview = exe(t.build, "mtb_preview200")
    watched = {
        p: digest(p)
        for p in (
            host,
            gen,
            t.reader,
            t.p,
            t.export,
            preview,
            host.parent / "Master80" / gen.name,
        )
    }
    need(
        watched[host] == pin
        and watched[gen] == watched[host.parent / "Master80" / gen.name],
        "Unexpected worker",
    )
    key, mode, seed, device = [args[k] for k in ("engine", "mode", "seed", "device")]
    expected = plan(key, mode)
    inputs = []
    rows = []
    checks = []
    with tempfile.TemporaryDirectory(prefix="MTB-Preview-") as tmp:
        for part in (["native", "hybrid"] if mode == "compare" else [mode]):
            root = Path(tmp) / ("sample-" + part)
            generation = run(
                t.build, host, part, key, root, seed=seed, size=args.get("size")
            )
            doc = root / "Project.mtbx"
            project, _, check = pin_source(t.export, doc)
            command(t.reader, "strict", doc)
            need(
                generation["document"] == digest(doc)
                and doc.read_bytes().splitlines()[0] == b"MTBHYBRID 9",
                "Invalid V9 output",
            )
            for route, actual, take, path in selection(project):
                r = generation["results"][route]
                need(
                    actual == part and take == 1 and r["files"] == COUNTS[route],
                    "Receipt mismatch",
                )
                prefix = path.rsplit("/", 1)[0] + "/"
                resources = {
                    k[len(prefix) :]: h
                    for k, h in project.pins.items()
                    if k.startswith(prefix)
                }
                need(len(resources) == r["files"], "Preview inventory changed")
                data = raster(root / path)
                inputs.append(data)
                rows.append(
                    dict(
                        engine=route,
                        resources=resources,
                        mode=part,
                        take=take,
                        resource=project.pins[path],
                        input=sha(data),
                        document=generation["document"],
                        **r
                    )
                )
            check()
            checks.append(check)
        need([(r["engine"], r["mode"]) for r in rows] == expected, "Incomplete batch")
        info, images = process(preview, inputs, device)
        for r, img in zip(rows, images, strict=True):
            r["output"] = sha(img)
        for check in checks:
            check()
        need(all(digest(p) == h for p, h in watched.items()), "Executable changed")
        report = dict(
            seed=seed,
            format=9,
            host=pin,
            generator=watched[gen],
            items=rows,
            device=info,
            size=args.get("size", 0.5) if key == "character" else None,
            changedFiles=differences(rows) if mode == "compare" else None,
            changedPixels=changed(*images) if mode == "compare" else None,
        )
        return report, [png(image) for image in images]


def rpc(method, params, ident=1, legacy=False):
    return json.dumps(
        dict(
            jsonrpc="2.0",
            id=ident,
            method=method,
            params=params if legacy else dict(params, _meta=META),
        )
    )


def call(args, ident=1, legacy=False):
    return rpc("tools/call", dict(name=TOOL, arguments=args), ident, legacy)


def exchange(host, lines):
    proc = subprocess.run(
        [host, "--mtb-study-mcp"],
        input=("\n".join(lines) + "\n").encode(),
        capture_output=True,
        timeout=1200,
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
    )
    need(
        proc.returncode == 0 and 0 < len(proc.stdout) <= 10 * 1024 * 1024,
        "MCP application failed",
    )
    return [json.loads(line) for line in proc.stdout.splitlines()]


def decode(message, args, host, build):
    from viewport90 import G
    from review200 import validate, sha

    need(
        message.get("jsonrpc") == "2.0"
        and message.get("id") == 1
        and "result" in message,
        "No valid preview. Check the device and generator.",
    )
    result = message["result"]
    text, *parts = result["content"]
    need(
        result["isError"] is False and text["type"] == "text",
        "Invalid preview response",
    )
    report = json.loads(text["text"])
    rows = report["items"]
    info = report["device"]
    need(
        report["host"] == digest(host)
        and report["generator"] == digest(exe(build, "mtb_generate"))
        and info["worker"] == digest(exe(build, "mtb_preview200")),
        "Wrong build",
    )
    need(
        report["size"]
        == (args.get("size", 0.5) if args["engine"] == "character" else None)
        and report["seed"] == args["seed"]
        and report["format"] == 9
        and [(r["engine"], r["mode"]) for r in rows]
        == plan(args["engine"], args["mode"]),
        "Wrong engine response",
    )
    backend = args["device"]
    if backend == "auto":
        need(info["backend"] in ("cpu", "radeon"), "Unknown device")
    else:
        need(
            info["backend"] == backend and info["fallback"] is None,
            "Unexpected CPU fallback",
        )
    validate(info, info["backend"], len(rows))
    images = []
    for item, part in zip(rows, parts, strict=True):
        need(
            part["type"] == "image" and part["mimeType"] == "image/png", "Missing image"
        )
        raw = base64.b64decode(part["data"], validate=True)
        need(
            raw[:8] == b"\x89PNG\r\n\x1a\n" and raw[16:24] == b"\0\0\2\0\0\0\1\x20",
            "Invalid image size",
        )
        image = G.QImage.fromData(raw, "PNG").convertToFormat(G.QImage.Format_RGBA8888)
        pixels = (
            bytes(image.constBits())[: 512 * 288 * 4] if not image.isNull() else b""
        )
        need(
            len(pixels) == 512 * 288 * 4
            and sha(pixels) == item["output"]
            and len(item["resources"]) == item["files"] == COUNTS[item["engine"]]
            and item["resource"] in item["resources"].values()
            and all(len(v) == 64 for v in item["resources"].values()),
            "Preview bytes changed",
        )
        images.append(pixels)
    need(
        report["changedFiles"]
        == (differences(rows) if args["mode"] == "compare" else None)
        and report["changedPixels"]
        == (changed(*images) if args["mode"] == "compare" else None),
        "Comparison changed",
    )
    return report, images


def request(host, build, args):
    (msg,) = exchange(host, [call(args)])
    return decode(msg, args, host, build)
