"""Per-case tests using the real MASTER stdio entry and generated V9 content."""

from pathlib import Path
import json, sys, tempfile, os, time, types

sys.path.insert(0, str(Path(__file__).resolve().parent))
from master80 import need, digest, Master, routes, modes
from bridge280 import call, exchange, rpc, decode, plan, OLD, NEW, COUNTS, exe


def studio(build, app, args):
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    from live90 import W, Window

    qt = W.QApplication.instance() or W.QApplication([])
    with tempfile.TemporaryDirectory(prefix="Studio-MCP-") as tmp:
        m = Master(build, Path(tmp) / "Workspace")
        win = Window(
            types.SimpleNamespace(
                host=str(app), prompt="", source="", preview_device=args["device"]
            ),
            m,
        )
        win.show()
        qt.processEvents()
        win.route.setCurrentText("all")
        win.mode.setCurrentText(args["mode"])
        win.seed.setText(str(args["seed"]))
        need(
            not win.buttons["Compare"].isEnabled(),
            "An invalid all-engine pair was offered",
        )
        win.buttons["MCP preview"].click()
        need(win.job is not None, "Preview did not launch")
        limit = time.monotonic() + 1200
        while win.job is not None and time.monotonic() < limit:
            qt.processEvents()
            time.sleep(0.01)
        need(win.sample_result is not None, win.status.text())
        dialog = win.sample_dialog
        need(dialog.isVisible() and len(dialog.cards) == 8, "Output grid missing")
        for button in dialog.cards:
            button.click()
            need(dialog.pages.currentIndex() == 1, "Detail page unavailable")
            dialog.controls[0].click()
            need(dialog.pages.currentIndex() == 0, "Could not return to the grid")
        dialog.close()
        need(
            not list(m.folder.iterdir()) and not m.history,
            "A disposable preview changed the project",
        )
        win.close()
        return win.sample_result


def test(n, b, app, backend):
    need(241 <= n <= 280 and backend in ("cpu", "radeon"), "Invalid case")
    i = (n - 241) % 8
    key = routes[i]
    mode = (modes + ["compare", "hybrid"])[(n - 241) // 8]
    args = dict(engine=key, mode=mode, seed=n, device=backend)
    pins = {
        p: digest(p)
        for p in (
            app,
            exe(b, "mtb_generate"),
            exe(b, "mtb_preview200"),
            exe(app.parent / "Master80", "mtb_generate"),
        )
    }
    if n == 265:
        args["size"] = 0.72
    if n == 280:
        args["engine"] = "all"
        report = studio(b, app, args)
        need(len({x["output"] for x in report["items"]}) == 8, "Repeated outputs")
    else:
        lines = []
        expected = []
        legacy = 265 <= n <= 272
        if legacy:
            lines.append(
                rpc(
                    "initialize",
                    {
                        "protocolVersion": OLD,
                        "capabilities": {},
                        "clientInfo": {"name": "MASTER", "version": "1"},
                    },
                    0,
                    True,
                )
            )
        if n >= 273:
            if n == 273:
                bad = [
                    {"seed": -1},
                    {"seed": 2**32},
                    {"size": -0.01},
                    {"size": True},
                    {"size": 1.01},
                ]
                args["seed"] = 2**32 - 1
            elif n == 274:
                bad = [
                    {"path": "weights"},
                    {"source": "Project.mtbx"},
                    {"command": "invalid"},
                ]
            elif n == 275:
                bad = [{"mode": "online"}, {"mode": "compare", "engine": "all"}]
            elif n == 276:
                bad = []
                lines.extend(["{", "x" * 65538])
                expected.extend([-32700, -32600])
            elif n == 277:
                bad = [{"engine": "unknown"}, {"engine": ""}, {"size": 0.5}]
            elif n == 278:
                bad = [{"seed": True}, {"seed": 1.5}, {"seed": "42"}, {"engine": None}]
            else:
                bad = [{"device": "other"}, {"device": True}]
            for j, change in enumerate(bad):
                lines.append(call(dict(args, **change), 100 + j))
                expected.append(-32602)
        lines.extend([call(args, legacy=legacy), rpc("ping", {}, 2, legacy)])
        replies = exchange(app, lines)
        if legacy:
            init = replies.pop(0)["result"]
            need(
                init["protocolVersion"] == OLD
                and init["serverInfo"]["version"] == "2.0.0",
                "Study handshake",
            )
        need(
            [r["error"]["code"] for r in replies[:-2]] == expected,
            "Invalid call reached the worker",
        )
        need(
            replies[-1] == dict(jsonrpc="2.0", id=2, result={}),
            "Session failed to recover",
        )
        report, images = decode(replies[-2], args, app, b)
        if legacy:
            left, right = [x["resources"] for x in report["items"]]
            need(
                left.keys() == right.keys()
                and sorted(k for k in left if left[k] != right[k])
                == report["changedFiles"],
                "Resource comparison",
            )
            a, c = images
            count = sum(a[j : j + 4] != c[j : j + 4] for j in range(0, len(a), 4))
            need(count == report["changedPixels"], "Incorrect comparison")
        if n == 279:
            other = "cpu" if backend == "radeon" else "radeon"
            try:
                decode(replies[-2], dict(args, device=other), app, b)
            except (ValueError, RuntimeError):
                pass
            else:
                raise AssertionError("Incorrect device accepted")
    need(all(digest(p) == h for p, h in pins.items()), "Mixed build")
    need(
        report["seed"] == args["seed"]
        and [(r["engine"], r["mode"]) for r in report["items"]]
        == plan(args["engine"], mode),
        "Request mismatch",
    )
    for row in report["items"]:
        need(
            row["files"] == COUNTS[row["engine"]]
            and row["take"] == 1
            and not row["fallback"]
            and (row["learned"] > 0) == (row["mode"] != "native")
            and all(
                len(row[k]) == 64 for k in ("document", "resource", "input", "output")
            ),
            "Unverified output",
        )
    need(
        report["device"]["backend"] == backend and report["device"]["fallback"] is None,
        "Device mismatch",
    )
    report.update(version=n, action=mode)
    print(json.dumps(report, sort_keys=True))


if __name__ == "__main__":
    test(
        int(sys.argv[1]),
        Path(sys.argv[2]).resolve(),
        Path(sys.argv[3]).resolve(),
        sys.argv[4],
    )
