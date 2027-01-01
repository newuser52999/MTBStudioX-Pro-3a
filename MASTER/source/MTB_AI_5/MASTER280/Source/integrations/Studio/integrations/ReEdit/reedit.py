"""Private selective edits on authorised MTB V9 copies."""

import sys, json, os, shutil, tempfile, hashlib, copy, argparse
from pathlib import Path

sys.path[:0] = [
    str(Path(__file__).resolve().parent),
    str(Path(__file__).resolve().parents[1] / "ReCreate"),
]
from recreate import tool, reconstruct, export, relative, digest, regular
from resources import need, analyze, rebuild_tracks, parse
from operations import transform, session_command

REPORT = "MTB_ReCreate60.json"


def encode(x):
    return json.dumps(
        x, sort_keys=True, separators=(",", ":"), allow_nan=False
    ).encode()


def fingerprint(x):
    return hashlib.sha256(encode(x)).hexdigest()


def affected(links, selected):
    inverse = {}
    for a, children in links.items():
        for b in children:
            inverse.setdefault(b, set()).add(a)
    known = set(selected)
    todo = list(known)
    while todo:
        for other in inverse.get(todo.pop(), ()):
            if other not in known:
                known.add(other)
                todo.append(other)
    return sorted(known - set(selected))


def perform(op, selector, value, mode, provider, fn):
    if mode != "local":
        try:
            need(provider is not None, "provider unavailable")
            proposed = provider(op, copy.deepcopy(selector), copy.deepcopy(value))
            if op=="bone":
                need(proposed[0]==value[0],"provider changed bone selection")
            return fn(proposed), "assisted"
        except Exception:
            if mode == "ai":
                raise
    return fn(value), "fallback" if mode == "hybrid" else "local"


def apply(
    editor,
    bridge,
    document,
    dest,
    key,
    plan,
    *,
    preview=False,
    provider=None,
    seal=None,
    budget=512 << 20,
    cancel=None,
):
    def active():
        need(cancel is None or not cancel(), "cancelled")

    active()
    doc = Path(document).resolve(strict=True)
    root = doc.parent
    dest = Path(dest).absolute()
    need(
        not dest.parent.resolve(strict=True).is_relative_to(root)
        and not os.path.lexists(dest),
        "new independent destination required",
    )
    relative(dest.name)
    need(
        plan.keys()
        <= {"selection", "changes", "affected", "mode", "expected", "accept"}
        and plan.get("mode", "local") in ("local", "ai", "hybrid"),
        "plan fields",
    )
    mode = plan.get("mode", "local")
    edits = plan["changes"]
    chosen = plan["selection"]
    need(
        isinstance(edits, list)
        and 0 < len(edits) <= 2048
        and isinstance(chosen, list)
        and len(set(chosen)) == len(chosen)
        and set(chosen) == {e["target"] for e in edits},
        "selection mismatch",
    )
    with tempfile.TemporaryDirectory(prefix=".edit70-", dir=dest.parent) as tmp:
        tmp = Path(tmp)
        work = tmp / "source"
        if seal:
            tool(bridge, "verify", root, seal)
            work.mkdir()
            info = parse((root / REPORT).read_bytes())
            need(
                info["document"] == doc.name and info["project_sha256"] == digest(doc),
                "stale input",
            )
            for name in [doc.name, REPORT, *info["links"]]:
                relative(name)
                target = work / name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(root / name, target)
                need(digest(target) == digest(root / name), "copy drift")
        else:
            reconstruct(bridge, doc, work, "snapshot70")
            info = parse((work / REPORT).read_bytes())
        files = set(info["links"])
        paths = files | {doc.name}
        before = {name: digest(work / name) for name in sorted(paths)}
        if plan.get("expected") is not None:
            need(plan["expected"] == fingerprint(before), "stale project")
        selected = set(chosen) - {"@session"}
        need(selected <= files, "undeclared resource")
        impacted = affected(info["links"], selected)
        if not preview:
            need(
                sorted(plan.get("affected", [])) == impacted,
                "review affected resources first",
            )
        records = {}
        for row in tool(bridge, "list", work / doc.name).splitlines():
            i, name, _ = row.split("\t")
            if i.isdecimal():
                records[name] = i
        used = sum((work / f).stat().st_size for f in selected)
        need(
            used <= budget
            and all((work / p).stat().st_size <= 64 << 20 for p in selected),
            "edit budget",
        )
        commands = []
        routes = []
        for change in edits:
            active()
            need(set(change) == {"target", "op", "select", "value"}, "change fields")
            name, op, sel, value = [
                change[k] for k in ("target", "op", "select", "value")
            ]
            if name == "@session":
                cmd, route = perform(
                    op,
                    sel,
                    value,
                    mode,
                    provider,
                    lambda v: session_command(op, sel, v),
                )
                commands.append(cmd)
            else:
                need(
                    not name.startswith("MTBProp-"),
                    "managed assets require a new recipe",
                )
                path = work / name
                data = path.read_bytes()
                if op == "replace" and type(value) == str:
                    ref = Path(value)
                    need(
                        regular(ref)
                        and ref.is_file()
                        and ref.stat().st_size <= 64 << 20,
                        "replacement file",
                    )
                    value = ref.read_bytes()
                output, route = perform(
                    op,
                    sel,
                    value,
                    mode,
                    provider,
                    lambda v: transform(name, data, op, sel, v),
                )
                need(
                    len(output) <= 64 << 20 and output != data,
                    "empty or excessive change",
                )
                path.write_bytes(output)
            routes.append(route)
        for name in sorted(selected):
            need(digest(work / name) != before[name], "unchanged selected asset")
            if name in records:
                commands.append("asset " + records[name])
            info["operations"][name] = "edited"
        if commands:
            ops = tmp / "commands"
            ops.write_bytes(("\n".join(commands) + "\n").encode())
            result = tmp / "edited.mtb"
            tool(editor, work / doc.name, ops, result)
            os.replace(result, work / doc.name)
        # Only reanalyse changed resources and reverse dependencies. No silent relinking.
        for name in sorted(selected | set(impacted)):
            linked = []

            def edge(ref):
                dep = (Path(name).parent / relative(ref)).as_posix()
                need(dep in files, "undeclared dependency")
                if dep not in linked:
                    linked.append(dep)
                return dep

            path = work / name
            facts = analyze(path, edge)
            need(set(linked) == set(info["links"][name]), "dependency change")
            if name.lower().endswith((".glb", ".gltf")):
                rebuild_tracks(facts, path.parent)
            info["resources"][name] = facts
        for name in selected | set(impacted):
            if name.lower().endswith(".obj"):
                materials = set()
                for d in info["links"][name]:
                    if d.lower().endswith(".mtl"):
                        materials.update(info["resources"][d])
                need(
                    all(
                        m is None or m in materials
                        for m, _ in info["resources"][name]["triangles"]
                    ),
                    "broken material assignment",
                )
        after = {k: digest(work / k) for k in before}
        changed = [k for k in before if before[k] != after[k]]
        need(changed and set(changed) <= selected | {doc.name}, "edit scope")
        report = dict(
            source=fingerprint(before),
            result=fingerprint(after),
            affected=impacted,
            changed=changed,
            hashes={k:{"before":before[k],"after":after[k]} for k in changed},
            unchanged=len(before) - len(changed),
            routes=routes,
            selection=sorted(chosen),
            operations=[
                dict(op=e["op"], target=e["target"], select=e["select"]) for e in edits
            ],
        )
        report["approval"] = fingerprint(report)
        for k, h in before.items():
            need(regular(root / k) and digest(root / k) == h, "original drift")
        if seal:
            tool(bridge, "verify", root, seal)
        if preview:
            return report
        if "accept" in plan:
            need(plan["accept"] == report["approval"], "different preview")
        info["project_sha256"] = after[doc.name]
        info["reedit"] = report
        (work / REPORT).write_bytes(encode(info))
        after[REPORT] = digest(work / REPORT)
        index = tmp / "index"
        index.write_bytes(
            "".join(f"{v}\t{k}\n" for k, v in after.items()).encode("ascii")
        )
        active()
        receipt = tool(bridge, "commit", work / doc.name, dest, key, index)
        return dict(report, receipt=receipt)


