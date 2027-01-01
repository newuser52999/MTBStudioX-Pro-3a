"""Inject three failures into Add Take, using only a disposable V9 workspace."""

import sys, json, tempfile
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import master120
from master80 import Master, need, digest


def check(build, host):
    with tempfile.TemporaryDirectory(prefix="Take120-") as d:
        session = Master(build, Path(d) / "session")
        session.attached = host
        original = session.generate(route="stage", mode="native")
        state = session.state.read_bytes()

        def files():
            return {
                p.relative_to(session.folder).as_posix(): digest(p)
                for p in session.folder.rglob("*")
                if p.is_file()
            }

        before = files()
        actual = master120.invoke
        results = []
        for cause, expected in [
            ("receipt", "Incomplete generator receipt"),
            ("stale", "Workspace changed during generation"),
            ("duplicate", "Missing or duplicate take"),
        ]:

            def altered(*args, **kwargs):
                doc = actual(*args, **kwargs)
                if cause == "receipt":
                    kwargs["stats"]["shape"]["files"] += 1
                if cause == "stale":
                    session.state.write_bytes(state + b"\n")
                return doc

            run = master120.command

            def export(*args):
                result = run(*args)
                if cause == "duplicate" and args[1] == "export":
                    (args[-1] / "Generated" / "999-shape-native-2").mkdir()
                return result

            with patch.object(master120, "invoke", altered), patch.object(
                master120, "command", export
            ):
                try:
                    master120.extend(session, route="shape", mode="native")
                except (ValueError, RuntimeError) as error:
                    need(
                        str(error) == expected,
                        f"{cause} failed for another reason: {error}",
                    )
                else:
                    raise AssertionError(f"{cause} was published")
            if cause == "stale":
                need(
                    session.state.read_bytes() == state + b"\n",
                    "Concurrent edit overwritten",
                )
                session.state.write_bytes(state)
            need(
                session.verify() == original and files() == before, "Workspace changed"
            )
            results.append(cause)
        return dict(rejected=results, originalUnchanged=True, host=digest(host))


if __name__ == "__main__":
    print(
        json.dumps(
            check(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()),
            sort_keys=True,
        )
    )
