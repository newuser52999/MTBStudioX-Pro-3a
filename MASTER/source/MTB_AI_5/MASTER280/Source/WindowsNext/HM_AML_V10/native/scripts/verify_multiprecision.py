#!/usr/bin/env python3
"""
SPDX-License-Identifier: Apache-2.0
MTBStudioX Pro — Advanced Mathematics Engine V10
Independent 100-digit multiprecision cross-verification script using Python decimal.
"""
import decimal
import json
import sys

decimal.getcontext().prec = 100
D = decimal.Decimal


def decimal_cos(x: D) -> D:
    # Taylor series valid for small |x|
    term = D(1)
    total = D(1)
    x2 = x * x
    n = 1
    while abs(term) > D("1e-95"):
        term = -term * x2 / (D(2 * n - 1) * D(2 * n))
        total += term
        n += 1
    return total


def decimal_sin(x: D) -> D:
    term = x
    total = x
    x2 = x * x
    n = 1
    while abs(term) > D("1e-95"):
        term = -term * x2 / (D(2 * n) * D(2 * n + 1))
        total += term
        n += 1
    return total


def solve_dottie() -> D:
    # Solve cos(x) - x = 0 via Newton in 100-digit decimal
    x = D("0.739")
    for _ in range(12):
        x = x - (decimal_cos(x) - x) / (-decimal_sin(x) - D(1))
    return x


def decimal_erf_integral() -> D:
    # sqrt(pi)*erf(1) = 2 * sum_{k=0}^inf (-1)^k / (k! * (2k+1))
    total = D(0)
    fact = D(1)
    sign = D(1)
    for k in range(80):
        if k > 0:
            fact *= D(k)
            sign = -sign
        term = sign / (fact * D(2 * k + 1))
        total += term
        if abs(term) < D("1e-95"):
            break
    return D(2) * total


def main() -> int:
    path = sys.argv[1] if len(sys.argv) > 1 else "results.json"
    with open(path, "r", encoding="utf-8") as f:
        data = json.load(f)

    refs = {
        "M01-EXACT-CANCEL": D("1") + D("1e-12"),
        "M01-ORO-DOT2": D("3.5"),
        "M01-DD-SQRT2": D(2).sqrt(),
        "M01-DD-EXPM1": D(1).exp() - D(1),
        "M02-KRAWCZYK-DOTTIE": solve_dottie(),
        "M05-GK15-ERF": decimal_erf_integral(),
    }

    print("=== 100-Digit Multiprecision Cross-Verification ===")
    ids = [row["id"] for row in data["results"]]
    if any(ids.count(key) != 1 for key in refs):
        raise ValueError("Missing or duplicated reference case")
    all_ok = True
    for row in data["results"]:
        tid = row["id"]
        if tid not in refs:
            continue
        comp = D(row["computedStr"])
        ref = refs[tid]
        err = abs(comp - ref)
        ok = err <= min(D("1e-13"), D(row["targetTolStr"]))
        all_ok = all_ok and ok
        print(f"  {tid:22s} | |C++ - MP100| = {err:.3e} | {'PASS' if ok else 'FAIL'}")

    return 0 if all_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
