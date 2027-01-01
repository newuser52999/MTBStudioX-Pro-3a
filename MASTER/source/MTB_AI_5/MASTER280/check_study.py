"""Optional local CPU checkpoint test on the exact Study 329 R1 inputs."""

from pathlib import Path
import sys, sqlite3, tempfile, hashlib, json, re, subprocess
from contextlib import closing, contextmanager

sys.path.insert(0, str(Path(__file__).resolve().parent))
from windows_host import exe, sha


def require(test, reason):
    if not test:
        raise ValueError(reason)


@contextmanager
def reader(p, expected):
    require(sha(p) == expected, "Input version mismatch")
    with closing(sqlite3.connect(p.as_uri() + "?mode=ro&immutable=1", uri=True)) as db:
        db.execute("PRAGMA trusted_schema=off")
        require(
            db.execute("PRAGMA integrity_check").fetchall() == [("ok",)]
            and not db.execute("PRAGMA foreign_key_check").fetchone(),
            "Invalid database",
        )
        yield db
    require(sha(p) == expected, "Study input changed")


def main(build, study, weights):
    build, study, weights = [
        Path(p).resolve(strict=True) for p in (build, study, weights)
    ]
    worker = exe(build, "mtb_generate")
    seal = exe(build / "storage", "mtb_preserve")
    with reader(
        weights, "7525f346506e9023b7b5a9e1bb023f958c084198fe835e3ab7b43e4d3e681ddc"
    ) as db:
        meta = dict(db.execute("select k,v from metadata"))
        require(
            json.loads(meta["archive_sha256"])
            == "c43da24aa73a5552a1ea89b3ae0341a1d605986c55a77e98252f5d572e593757",
            "Wrong V40 base",
        )
        with reader(study, json.loads(meta["study_sha256"])) as lessons:
            require(
                lessons.execute(
                    "select count(distinct id) from learn_lessons"
                ).fetchone()
                == (329,)
                and lessons.execute(
                    "select count(distinct engine) from study_engines"
                ).fetchone()
                == (8,),
                "Study inventory",
            )
            require(
                db.execute("select count(distinct stable_id) from topic_map").fetchone()
                == (329,),
                "Topic inventory",
            )
            banks = {}
            for name, data, h in db.execute("select name,payload,sha256 from banks"):
                require(hashlib.sha256(data).hexdigest() == h, "Changed bank")
                banks[name] = data
            require(
                set(banks)
                == {
                    "creative-v2.bin",
                    "specialists-v2.bin",
                    "fields-v2.bin",
                    "topic.npz",
                },
                "Unexpected bank inventory",
            )
            print(
                "Validated both databases, 329 lessons, 8 engine records, four bank digests"
            )
            with tempfile.TemporaryDirectory(prefix="study80-") as tmp:
                root = Path(tmp)
                folder = root / "weights"
                folder.mkdir()
                for name in ("creative-v2.bin", "specialists-v2.bin"):
                    (folder / name).write_bytes(banks[name])

                def command(out, mode):
                    return [worker, out, mode, "all", "--weights", folder, "--windows"]

                for mode in ("ai", "hybrid"):
                    out = root / mode
                    p = subprocess.run(
                        command(out, mode), capture_output=True, timeout=600
                    )
                    print(
                        mode,
                        p.stdout.decode(errors="replace").split("Reopened")[0],
                        flush=True,
                    )
                    require(p.returncode == 0, p.stderr.decode(errors="replace")[:500])
                    counts = re.findall(
                        rb"^(\w+) files=(\d+) accepted=(\d+) fallback=(\d+)",
                        p.stdout,
                        re.M,
                    )
                    require(
                        len(counts) == len({r[0] for r in counts}) == 8
                        and all(
                            int(r[1]) > 0 and int(r[2]) > 0 and r[3] == b"0"
                            for r in counts
                        ),
                        "Weighted route fallback",
                    )
                    subprocess.run([seal, "verify", out / "Project.mtbx"], check=True)
                    require(
                        all(f.read_bytes() == banks[f.name] for f in folder.iterdir())
                        and len(list(folder.iterdir())) == 2,
                        "Changed checkpoint",
                    )
                path = folder / "creative-v2.bin"
                path.write_bytes(path.read_bytes()[:-1])
                bad = root / "bad"
                p = subprocess.run(command(bad, "ai"), capture_output=True, timeout=60)
                require(
                    p.returncode == 1
                    and b"invalid bank file" in p.stderr
                    and not bad.exists(),
                    "Truncated bank not refused",
                )
    print(
        "PASS private creative and specialist trial, 16 assisted routes, truncated bank refused. Original files unchanged."
    )


if __name__ == "__main__":
    main(*sys.argv[1:])