class History:
    def __init__(self, bridge):
        self.bridge = bridge
        self.items = []
        self.cursor = -1

    def accept(self, root, receipt):
        tool(self.bridge, "verify", root, receipt)
        self.items[self.cursor + 1 :] = [(root, receipt)]
        self.cursor += 1

    def move(self, direction):
        pos = self.cursor + direction
        need(direction in (-1, 1) and 0 <= pos < len(self.items), "history boundary")
        tool(self.bridge, "verify", *self.items[pos])
        self.cursor = pos
        return self.items[pos][0]


if __name__ == "__main__":
    cli = argparse.ArgumentParser()
    for name in ("build", "document", "destination", "key", "plan"):
        cli.add_argument(name)
    cli.add_argument("--preview", action="store_true")
    cli.add_argument("--receipt")
    cli.add_argument("--archive")
    a = cli.parse_args()

    def binary(name, prog):
        return (
            Path(a.build).resolve()
            / "integrations"
            / name
            / (prog + (".exe" if os.name == "nt" else ""))
        )

    bridge = binary("ReCreate", "rebuild60")
    try:
        plan = parse(Path(a.plan).read_bytes())
        if a.archive:
            need(
                not Path(a.archive)
                .resolve()
                .is_relative_to(Path(a.document).resolve().parent),
                "archive inside source",
            )
        result = apply(
            binary("ReEdit", "edit70"),
            bridge,
            a.document,
            a.destination,
            a.key,
            plan,
            preview=a.preview,
            seal=a.receipt,
        )
        print(json.dumps(result, indent=2), flush=True)
        if a.archive and not a.preview:
            print(export(bridge, a.destination, result["receipt"], a.archive))
    except Exception as error:
        raise SystemExit("Stopped: " + str(error))
