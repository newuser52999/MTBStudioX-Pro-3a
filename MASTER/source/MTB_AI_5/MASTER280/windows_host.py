"""Build the entry adapter against a private WindowsNext snapshot, off-tree."""

import hashlib, json, os, shutil, subprocess, tempfile, sys
from pathlib import Path


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def exe(directory, name):
    for d in (directory / "Release", directory):
        p = d / (name + (".exe" if os.name == "nt" else ""))
        if p.is_file():
            return p
    raise FileNotFoundError(name)


def windows_tree(src):
    src = src.resolve(strict=True)
    if (src / "WindowsNext").is_dir():
        src = src / "WindowsNext"
    if not (src / "Source/AppShell/main.cpp").is_file():
        raise ValueError("Missing WindowsNext AppShell")
    return src


def snapshot(src, dst):
    ignore = {
        ".git",
        ".vs",
        "node_modules",
        "cmakefiles",
        "build",
        "debug",
        "release",
        "out",
        "x64",
        "__pycache__",
        "verifiedweights",
        "weights",
        "learning",
        "privatecandidates",
    }

    def skip(root, names):
        ignored = []
        for name in names:
            item = Path(root) / name
            if (
                name.lower() in ignore
                or name.lower().startswith(("build-", "cmake-build-"))
                or item.suffix.lower()
                in (
                    ".pdb",
                    ".ilk",
                    ".obj",
                    ".exe",
                    ".dll",
                    ".bin",
                    ".jsonl",
                    ".sqlite",
                    ".sqlite3",
                    ".db",
                    ".pth",
                    ".safetensors",
                    ".gguf",
                    ".onnx",
                    ".pt",
                    ".ckpt",
                )
            ):
                ignored.append(name)
            elif (
                item.is_symlink()
                or getattr(item.lstat(), "st_file_attributes", 0) & 1024
            ):
                raise ValueError(f"Refusing linked source {item}")
        return ignored

    shutil.copytree(src, dst, ignore=skip)


def attach(src, build, kit, jobs, fixture=False):
    src = windows_tree(src)
    if build.is_relative_to(src):
        raise ValueError("Separate build required")
    if not fixture and os.name != "nt":
        raise RuntimeError("Use Windows for the native application")
    work = build / "windows-build"
    copy = build / "windows-source" / "WindowsNext"
    worker = exe(build, "mtb_generate")
    verify = exe(build / "storage", "mtb_project")
    seal = exe(build / "storage", "mtb_preserve")
    entry = Path("Source/AppShell/main.cpp")
    watch = [
        entry,
        Path("CMakeLists.txt"),
        Path("Source/Core/hybrid_engine.hpp"),
        Path("Tests/hybrid_engine_test.cpp"),
        Path("Source/AppShell/local_ai_panel.hpp"),
    ]
    initial = {str(p): sha(src / p) for p in watch if (src / p).is_file()}
    snapshot(src, copy)
    projection = []
    if not fixture:
        from project_shell import project

        for provider in ("GeometryProviderRegistry", "HybridAI", "UpscaleRegistry"):
            dep = src.parent / "integrations" / provider
            if not dep.is_dir():
                dep = kit / "Source/integrations" / provider
            if dep.is_symlink() or getattr(dep.lstat(), "st_file_attributes", 0) & 1024:
                raise ValueError("Linked integration directory")
            snapshot(dep, copy.parent / "integrations" / provider)
        projected = build / "StudioShell"
        project(projected, sys.executable, build, copy / "Source/AppShell")
        projection = ["-DSTUDIO80_ENTRY=" + (projected / "main.cpp").as_posix()]
    hook = kit / "Source/integrations/Master/Windows/Attach.cmake"
    subprocess.run(
        [
            "cmake",
            "-S",
            copy,
            "-B",
            work,
            "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_PROJECT_MTBStudioXNext_INCLUDE=" + hook.as_posix(),
            "-DMTB80_WORKER=" + worker.as_posix(),
            "-DMTB160_BUILD=" + build.as_posix(),
            "-DMTB160_PYTHON=" + Path(sys.executable).as_posix(),
            *projection,
        ],
        check=True,
    )
    if not (work / "mtb80_entry.cpp").is_file():
        raise ValueError("No supported entry point")
    subprocess.run(
        [
            "cmake",
            "--build",
            work,
            "--config",
            "Release",
            "--parallel",
            str(jobs),
            "--target",
            "mtbstudiox_pro",
        ],
        check=True,
    )
    app = exe(work, "mtbstudiox_pro" if fixture else "MTBStudioX Pro")
    installed = exe(app.parent / "Master80", "mtb_generate")
    if sha(installed) != sha(worker):
        raise ValueError("Worker copy differs")
    if any(sha(src / p) != h or sha(copy / p) != h for p, h in initial.items()):
        raise ValueError("Watched source changed")
    if not fixture:
        from reader_check import reader_probe

        reader = reader_probe(copy, build, kit, jobs)
    rows = []
    with tempfile.TemporaryDirectory(dir=build, prefix="routes-") as td:
        for mode in ("native", "ai", "hybrid"):
            out = Path(td) / ("Project " + mode)
            subprocess.run(
                [app, "--master80", out, mode, "all"], cwd=work, check=True, timeout=600
            )
            doc = out / "Project.mtbx"
            subprocess.run([verify, "verify", doc], check=True)
            subprocess.run([seal, "verify", doc], check=True)
            if not fixture:
                subprocess.run([reader, doc], check=True, timeout=240)
            groups = list((out / "Generated").iterdir())
            expected = "character shape text3d stage asset video movie music".split()
            if len(groups) != 8:
                raise ValueError("Wrong engine count")
            for route in expected:
                (group,) = [g for g in groups if g.name.endswith(f"-{route}-{mode}-1")]
                files = {
                    p.name: sha(p)
                    for p in group.iterdir()
                    if p.is_file() and p.stat().st_size
                }
                expected_count = [3, 3, 3, 2, 10, 20, 2, 2][expected.index(route)]
                if (
                    len(files) != expected_count
                    or len(list(group.iterdir())) != expected_count
                ):
                    raise ValueError("Generator file count mismatch: " + route)
                rows.append(dict(mode=mode, engine=route, files=files))
    report = dict(
        fixture=fixture,
        source=initial,
        app=str(app),
        project=str(verify),
        preserve=str(seal),
        worker=str(installed),
        hashes={str(p): sha(p) for p in (app, verify, seal, installed)},
        routes=rows,
    )
    record = build / ("fixture.json" if fixture else "windows.json")
    with record.open("x", encoding="utf8") as f:
        json.dump(report, f, indent=2)
    print("Verified", len(rows), "engine and mode combinations", record)
    return record
