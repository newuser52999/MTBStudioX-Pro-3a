"""Private Studio ReCreate driver. Uses a trusted, exclusive project directory."""

import argparse, hashlib, json, os, shutil, subprocess, sys, tempfile, zipfile, stat
from pathlib import Path
from collections import deque

sys.path.insert(0, str(Path(__file__).resolve().parent))
from resources import analyze, need, rebuild_tracks


def digest(path):
    with path.open("rb") as f:
        h = hashlib.sha256()
        for block in iter(lambda: f.read(1048576), b""):
            h.update(block)
        return h.hexdigest()


def regular(p):
    if p.is_symlink():
        return False
    try:
        s = p.lstat()
    except FileNotFoundError:
        return False
    return not (getattr(s, "st_file_attributes", 0) & 0x400)


def relative(name):
    need(
        isinstance(name, str) and 0 < len(name) <= 512 and name.isascii(),
        "path encoding",
    )
    need(all(32 <= ord(c) < 127 and c not in '\\:"<>|?*%' for c in name), "unsafe path")
    for part in name.split("/"):
        need(
            part
            and not part.endswith((" ", "."))
            and part.partition(".")[0].strip().lower()
            not in {
                "con",
                "aux",
                "prn",
                "nul",
                "conin$",
                "conout$",
                *["com" + str(i) for i in range(10)],
                *["lpt" + str(i) for i in range(10)],
            },
            "path alias",
        )
    return name


def local(root, name):
    file = root
    for part in relative(name).split("/"):
        file = file / part
        need(
            not file.is_symlink() and (not file.exists() or regular(file)),
            "linked resource",
        )
    return file


def tool(exe, *args):
    r = subprocess.run([str(exe), *map(str, args)], capture_output=True, timeout=900)
    need(r.returncode == 0, r.stderr.decode(errors="replace")[:1024])
    return r.stdout.decode("ascii").rstrip("\r\n")


def fingerprint(value):
    if value.lower().startswith("sha256:"):
        value = value[7:]
    return (
        value.lower()
        if len(value) == 64 and all(c in "0123456789abcdefABCDEF" for c in value)
        else None
    )


