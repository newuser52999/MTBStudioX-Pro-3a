# MTBStudioX MASTER V9 R13 • checkpoint 44 kernel source

This public source subset includes HM Maths 2.5, HM AML V10, WindowsNext core, worker and profile tests. Excludes private records, weights, media, project saves and packaging inputs. The full desktop application is outside this test. See CLAUDE.md before editing.

Run on Linux with Bash, GCC/G++ 14, Python 3 and coreutils from this branch root.

    sha256sum -c SHA256SUMS --quiet
    bash Handoff/worker.sh
    out=$(mktemp -d)
    (cd MASTER && bash ../Handoff/existing44.sh "$out")

Expected 20 AML cases, six adapter checks, 15 decimal cases, six profiles. The game test requires C++20. Windows, HIP and physical device performance remain unverified.
