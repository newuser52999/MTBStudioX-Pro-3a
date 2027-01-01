from pathlib import Path
import hashlib, json, os, shutil, zipfile
from package_io import encoded, Package, fresh, need, regular, sha
from formats import WINDOWS_PAIR, WINDOWS_MEDIA_DIGEST

# Private Windows tool kit only. The desktop application and game exports are separate.
ROOT = "mtbstudiox-ffmpeg-9.1-amf-cpu-win64"
ARCHIVE = "47713a2624080b8a0326a32e2b83c194ad3911ad745b86e779b954841d9ff6e3"
MEDIA = json.loads(Path(__file__).with_name("media100.json").read_text("utf8"))
need(hashlib.sha256(encoded(MEDIA)).hexdigest() == WINDOWS_MEDIA_DIGEST, "Media manifest changed")
PREFIX = "bin/export/"


def check_media(index):
    if index["kind"] != "studio-tools" or index["target"] != "windows":
        return
    expected = {PREFIX + k: digest for k, digest in MEDIA.items()}
    found = {
        k: row[1]
        for k, row in index["files"].items()
        if k.casefold().startswith(PREFIX + "media/")
        or Path(k).name.casefold() in WINDOWS_PAIR
    }
    need(found == expected, "Wrong Windows media tools or licences")


def add_media(pkg, folder, temp, archive=None):
    need(pkg.meta["target"] == "windows", "Windows media target")
    need(
        len(MEDIA) == 18
        and all(MEDIA.get("media/" + n) == h for n, h in WINDOWS_PAIR.items()),
        "Media pins differ",
    )
    archive = archive or os.environ.get("MTB_FFMPEG_ARCHIVE")
    if archive:
        source = regular(Path(archive).absolute())
        need(sha(source) == ARCHIVE, "FFmpeg archive hash mismatch")
        folder = Path(temp)
        with zipfile.ZipFile(source) as z:
            names = {
                k: ROOT + "/" + ("bin/" if k[6:] in WINDOWS_PAIR else "") + k[6:]
                for k in MEDIA
            }
            need(
                sorted(z.namelist()) == sorted(names.values()),
                "FFmpeg archive inventory",
            )
            for key, member in names.items():
                out = folder / key
                out.parent.mkdir(exist_ok=True, parents=True)
                with z.open(member) as src, out.open("xb") as dest:
                    shutil.copyfileobj(src, dest, 1 << 20)
    else:
        media = folder / "media"
        need(media.is_dir(), "Set MTB_FFMPEG_ARCHIVE to the pinned Windows ZIP")
        for path in media.rglob("*"):
            need(
                not path.is_symlink()
                and not getattr(path.lstat(), "st_file_attributes", 0) & 1024,
                "Linked media path",
            )
            need(
                path.is_dir() or path.relative_to(folder).as_posix() in MEDIA,
                "Unexpected Windows media file",
            )
    for key, digest in MEDIA.items():
        pkg.add(PREFIX + key, folder / key, digest)
    check_media(pkg.meta)


def stage_media(binary_dir, archive):
    """Prepare a new private build only. Never reuse a previous attempt."""
    need(archive, "Missing pinned archive")
    binary_dir = Path(binary_dir).resolve(strict=True)
    dest = binary_dir / "media"
    with fresh(dest) as staged:
        pkg = Package("studio-tools", "windows")
        add_media(pkg, binary_dir, staged.parent, archive)
        (staged.parent / "media").rename(staged)
    return dest