def reconstruct(
    exe,
    document,
    destination,
    key,
    mode="local",
    provider=None,
    recovery=None,
    budget=8 << 30,
):
    """provider(name, SHA256) returns proposed bytes from an authorised local source."""
    doc = Path(document).absolute()
    need(regular(doc) and doc.is_file(), "missing project")
    root = doc.parent.resolve()
    dest = Path(destination).absolute()
    parent = dest.parent.resolve(strict=True)
    dest = parent / relative(dest.name)
    need(
        not parent.is_relative_to(root) and not os.path.lexists(dest),
        "use a new separate destination",
    )
    need(mode in ("local", "ai", "hybrid"), "invalid mode")
    if recovery is not None:
        recovery = Path(recovery).resolve(strict=True)
    need(mode != "ai" or provider is not None, "AI provider required")
    with tempfile.TemporaryDirectory(prefix=".recreate-", dir=parent) as tmp:
        work = Path(tmp) / "project"
        work.mkdir()
        sources = {}
        created = {}
        pending = deque()
        names = {}
        catalog = {}
        links = {}
        facts = {}
        size = 0
        report = "MTB_ReCreate60.json"

        def queue(name):
            name = relative(name)
            need(name.lower() != report.lower(), "reserved report path")
            need(names.setdefault(name.lower(), name) == name, "case collision")
            if name not in links:
                need(len(links) < 100000, "resource count")
                links[name] = []
                pending.append(name)
            return name

        def record(source, out):
            nonlocal size
            need(regular(source) and source.is_file(), "resource required")
            size += source.stat().st_size
            need(size <= budget, "staging limit")
            before = digest(source)
            with source.open("rb") as f, out.open("xb") as g:
                shutil.copyfileobj(f, g, 1 << 20)
            need(before == digest(out), "input changed")
            need(
                sources.setdefault(source, before) == before,
                "source changed during recovery",
            )

        relative(doc.name)
        need(doc.name.lower() != report.lower(), "reserved document name")
        staged = work / doc.name
        record(doc, staged)
        names[doc.name.lower()] = doc.name
        for line in tool(exe, "list", staged).splitlines():
            ident, name, expected = line.split("\t")
            need(name != doc.name, "document alias")
            queue(name)
            if ident.isdecimal():
                need(name not in catalog, "repeated catalogue path")
                catalog[name] = (ident, expected)
        while pending:
            name = pending.popleft()
            src = local(root, name)
            out = work / name
            out.parent.mkdir(parents=True, exist_ok=True)
            ident, expected = catalog.get(name, ("", ""))
            sha = fingerprint(expected)

            def edge(target):
                child = queue((Path(name).parent / relative(target)).as_posix())
                if child not in links[name]:
                    links[name].append(child)
                return child

            managed = ident and name == "MTBProp-" + ident + "/model.glb"
            if managed:
                recipe = edge("recipe.mtb")
                recipe_path = local(root, recipe)
                need(
                    recipe_path.is_file() and recipe_path.stat().st_size <= 16384,
                    "missing recipe",
                )
                sources[recipe_path] = digest(recipe_path)
            if src.is_file() and (not sha or digest(src) == sha):
                record(src, out)
                created[name] = "preserved"
            else:
                need(not src.exists() or src.is_file(), "non-file")
                ok = False
                if mode != "local" and provider and sha:
                    try:
                        data = provider(name, sha)
                        need(
                            isinstance(data, bytes)
                            and len(data) <= 128 << 20
                            and hashlib.sha256(data).hexdigest() == sha,
                            "AI fidelity mismatch",
                        )
                    except Exception:
                        if mode == "ai":
                            raise
                    else:
                        size += len(data)
                        need(size <= budget, "staging limit")
                        with out.open("xb") as f:
                            f.write(data)
                        ok = True
                        created[name] = "assisted-exact"
                if not ok:
                    need(mode != "ai", "no exact AI result")
                    if managed:
                        rebuilt, checksum = tool(
                            exe, "generate", recipe_path, out
                        ).split()
                        need(
                            rebuilt == ident
                            and expected
                            and (expected == checksum or sha == digest(out)),
                            "recipe mismatch",
                        )
                        size += out.stat().st_size
                        need(size <= budget, "staging limit")
                        created[name] = "regenerated"
                    else:
                        need(sha and recovery, "missing or changed resource " + name)
                        blob = local(recovery, sha)
                        record(blob, out)
                        created[name] = "restored"
            if sha:
                need(digest(out) == sha, "recovery digest mismatch")
            facts[name] = analyze(out, edge)
        for name, info in facts.items():
            if name.lower().endswith((".gltf", ".glb")):
                rebuild_tracks(info, (work / name).parent)
            if name.lower().endswith(".obj"):
                mats = set()
                for dep in links[name]:
                    if dep.lower().endswith(".mtl"):
                        mats.update(facts[dep])
                need(
                    all(tag is None or tag in mats for tag, _ in info["triangles"]),
                    "unresolved material",
                )
        report_data = {
            "schema": 1,
            "mode": mode,
            "document": doc.name,
            "project_sha256": sources[doc],
            "operations": created,
            "links": links,
            "resources": facts,
        }
        encoded = json.dumps(
            report_data, sort_keys=True, allow_nan=False, separators=(",", ":")
        ).encode()
        need(
            len(encoded) <= 128 << 20 and len(encoded) + size <= budget, "report limit"
        )
        (work / report).write_bytes(encoded)
        index = Path(tmp) / "index"
        with index.open("w", encoding="ascii", newline="\n") as f:
            for name in sorted([doc.name, report, *links]):
                f.write(digest(work / name) + "\t" + name + "\n")
        for source, baseline in sources.items():
            need(regular(source) and digest(source) == baseline, "source drift")
        return tool(exe, "commit", staged, dest, key, index)


def export(exe, root, seal, archive):
    root = Path(root).resolve(strict=True)
    target = Path(archive).absolute()
    need(
        not target.parent.resolve().is_relative_to(root)
        and not os.path.lexists(target),
        "archive destination",
    )
    tool(exe, "verify", root, seal)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        temp = Path(tmp) / "export.zip"
        with zipfile.ZipFile(temp, "x", zipfile.ZIP_DEFLATED, compresslevel=5) as z:
            for item in sorted(root.rglob("*")):
                if item.is_file():
                    z.write(item, item.relative_to(root).as_posix())
        with zipfile.ZipFile(temp) as z:
            need(z.testzip() is None, "archive CRC")
            for name in z.namelist():
                with z.open(name) as f:
                    h = hashlib.sha256()
                    for block in iter(lambda: f.read(1 << 20), b""):
                        h.update(block)
                    need(h.hexdigest() == digest(root / name), "export mismatch")
        tool(exe, "verify", root, seal)
        os.link(temp, target)
    return digest(target)


if __name__ == "__main__":
    cli = argparse.ArgumentParser()
    cli.add_argument("bridge", type=Path)
    cli.add_argument("document", type=Path)
    cli.add_argument("destination", type=Path)
    cli.add_argument("key")
    cli.add_argument("--recovery", type=Path)
    cli.add_argument("--archive", type=Path)
    a = cli.parse_args()
    try:
        if a.archive:
            need(
                not a.archive.resolve().is_relative_to(a.document.parent.resolve())
                and not a.archive.resolve().is_relative_to(a.destination.resolve())
                and not os.path.lexists(a.archive),
                "separate new archive required",
            )
        result = reconstruct(
            a.bridge.resolve(), a.document, a.destination, a.key, recovery=a.recovery
        )
        print("Project receipt", result, flush=True)
        if a.archive:
            print(
                "Export SHA-256",
                export(a.bridge.resolve(), a.destination, result, a.archive),
            )
    except Exception as error:
        raise SystemExit("Stopped: " + str(error))
