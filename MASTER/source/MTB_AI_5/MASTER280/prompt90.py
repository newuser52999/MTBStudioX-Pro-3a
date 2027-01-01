"""Offline prompts compile to V80 requests. No evaluator or filesystem commands."""

import re, math
from pathlib import Path
from studio_window import request, routes, modes, need

spaces = {
    "Game": "stage",
    "3D Asset": "asset",
    "Animation": "character",
    "Movie": "movie",
    "Simulation": "shape",
}


edits = (
    "move",
    "shift",
    "scale",
    "uv",
    "colour",
    "color",
    "paint",
    "gain",
    "metallic",
    "roughness",
    "flip",
)


def normalise(text):
    text = text.lower().strip()
    match = re.fullmatch(
        r"move (?:the )?selection (left|right|up|down|forward|back) (?:by )?([0-9]+(?:[.][0-9]+)?)",
        text,
    )
    if match:
        directions = ["right", "left", "up", "down", "forward", "back"]
        axis = directions.index(match[1])
        xyz = ["0"] * 3
        xyz[axis // 2] = ("-" if axis % 2 else "") + match[2]
        return "move " + " ".join(xyz)
    scale = re.fullmatch(
        r"make (?:the )?selection ([0-9]{1,3}) percent (larger|smaller)", text
    )
    if scale:
        factor = 1 + int(scale[1]) * (0.01 if scale[2] == "larger" else -0.01)
        need(factor > 0, "Scale must be positive")
        return "scale " + str(factor)
    return text


def parse(text, route, mode, seed, size, take="", target="", selection=(), plane="v"):
    text = normalise(text)
    need(
        len(text) <= 512 and re.fullmatch(r"[a-z0-9 .,#_+-]*", text),
        "Use a short single-line Studio prompt",
    )
    words = text.split()
    verb = words[0] if words else ""
    if verb in edits:
        need(target, "Choose a component")
        op = {"move": "shift", "colour": "color"}.get(verb, verb)
        ext = Path(target).suffix.lower()
        need(
            ext in {".obj": 1, ".mtl": 1, ".wav": 1, ".png": 1}
            and op
            in {
                ".obj": ("shift", "scale", "uv", "flip"),
                ".mtl": ("color", "metallic", "roughness"),
                ".wav": ("gain",),
                ".png": ("paint",),
            }[ext],
            "Command incompatible with this resource",
        )
        args = words[1:]
        if args[:1] == ["selection"]:
            args = args[1:]
        ids = list(selection)
        if ext == ".mtl" and not ids:
            ids = [0]
        if ext == ".obj":
            need(
                ids and plane == {"uv": "vt", "flip": "f"}.get(op, "v"),
                "Select matching vertex, UV or face indices first",
            )
        if op in ("paint", "color"):
            need(
                len(args) == 1 and re.fullmatch("#[0-9a-f]{6}([0-9a-f]{2})?", args[0]),
                "Use a hex colour",
            )
            val = list(bytes.fromhex(args[0][1:]))
            if op == "color":
                need(len(val) == 3, "RGB material colour")
                val = [x / 255 for x in val]
            else:
                need(len(ids) == 4, "Select a texture rectangle")
        elif op == "flip":
            need(not args, "Use flip alone")
            val = True
        else:
            values = list(map(float, args))
            need(
                len(values) == {"shift": 3, "uv": 2}.get(op, 1)
                and all(math.isfinite(x) for x in values),
                "Check numeric arguments",
            )
            val = values if len(values) > 1 else values[0]
            if op == "gain":
                need(len(ids) == 2, "Specify first and end audio frames")
        return "edit", dict(target=target, op=op, select=ids, value=val)
    if verb in ("generate", "create", "regenerate", "refine"):
        words.pop(0)
        if words and words[0] in routes + ["all"]:
            route = words.pop(0)
        if words and words[0] in modes:
            mode = words.pop(0)
        if words[:1] == ["seed"]:
            need(len(words) > 1 and words[1].isdigit(), "Missing seed")
            seed = words[1]
            words = words[2:]
        text = " ".join(words)
    need(not text.startswith(("-", "+")), "Unsupported brief")
    if verb in ("regenerate", "refine"):
        need(
            take and len(take.split("-")) == 4 and route == take.split("-")[1],
            "Choose a matching take",
        )
        return "edit", dict(take=take, **request(route, mode, seed, size, text))
    return "generate", dict(route=route, **request(route, mode, seed, size, text))
