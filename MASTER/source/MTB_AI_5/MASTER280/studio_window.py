"""Private Windows MASTER companion. Calls the same controller as acceptance tests."""

from pathlib import Path
import sys, argparse

sys.path.insert(0, str(Path(__file__).resolve().parent))
from master80 import Master, routes, modes, need


def request(route, mode, seed, size, prompt):
    need(route in routes + ["all"] and mode in modes, "Choose a route and mode")
    number = int(seed)
    need(0 <= number < 2**64, "Seed must be unsigned 64-bit")
    params = dict(mode=mode, seed=number)
    if route == "character":
        n = float(size)
        need(0 <= n <= 1, "Use 0 to 1 for character proportion")
        params["size"] = n
    if prompt.strip():
        need(route in routes[2:], "Choose a text-based route or clear the brief")
        params["prompt"] = prompt.strip()
    return params


def main():
    p = argparse.ArgumentParser()
    p.add_argument("build")
    for option, value in [
        ("host", ""),
        ("source", ""),
        ("prompt", ""),
        ("config", "Release"),
    ]:
        p.add_argument("--" + option, default=value)
    p.add_argument("--files",action="store_true")
    a = p.parse_args()
    try:
        from live90 import launch

        launch(a)
    except Exception as error:
        if sys.platform == "win32":
            import ctypes

            ctypes.windll.user32.MessageBoxW(
                None,
                str(error) + "\nCheck PySide6 in the launcher interpreter.",
                "Studio setup",
                16,
            )
        raise


if __name__ == "__main__":
    main()
