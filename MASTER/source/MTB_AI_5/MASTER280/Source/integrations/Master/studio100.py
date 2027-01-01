"""Authorised V9 projects only. Run with Python -I -B in a private workspace."""

import argparse, json, sys, tempfile, subprocess, re
from pathlib import Path

base = Path(__file__).resolve().parent
sys.path.insert(0, str(base.parent / "Studio/integrations/ReEdit"))
from reedit import (
    fingerprint,
    apply,
    tool,
    need,
    digest,
    reconstruct,
    export,
    History,
    relative,
    regular,
    REPORT,
)
from recreate import local

routes = "character shape text3d stage asset video movie music".split()
modes = ["native", "ai", "hybrid"]


class Studio:
    def __init__(self, build, config="Release"):
        def binary(directory, name):
            root = Path(build).resolve() / directory
            for sub in (".", config):
                exe = root / sub / (name + (".exe" if sys.platform == "win32" else ""))
                if exe.is_file():
                    return exe
            raise FileNotFoundError(name)

        self.gen = binary(".", "mtb_generate")
        self.bridge = binary("studio/integrations/ReCreate", "rebuild60")
        self.editor = binary("studio/integrations/ReEdit", "edit70")
        self.project = binary("storage", "mtb_project")

    def generate(self, folder, mode, route="all", seed=42, size=None, prompt=None):
        need(mode in modes and route in routes + ["all"], "unknown route")
        need(type(seed) == int and 0 <= seed < 2**64, "seed range")
        args = [self.gen, Path(folder).absolute(), mode, route]
        if prompt is not None:
            need(route in routes[2:] and prompt.strip(), "unsupported prompt")
            args.append(prompt)
        if size is not None:
            need(route == "character" and 0 <= size <= 1, "character proportion")
            args.extend(["--size", str(size)])
        result = subprocess.run(
            [*args, "--seed", str(seed)], capture_output=True, timeout=900
        )
        need(result.returncode == 0, result.stderr.decode(errors="replace")[:1024])
        records = {}
        for name, n, learned, fallback in re.findall(
            r"^(\w+) files=(\d+) accepted=(\d+) fallback=([01])",
            result.stdout.decode(errors="replace"),
            re.M,
        ):
            records[name] = dict(
                files=int(n), learned=int(learned), fallback=bool(int(fallback))
            )
        need(
            list(records) == (routes if route == "all" else [route]),
            "incomplete generation",
        )
        return records

    def inventory(self, root):
        return [
            relative(row.split("\t")[1])
            for row in tool(
                self.bridge, "list", Path(root) / "Project.mtb"
            ).splitlines()
            if row.split("\t")[0].isdecimal()
        ]

    def rebuild(self, source, dest):
        return reconstruct(
            self.bridge, Path(source) / "Project.mtb", dest, "recreate100"
        )

    def revise(
        self,
        source,
        dest,
        seal,
        take,
        mode,
        seed=42,
        size=None,
        prompt=None,
        approval=None,
        budget=512 << 20,
        inspect_candidate=None,
    ):
        root = Path(source).resolve(strict=True)
        need(type(budget) == int and 0 < budget <= 512 << 20, "invalid staging budget")
        tool(self.bridge, "verify", root, seal)
        match = re.fullmatch(r"[0-9]+-([a-z0-9]+)-(native|ai|hybrid)-[1-9][0-9]*", take)
        need(
            match and match[1] in routes, "select a generated take by exact folder name"
        )
        route = match[1]
        prefix = "Generated/" + take + "/"
        old = {
            p[len(prefix) :]: p for p in self.inventory(root) if p.startswith(prefix)
        }
        need(old and all("/" not in name for name in old), "missing take")
        need(
            sum(local(root, p).stat().st_size for p in old.values()) <= budget,
            "take exceeds budget",
        )
        parent = Path(dest).absolute().parent.resolve(strict=True)
        need(not parent.is_relative_to(root), "separate revision required")
        with tempfile.TemporaryDirectory(dir=parent, prefix=".generate-") as tmp:
            candidate = Path(tmp) / "candidate"
            stats = self.generate(candidate, mode, route, seed, size, prompt)
            files = self.inventory(candidate)
            new = {Path(p).name: local(candidate, p) for p in files}
            need(
                len(files) == len(new) == stats[route]["files"]
                and new.keys() == old.keys(),
                "layout changed, use an independent take",
            )
            changed = {
                name: str(new[k])
                for k, name in sorted(old.items())
                if digest(local(root, name)) != digest(new[k])
            }
            need(changed, "identical output, keep original")
            need(
                sum(Path(v).stat().st_size for v in changed.values()) <= budget,
                "new output budget",
            )
            plan = dict(
                selection=list(changed),
                changes=[
                    dict(target=k, op="replace", select="whole", value=v)
                    for k, v in changed.items()
                ],
            )
            recipe = dict(
                generator=stats,
                mode=mode,
                seed=seed,
                take=take,
                size=size,
                prompt=prompt,
            )
            args = (
                self.editor,
                self.bridge,
                root / "Project.mtb",
                dest,
                "g" + fingerprint(recipe)[:30],
                plan,
            )
            report = apply(*args, preview=True, seal=seal, budget=budget)
            if inspect_candidate is not None and approval is None:
                inspect_candidate(root,changed)
            token = fingerprint([seal, recipe, report["approval"]])
            if approval is not None:
                need(approval == token, "stale approval")
                plan.update(
                    affected=report["affected"],
                    expected=report["source"],
                    accept=report["approval"],
                )
                report = apply(*args, seal=seal, budget=budget)
            return dict(report, **recipe, approval=token)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("build")
    p.add_argument("--config", default="Release")
    actions = p.add_subparsers(dest="action", required=True)
    for name in ["generate", "rebuild", "revise", "verify", "export"]:
        c = actions.add_parser(name)
        if name != "generate":
            c.add_argument("source", type=Path)
        if name != "verify":
            c.add_argument("dest", type=Path)
        if name in ("revise", "verify", "export"):
            c.add_argument("seal")
        if name == "revise":
            c.add_argument("take")
            c.add_argument("--approval")
        if name == "generate":
            c.add_argument("--route", choices=routes + ["all"], default="all")
        if name in ("generate", "revise"):
            c.add_argument("mode", choices=modes)
            c.add_argument("--seed", type=int, default=42)
            c.add_argument("--size", type=float)
            c.add_argument("--prompt")
    a = vars(p.parse_args())
    studio = Studio(a.pop("build"), a.pop("config"))
    action = a.pop("action")
    if action == "verify":
        tool(studio.bridge, "verify", a["source"], a["seal"])
        subprocess.run(
            [studio.project, "verify", a["source"] / "Project.mtb"], check=True
        )
        return
    if action == "export":
        result = export(studio.bridge, a["source"], a["seal"], a["dest"])
    else:
        if action == "generate":
            a["folder"] = a.pop("dest")
        result = getattr(studio, action)(**a)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
