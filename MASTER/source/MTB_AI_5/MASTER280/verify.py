"""Private standalone build, no install or checkout changes."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from windows_host import attach, windows_tree, exe
from check_edit import trial
import argparse, hashlib, json, os, subprocess, tempfile
import xml.etree.ElementTree as ET

base = Path(__file__).resolve().parent


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def check():
    rows = json.loads((base / "SHA256.json").read_text(encoding="utf8"))
    for name, expected in rows.items():
        path = base / name
        if path.is_symlink() or not path.is_file() or sha(path) != expected:
            raise SystemExit(f"Source mismatch {name}")
    print("Verified", len(rows), "packaged files", flush=True)


def snapshot(folder):
    if folder is None:
        return {}
    if not folder.is_dir() or folder.is_symlink():
        raise SystemExit("Expected a local profile directory")
    result = {}
    for file in sorted(folder.rglob("*")):
        if file.is_symlink() or getattr(file.lstat(), "st_file_attributes", 0) & 1024:
            raise SystemExit("Profile contains a link or reparse point")
        if file.is_file():
            result[file.relative_to(folder)] = sha(file)
    if not result:
        raise SystemExit("Empty profile")
    return result


def run(*cmd):
    subprocess.run([os.fspath(v) for v in cmd], check=True)


def check_mcp(build, linked):
    run(sys.executable, "-I", "-B", base / "check_takes.py", build, linked["app"])
    run(
        sys.executable,
        "-I",
        "-B",
        base / "StudyMCP" / "check.py",
        linked["app"],
        build / "mcp-results.json",
    )
    with (build / "MCP-local.json").open("x", encoding="utf8") as f:
        json.dump(
            {
                "mcpServers": {
                    "MTBStudy": {"command": linked["app"], "args": ["--mtb-study-mcp"]}
                }
            },
            f,
            indent=2,
        )


def native_tests(build, app, first, label, last=160):
    app = Path(app).resolve(strict=True)
    worker = exe(app.parent / "Master80", "mtb_generate")
    image_pin, worker_pin = sha(app), sha(worker)
    if worker_pin != sha(exe(build, "mtb_generate")):
        raise RuntimeError("Mismatched worker")
    subprocess.run([app, "--menu160-check"], check=True, timeout=60)
    report = build / (label + str(last) + ".jsonl")
    with report.open("x", encoding="utf8") as proof:
        for n in range(first, last + 1):
            if n < 121:
                run(
                    sys.executable,
                    "-I",
                    "-B",
                    base / "accept120.py",
                    str(n),
                    build,
                    "Release",
                    app,
                )
            else:
                run(
                    sys.executable,
                    "-I",
                    "-B",
                    base / "accept160.py",
                    str(n),
                    build,
                    app,
                    "Release",
                )
            if sha(app) != image_pin or sha(worker) != worker_pin:
                raise RuntimeError("Host or worker changed during verification")
            print(
                json.dumps(dict(version=n, host=image_pin, worker=worker_pin)),
                file=proof,
                flush=True,
            )
    print("Verified native commands", report, flush=True)


def preview_tests(build, app, backend, end=200):
    from review200 import validate
    from master80 import routes, modes

    app = Path(app).resolve(strict=True)
    generator = exe(app.parent / "Master80", "mtb_generate")
    preview = exe(build, "mtb_preview200")
    bins = {
        p: sha(p)
        for p in (
            app,
            generator,
            preview,
            exe(build, "mtb_generate"),
            exe(build / "storage", "mtb_reopen"),
            exe(build / "export", "mtb_export"),
        )
    }
    if bins[generator] != bins[exe(build, "mtb_generate")]:
        raise RuntimeError("Mixed builds")
    if end not in (200, 240, 280):
        raise ValueError("Unknown verification range")
    label = {200: "preview200", 240: "transfer240", 280: "mcp280"}[end]
    report = build / (label + "-" + backend + ".jsonl")
    print(f"V{end-39} to V{end}", backend, report, flush=True)
    identity = None
    results = []
    with report.open("x", encoding="utf8") as stream:
        for n in range(end - 39, end + 1):
            raw = subprocess.check_output(
                [
                    sys.executable,
                    "-I",
                    "-B",
                    base / f"accept{end}.py",
                    str(n),
                    build,
                    app,
                    backend,
                ],
                timeout=1800,
            )
            rec = json.loads(raw)
            info = rec["device"]
            validate(info, backend, len(rec["items"]))
            if (
                not rec["items"]
                or rec["version"] != n
                or rec["host"] != bins[app]
                or rec["generator"] != bins[generator]
                or info["worker"] != bins[preview]
                or info["fallback"] is not None
                or any(sha(p) != h for p, h in bins.items())
            ):
                raise RuntimeError("Invalid preview receipt")
            current = (info["vendor"], info["device"], info["driver"])
            if end == 280:
                from bridge280 import plan, COUNTS

                mode = (modes + ["compare", "hybrid"])[(n - 241) // 8]
                engine = "all" if n == 280 else routes[(n - 241) % 8]
                if (
                    rec["action"] != mode
                    or rec["format"] != 9
                    or rec["seed"] != (4294967295 if n == 273 else n)
                ):
                    raise RuntimeError("Unexpected MCP parameters")
                if [(i["engine"], i["mode"]) for i in rec["items"]] != plan(
                    engine, mode
                ):
                    raise RuntimeError("Unexpected MCP route")
                if any(
                    i["fallback"]
                    or i["files"] != COUNTS[i["engine"]]
                    or (i["learned"] > 0) != (i["mode"] != "native")
                    for i in rec["items"]
                ):
                    raise RuntimeError("Missing engine results")
                if backend == "radeon" and not info["driver"]:
                    raise RuntimeError("Missing Radeon driver identity")
                if mode == "compare" and not 0 <= rec["changedPixels"] <= 512 * 288:
                    raise RuntimeError("Incomplete paired preview")
            if end == 240:
                expected = routes[n - 225] if 225 <= n <= 232 else "restore"
                if rec["action"] != expected or len(rec["archive"]) != 64:
                    raise RuntimeError("Unexpected package operation")
                if expected == "restore":
                    out = rec["exportDevice"]
                    validate(out, backend, len(rec["items"]))
                    if (
                        (out["vendor"], out["device"], out["driver"]) != current
                        or out["fallback"] is not None
                        or out["worker"] != bins[preview]
                    ):
                        raise RuntimeError("Inconsistent archive preview")
            if identity is not None and current != identity:
                raise RuntimeError("Device changed")
            identity = current
            results.append(rec)
            print(json.dumps(rec, sort_keys=True), file=stream, flush=True)
            print("PASS V" + str(n), backend, flush=True)
    grid = [
        (item["engine"], item["mode"]) for row in results[:24] for item in row["items"]
    ]
    if (
        grid != [(r, m) for m in modes for r in routes]
        or [r["engine"] for r in results[-1]["items"]] != routes
    ):
        raise RuntimeError("Incomplete preview coverage")
    if end == 240 and [row["items"][0]["engine"] for row in results[24:32]] != routes:
        raise RuntimeError("Incomplete selected exports")
    print("Verified", len(results), label, backend, sha(report), flush=True)
    return report


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=Path)
    parser.add_argument(
        "--master", type=Path, help="Local WindowsNext directory or containing checkout"
    )
    parser.add_argument(
        "--profile", type=Path, help="Optional read-only before and after comparison"
    )
    parser.add_argument(
        "--radeon",
        action="store_true",
        help="Require a physical AMD Radeon 890M for each native V161–V280 preview",
    )
    parser.add_argument(
        "--transfer-only",
        action="store_true",
        help="Build and run the V201 through V240 hardware checks alone",
    )
    parser.add_argument(
        "--focus120",
        action="store_true",
        help="Run just the Windows V81 to V120 integration and MCP checks",
    )
    parser.add_argument(
        "--mcp-only",
        action="store_true",
        help="Run the attached MCP 2.0 suite and V241 to V280 on Radeon 890M",
    )
    parser.add_argument("--check-only", action="store_true")
    parser.add_argument(
        "--fixture",
        action="store_true",
        help="Independently build the forwarding test host and run the 24-route matrix",
    )
    parser.add_argument("--jobs", type=int, choices=range(1, 9), default=1)
    a = parser.parse_args()
    check()
    if a.mcp_only and (not a.radeon or a.focus120 or a.transfer_only):
        raise SystemExit("Use --mcp-only with --master and --radeon")
    if a.focus120 and (
        not a.master
        or os.name != "nt"
        or a.radeon
        or a.fixture
        or a.check_only
        or a.transfer_only
    ):
        raise SystemExit(
            "Use --focus120 on Windows with --master only, optionally with --profile"
        )
    if a.transfer_only and not a.radeon:
        raise SystemExit("Use --transfer-only with --radeon and --master")
    if a.radeon and (os.name != "nt" or not a.master or a.check_only or a.fixture):
        raise SystemExit(
            "Physical tests require Windows, --master and a complete native build"
        )
    if a.check_only:
        return
    run(
        sys.executable,
        "-I",
        "-B",
        "-c",
        "import sys; sys.path.insert(0,sys.argv[1]); from viewport90 import C; "
        "print('Qt',C.qVersion()); "
        "sys.exit('Windows requires PySide6' if sys.platform=='win32' "
        "and C.__name__.split('.')[0]!='PySide6' else 0)",
        base,
    )
    folder = a.profile.resolve(strict=True) if a.profile else None
    master = windows_tree(a.master) if a.master else None
    if master and a.fixture:
        raise SystemExit("Select either --master or --fixture")
    if master and os.name != "nt":
        raise SystemExit("Use --master on Windows")
    before = snapshot(folder)
    if a.build:
        build = a.build.resolve()
        if (
            (master and build.is_relative_to(master.parent))
            or build.is_relative_to(base)
            or (folder and build.is_relative_to(folder))
        ):
            raise SystemExit("Use a new build folder outside source and profile")
        build.mkdir()
    else:
        build = Path(tempfile.mkdtemp(prefix="M280-")).resolve()
    print("Isolated build", build, flush=True)
    try:
        run(
            "cmake",
            "-S",
            base / "Source/integrations/Master",
            "-B",
            build,
            "-DCMAKE_BUILD_TYPE=Release",
            "-DPython3_EXECUTABLE=" + sys.executable,
            "-DMTB_STUDIO_DESKTOP=" + ("OFF" if master else "ON"),
        )
        compile_cmd = [
            "cmake",
            "--build",
            build,
            "--config",
            "Release",
            "--parallel",
            str(a.jobs),
        ]
        if a.radeon:
            from review200 import process, SIZE

            run(*compile_cmd, "--target", "mtb_preview200")
            frame = bytes(range(256)) * (SIZE // 256)
            info, _ = process(exe(build, "mtb_preview200"), [frame], "radeon")
            if info["backend"] != "radeon" or info["fallback"] is not None:
                raise RuntimeError("Hardware preflight failed")
            print("Radeon 890M preflight passed", flush=True)
        if a.focus120 or a.transfer_only or a.mcp_only:
            run(*compile_cmd, "--target", "studio_tools")
            record = attach(master, build, base, a.jobs)
            linked = json.loads(record.read_text(encoding="utf8"))
            if linked["fixture"] or len(linked["routes"]) != 24:
                raise RuntimeError("Incomplete Windows integration")
            if a.mcp_only:
                subprocess.run(
                    [linked["app"], "--menu160-check"], check=True, timeout=60
                )
                check_mcp(build, linked)
                preview_tests(build, linked["app"], "radeon", 280)
            elif a.focus120:
                trial(record)
                native_tests(build, linked["app"], 81, "native", 120)
                check_mcp(build, linked)
            else:
                preview_tests(build, linked["app"], "radeon", 240)
            if any(sha(Path(f)) != h for f, h in linked["hashes"].items()):
                raise RuntimeError("Windows build changed")
            print(
                "Focused V241 through V280 and MCP passed."
                if a.mcp_only
                else (
                    "Focused V81 through V120 and MCP passed."
                    if a.focus120
                    else "Focused V201 through V240 passed."
                )
            )
            print("Full Windows regression pending.", record)
            return
        run(*compile_cmd)
        report = build / "results.xml"
        run(
            "ctest",
            "--test-dir",
            build,
            "-C",
            "Release",
            "--no-tests=error",
            "--output-on-failure",
            "--test-output-size-passed",
            "16384",
            "--output-junit",
            report,
        )
        tests = ET.parse(report).findall(".//testcase")
        numbers = [
            int(t.get("name").split("_")[1][1:])
            for t in tests
            if t.get("name", "").startswith("Master_V")
        ]
        if sorted(numbers) != list(range(1, 281)):
            raise SystemExit("Missing or duplicate MASTER test")
        if (
            len(tests) != (1194 if os.name == "nt" else 1195)
            or sum(t.get("name", "").startswith("Master_V") for t in tests) != 280
            or any(
                t.get("status") != "run"
                or t.find("skipped") is not None
                or t.find("failure") is not None
                for t in tests
            )
        ):
            raise SystemExit("Unexpected test inventory or result. Review results.xml")
        print("PASS", len(tests), "tests")
        run(sys.executable, "-I", "-B", base / "accept80.py", build, "Release")
        run(sys.executable, "-I", "-B", base / "roundtrip80.py", build, "Release")
        run(sys.executable, "-I", "-B", base / "accept90.py", build, "Release")
        run(sys.executable, "-I", "-B", base / "routes90.py", build)
        if a.fixture:
            record = attach(
                base / "Source/integrations/Master/Windows/fixture",
                build,
                base,
                a.jobs,
                fixture=True,
            )
            trial(record, True)
        if master:
            record = attach(master, build, base, a.jobs)
            trial(record)
            # These exercise the freshly built application, independently of the
            # small CTest forwarding host. Leave an incomplete run visible.
            linked = json.loads(record.read_text(encoding="utf8"))
            if linked["fixture"] or len(linked["routes"]) != 24:
                raise RuntimeError("Incomplete Windows integration")
            preview_tests(build, linked["app"], "radeon" if a.radeon else "cpu", 280)
            preview_tests(build, linked["app"], "radeon" if a.radeon else "cpu", 240)
            preview_tests(build, linked["app"], "radeon" if a.radeon else "cpu")
            native_tests(build, linked["app"], 81, "native")
            check_mcp(build, linked)
            if any(sha(Path(f)) != h for f, h in linked["hashes"].items()):
                raise RuntimeError("Windows application changed during validation")
            print(
                f'Open the private launcher with py -3.12 -I -B "{base / "panel.py"}" "{record}"'
            )
        elif os.name == "nt" and not a.fixture:
            native_tests(build, exe(build, "MTBStudioX Pro - Studio80"), 121, "desktop")
            preview_tests(build, exe(build, "MTBStudioX Pro - Studio80"), "cpu")
            preview_tests(build, exe(build, "MTBStudioX Pro - Studio80"), "cpu", 240)
            preview_tests(build, exe(build, "MTBStudioX Pro - Studio80"), "cpu", 280)
    finally:
        if folder:
            if before != snapshot(folder):
                raise SystemExit("Profile files differ since the start of verification")
            print("Unchanged profile files", len(before))
        check()


if __name__ == "__main__":
    main()
