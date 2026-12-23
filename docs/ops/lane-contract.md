# Lane contract — the standing rules every fix lane follows

*Referenced by lane briefs instead of restated in each one. Written 2026-08-13 after a run in which
briefs averaged ~1,500 words, most of it this boilerplate. A brief should now carry only what is
SPECIFIC to its assignment.*

## Setup
1. You are in a git worktree under **`/mnt/fast/worktrees/`** (the NVMe). **First command:**
   `bash scripts/lane_setup.sh`. It makes an in-tree `build/` and puts the AOT bincache on the NVMe:
   a lane build is create-dominated, and `/home` does ~5 durable creates/s vs the NVMe's ~846. An
   in-tree build there also reuses other worktrees' compiles through ccache (#5010). If it prints
   "on the slow disk", your worktree is in the wrong place: say so in your handback.
2. **Read `CLAUDE.md` (especially *Lane rules* and *Test and oracle rules*) and `tests/README.md`
   before anything else.** They are binding; this contract only elaborates them.

## Build and test
3. Build/test ONLY with `scripts/agent_check.sh [--area <group>] <filter> [...]`. A filter is a
   substring of a gtest suite or test name, not a file basename, and a filter that matches 0 tests
   is a failure, not a pass. `--area <group>` narrows the build. Single file: `--probe FILE.bzl`,
   or `--probe --asan FILE.bzl`; for repeated probes build once and run `build/bezelc … -o
   scratch/<name>` (always `-o`: without it the object lands in the cwd). A direct `bezelc` run
   takes the sanitizer as a command-line flag (`--sanitize=address`); the environment variable
   only reaches the test harness.
   The **lit diagnostic track is opt-in** since 2026-10-14: iterate without it, and run
   `--lit` **once per commit** before committing any change to `src/` or `tests/lit`, quoting its
   `Passed:` line. `agent_check.sh` rebuilds the area's test binary, which is what the tests
   run; a `bezelc`-only rebuild tests the old compiler.
   **Builds queue on the machine-wide jobserver by themselves** (`scripts/build_token.sh` is
   CMake's compiler and linker launcher). Build with `JOBS=4 scripts/agent_check.sh …` (the build width; `--jobs N` is the number of TEST
   shards, not the build width, and the build default is `JOBS=16`), and **never poll
   `build_jobserver.py status` or wait for free tokens yourself**: a saturated pool means your
   compiles queue, not that you should hold off (runbook, *THE BUILD GATE*, superseded
   2026-12-16). (`agent_check.sh` already sets `BEZEL_AOT_STORE_FSYNC=0`, the gate's mode; a
   brief need not.)
3b. **Measure the BASE from the shared staging build, not your own.** The coordinator publishes
   the staging tip with `scripts/shared_build.sh`. For a base-arm probe,
   `D=$(scripts/shared_build.sh path --tree <staging-branch>)` then `$D/bezelc …`. Use
   `--tree`, never the exact-sha form: a docs-only pick moves the tip but not the tree key. For a
   base-arm test run from a clean checkout of the base, use `scripts/agent_check.sh --use-shared
   auto <filters>`. If nothing is published, wait or say which binary you used; never build a
   second copy of the base.
3a. **The results cache** (`scripts/results_cache.sh`; runbook, *Test results cache*). By default
   `agent_check.sh` does not re-run a test whose recorded PASS came from byte-identical inputs: the
   same test binary, `bezelc`, runtime and core archives, a CLEAN committed source tree, toolchain
   and behaviour-changing environment. Only passes are served. A FAIL, crash, timeout, `[ INFRA ]`
   or sanitizer skip always re-runs. A dirty tree (work in progress, a fail-without revert) and
   `BEZEL_AOT_FORCE_SANITIZE` are never cached. Read the run's last lines: a served test prints
   `[ CACHED ] <suite.name> (pass recorded <utc> in <ms> ms)` between its `[ RUN ]` and `[  OK  ]`,
   and the summary is `RESULTS CACHE: N reused, M executed (mode rw; key K)`. `N` is the passes
   served, not executed; `off (<why>)` means everything executed. The gtest `N passed` line counts
   served passes as passed. **Run uncached (`--no-results-cache`) whenever the point is that the
   test EXECUTED**: the fail-without and pass-with arms of a new row, a flake check, or a re-run of
   a suspect. `--no-results-cache` still records passes. Any FAIL poisons its test for the key
   (`[ POISON ]`), so a test that failed once is never served there again. New passes are staged
   and kept only if the tree is unchanged when the run ends; editing the tree during a run drops
   them (`DROPPED` in the summary). `BEZEL_RESULTS_CACHE=0` leaves the cache untouched.
4. **NEVER** run the full suite / `tests/run_parallel.sh` / the `check` target. That is the
   coordinator's gate; a lane running it burns the shared budget on ~100 redundant fork+link+exec tasks.
   Running one whole `--area` with named filters is allowed, and item 19b requires it for some fixes.
   Scratch goes in `./scratch/` or `/var/tmp/bezel-scratch/<lane-name>/`, never `/tmp` and never
   loose in the repo root.
5. **Disposal / ownership / async / iterator / exception-unwind work runs under ASan**, and its tests
   must use the checked oracle (`runAotChecked`), not just `runAot`. Never trade a leak for a crash:
   value-verify both that the defect is gone AND that nothing now double-frees.

## Evidence
6. **Verify-first.** Reproduce current behaviour on HEAD before changing anything, and capture it. An
   issue's repro may be stale, and issues in this tracker routinely *understate* the defect — measure,
   don't assume.
7. Every fix ships a **spec-cited regression test that FAILS without it and PASSES with it**, proven
   mechanically and reported per row: copy the changed `src/` files to scratch, **revert the fix**
   (the procedure below), run the filter (red), restore the copies and the index, run again
   (green), and confirm `git status --short` is clean. Never `git stash`. New tests use `runAot` /
   `runAotChecked`; the in-process JIT harness is deprecated, so port a JIT row when you touch one.
   **Every new gtest row is red on the base.** A program that is green on both arms is not a
   gtest row. If a spec sentence decides its verdict (an admitting twin, a must-still-admit
   shape, a live-source variant), put it with that sentence under `corpus-candidates/` in your
   probe directory and name it in the handback; the harvest lane makes it a corpus case. At most
   **two** gtest boundary controls per suite, only for a check a corpus case cannot express
   (`assertNoLeak` over a loop, an ASan leg), each red under a plausible wrong fix that the commit
   body names (owner, 2026-11-12).
   **The revert must be one that CAN land, and you must confirm that it DID.** `git checkout
   <base> -- <the files the fix touched>` is **NOT** the procedure: git aborts the WHOLE pathspec
   list on a path the base does not have, so for a fix that **ADDED** a file (a new test file, a
   new script, a new corpus case) it reverts **nothing** — `git status --short` stays **empty**,
   the tree is unchanged, the row still passes, and the lane's own "the status is clean" check is
   satisfied, so NOTHING reports the failure. MEASURED on `cea891ea2` (a commit on `r30-c1` that
   ADDS `scripts/gate/tests/test_documented_configure_command.py`): `git checkout cea891ea2~1 -- <its
   eight files>` exits 1 with `error: pathspec 'scripts/gate/tests/test_documented_configure_command.py'
   did not match any file(s) known to git`, `git status --short` is empty, `git write-tree` is the
   tip's tree, and `test_the_readme_teaches_the_canonical_command` is **green** — the shape a lane
   reads as "it passes without the fix".
   Revert with `git revert -n --no-edit <sha>` (it reverts what the fix **ADDED** as well), or
   revert **only the files the fix MODIFIED** (`git checkout <base> -- <the files the fix
   MODIFIED>`) — **`<base>` is the commit the stack SITS ON**: the commit's own parent for a
   single commit (`git rev-parse <sha>^`), the parent of the **FIRST** commit of a stack
   (`git rev-parse <first>^`), and **never** the tip's parent. A base that is merely *an*
   ancestor is not the base — the landing condition below compares the tree's content at the
   fix's own paths against the base's content there, so a wrong base makes even a correct leg
   read **unmeasured** (MEASURED on `af467d1e0`: the correct leg is rc 1 against
   `af467d1e0~17`, an ancestor that still has those paths) — and the pathspec must name only
   paths that EXIST at the base, and it must
   name **files, never a directory**: a directory pathspec (`git checkout <base> -- src/`)
   reverts the files the fix MODIFIED and **silently keeps** the ones it ADDED, so the tree
   is neither the base's nor the tip's. **The new row must
   survive the revert**: a revert that removed it leaves nothing to measure, so put it back
   (`git checkout <sha> -- <the test files>`) and say so in the handback. Restore the worktree
   afterwards with `git revert --quit` then `git reset --hard HEAD` (a `git checkout <base> --
   <paths>` leaves the base content staged, so the copies alone do not make the status clean).
   **Confirm the revert LANDED**: right after the revert `git status --short` must be **non-empty**
   and the tree must differ from the tip's (`git write-tree` != `git rev-parse HEAD^{tree}`) —
   **and the fix must be GONE from the tree**: the fail-without leg is MEASURED only when the
   tree IS the base's tree **on the fix's own paths**, so on every path the fix touched,
   **apart from the test files that carry the new row**, the tree must hold the **base's**
   content (`git diff --quiet <base> -- <those paths>` exits **0**). **DERIVE that path list —
   `git diff --name-only <base> <sha>` — never choose it by hand**: a hand-chosen list can
   satisfy the condition on a half-reverted tree (MEASURED on `af467d1e0`: narrowed to the
   files the fix MODIFIED, the condition holds on the half-reverted tree). The condition is
   **strictly stronger than the two checks it replaces** — it is what catches that half-revert
   — and it is only as strong as the list and the base it is given, so it still holds when the
   lane calls one of the fix's own source files a test file that carries the new row. A tree
   that is neither the base's nor the tip's is **unmeasured**, not a pass: MEASURED on
   `af467d1e0` (which ADDED `src/codegen/LlvmBackend_Serialization.hpp`),
   `git checkout <base> -- src/` exits **0**, leaves a **non-empty** status and a tree that
   **differs** from the tip's — both landing checks pass — yet the MODIFIED
   `LlvmBackend_Setup.cpp` is byte-identical to the base and the ADDED header is
   byte-identical to the tip, so the fix is only half gone.
   **And the tree that is MEASURED must be the tree the run READS**: `git diff --quiet`
   (no pathspec) must exit **0** — the working tree agrees with the index — and
   `git status --short` must show **no `??` path** (`git ls-files --others --exclude-standard`
   must be empty). MEASURED on `c1da645c6` (base `e82960f1b`): an unstaged edit to
   `src/codegen/LlvmBackend_Assign.cpp`, a path the fix did NOT touch, leaves `git write-tree`
   at `83be9b54d3483470169a1c9585481d6aba031de2` and leaves the path-scoped check above at
   rc 0, so the leg reads as MEASURED, yet `git diff --quiet` exits 1 and the build reads the
   WORKING tree; an untracked file is in neither the index nor `git diff --quiet` (both read
   rc 0 with the file present) and is read by the sweep's own walk of the filesystem, so
   `git ls-files --others --exclude-standard` must be empty.
   **And the revert must have removed EXACTLY the fix's change**: the paths that differ from
   the base must be **exactly** the test files that carry the new row (`git diff --name-only
   <base>` lists them), so the tree IS the base's tree apart from those test files. MEASURED on
   `c1da645c6` (base `e82960f1b`): `git revert -n --no-edit c1da645c6 e82960f1b` — the
   **wrong leg**, which reverts the base as well as the fix — is **NOT** the procedure: it
   exits 0, leaves a **non-empty** status, and the fix's own paths DO hold the base's content
   (`git diff --quiet e82960f1b -- <the fix's own src paths>` exits 0), so every check above
   passes, yet `git diff --name-only e82960f1b` lists `src/codegen/LlvmBackend_Assign.cpp`
   and `tests/codegen/producer_temporary_array_ctor_arg_discharge_10173_test.cpp` — the BASE's
   own changes are gone and the leg measures a tree that is neither the base's nor the tip's.
   **A revert step that cannot be performed is NOT a pass**: an **error**, an **empty** `git status
   --short`, two identical trees, a tree that still holds any of the fix's changes, a tree that
   differs from the base on any path but the new row's test files, a working tree that
   disagrees with the index, or an **untracked** path mean
   the fail-without leg is **unmeasured** — the handback says so instead of quoting the row's
   result. **An unmeasured leg means the proof CANNOT BE COMPLETED**: the lane measures the
   leg another way (revert **only the files the fix MODIFIED**, remove the files the fix
   **ADDED** apart from the new row's test files, and **restore the files the fix DELETED**)
   rather than handing back a row it did not measure. An **ADDED** and a **DELETED** file need
   **opposite** moves, because only the base has both: an ADDED path does not EXIST at the
   base, so it is **removed** from the tree, while a DELETED path **does** EXIST at the base,
   so it is **restored** with `git checkout <base> -- <that path>` (MEASURED on the deleting fix
   `040cc4dd`: with the escape hatch as written the DELETED path stays missing and the
   condition is rc 1, so the leg cannot be completed until it is restored; procedure (a) —
   `git revert -n` — is unaffected, because a revert restores a DELETED file by itself).
7a. **The ratchet sweep is part of the lane's evidence.** Before handing back, run
    `scripts/ratchet_sweep.sh` **in the lane's own worktree** (build-free, but not quick: the
    script's docstring says "~70 s" and a MEASURED full sweep on an idle box took **237 s
    (3m56s)** — budget minutes, not a minute) and quote its summary line in the handback:
    `ratchet_sweep: N/N PASS`, or the RED count with every RED's
    ratchet named. A sweep of a clean tree that was all PASS is stored, and a second sweep of the
    same state prints that table with `reused: measured …` on its summary line; `--fresh` forces a
    run (`scripts/ratchet_sweep_store.py` says what the state is). This is the lane's own evidence; it does **not** replace the coordinator's
    pre-gate sweep on the staging tip (runbook, *Gate protocol*, step 4), which is the sweep that
    certifies the tree a gate runs on. Run it with a **fresh `build/bezelc`** — a `build/bezelc`
    older than the newest `src/` file makes `check_internal_residual` refuse to measure
    (`build/bezelc is STALE …`, exit 2), and with no `build/` at all it refuses the same way
    (`no usable bezelc found. Tried: …`, exit 2), so a stale compiler shows a RED that is an
    artifact, not a defect (#5011). A `src/`-touching lane gets the fresh compiler from its area
    run; a doc-only lane has no area and refreshes it with `scripts/agent_check.sh --build-only`
    (which also builds the six test binaries, so it is not free).
    A lane that **raises** a ratchet count banks it **in the same commit, with its evidence** (the
    banked count, the checker's own remedy shape, and the issue the debt is registered under)
    **and** marks the banked site with the checker's own per-site marker (`// SEAM-DEBT: #N
    <reason>`, `// LOCALDECL-DEBT: #N <reason>`, `// AMBIGUOUS-RAN-FALSE-DEBT: #N <reason>`),
    because a bank
    alone leaves the per-file ceiling unexcused; a rise the lane says nothing about is a REJECT at
    review. **Never** silence a check by adding to
    `scripts/*.grandfather`: that file is a ratchet **exemption**, so the remedy is to make the row
    sound, or to mark the site with the checker's **count-clearing** marker —
    `// AMBIGUOUS-RAN-FALSE-OK: <reason>` (`check_ambiguous_ran_false`),
    `// SEAM-ACCESSOR: <reason>` (`check_imported_symbol_reads`),
    `// LOCALDECL-ONLY: <reason>` (`check_localdecl_only_walkers`) — **above** the construct it
    excuses, on its own line: `AMBIGUOUS-RAN-FALSE-OK` attaches to the next `BEZEL_TEST` opener
    within 8 lines below it, `LOCALDECL-ONLY` to the next cast line within 8,
    `SEAM-ACCESSOR` to its own line and the next non-blank, non-`//` line within 8. A `-DEBT`
    marker does **not** remove a site
    from the count: it justifies only a rise past the per-file ceiling, so on its own it does not
    clear a count-based RED. A lane that cannot
    run the sweep (build budget) writes `NO VERDICT` on this step, with the reason — it never
    skips it silently.
7b. **A new member does not go into class `Emitter` by default.** It goes to the class or helper
    header that uses it; `Emitter` only when it needs the state of the function body being lowered
    and no extracted class fits, with the reason in the commit body and the baseline raised
    explicitly (`scripts/check_emitter_member_count.py --update --force`).
8. **A test that cannot fail is worse than no test.** Two known traps: `runAot` fills
   `JitResult::diagnostics` only on a *reject*, so asserting the absence of a Warning on a program
   that COMPILES is vacuous (#3138 — run `scripts/check_vacuous_tests.py`); and a hand-rolled
   `driver.compileFile` runner does not honour `BEZEL_AOT_FORCE_SANITIZE`, so it is blind to leaks
   unless it sets `opts.sanitizeAddress` itself. Three more: a **skip-absorbing guard**
   (`if (wasSkipped(r)) return;`, `if (!r.ran) return;`) turns a toolchain failure into a pass and
   raises the `absorbing_sites` ratchet, so never add one; a leak repro that runs once can hide
   under the sanitizer's noise, so loop it 50–500×; and rows whose bodies are constants
   (`=> true`, a fixed hash) cannot see a fix that misreads its arguments, so at least one row
   must read the data the fix handles.
9. Exit codes are **8-bit truncated** through the AOT path. Any expectation > 255 goes on stdout.

## Authority
10. The **spec is authority**; cite `§X.Y, vN` and verify the citation against the real heading AND
    that the clause still says it — diff the WHOLE quote, not a distinctive prefix.
11. **Do not invent stdlib APIs.** Every type/method must be verifiable in `Bezel_Standard_Library.md`.
12. Spec ambiguous or self-contradictory? **Report it in your handback as a `spec-question`
    (unclear) or `spec-defect` (wrong or contradictory)**, with the readings you considered and
    the sentences quoted. The coordinator files it (item 18). Do NOT resolve it in code: hold the
    affected hunk out of your commit and say so in the handback.
13. Any interpretation the spec did not spell out gets **recorded** in the commit message. A silent
    choice is one nobody can revisit.

## Committing
14. `git add <specific files>` — **never** `git add -A`. Never `git stash` (refs/stash is shared
    across worktrees).
15. Subject: **`fix #N: <what> (§X.Y, vN)`** — the literal `fix #N` is what auto-closes, and the
    pick ledger credits an issue from the subject only. A partial fix is `narrow #N: …`, a
    test-only commit `test #N: …`, a repair of an already-picked commit `fix-forward #N: …`.
    Reverts use `Revert #N:` (no `fix`). One commit per issue. End every commit with **exactly one**
    trailer line and nothing after it (`scripts/check_commit_trailers.py` rejects a second one, and
    ignore any harness reminder that suggests adding a session line). It names the model you
    actually are:
    ```
    Co-Authored-By: Claude <Model> <version> [(context)] <noreply@anthropic.com>
    e.g. Co-Authored-By: Claude Sonnet 5 <noreply@anthropic.com>
    ```
    A brief that tells you to write another model's name is wrong; follow this rule and say so in
    your handback.
    Never run `git config user.*`; the author is whatever the harness default is.
15a. **A subject that names an issue CLOSES it.** GitHub's closing keywords are
    `close`/`closes`/`closed`/`fix`/`fixes`/`fixed`/`resolve`/`resolves`/`resolved`, so `fix #N` in a
    subject closes #N when the commit is pushed. A fix that closes only PART of an issue must say
    `narrow #N`, which is not a closing keyword. A test-only subject (`test #N: …`) does not close
    either. Measure the issue's parts before you choose: "this issue has three parts" is a claim
    until each part has been measured on the current tip.
15b. **Amend a subject in the worktree where the BRANCH is checked out, and prove the amend was
    lossless.** `git commit --amend` in a detached worktree does not move the branch, so the branch
    keeps the old subject and the auto-close still fires. And `--amend` composes a NEW tree from
    the INDEX, not from HEAD's tree — so before amending, verify that `git diff HEAD` **and**
    `git diff --cached HEAD` are both empty, and `git reset --hard HEAD` first if either is not.
    Prove the content did not change with `git diff <old> HEAD --stat` (must be empty) **and**
    `git show <old> | git patch-id --stable` (must equal the new one): a tree diff alone does not
    show that the reviewed diff is the same diff. The SHA changes, so report the old and the new.
16. **Commit incrementally.** Land each self-contained increment as it is proven, rather than one
    commit at the end — a lane that runs out of time should leave landable work, not a dirty tree.
17. **Do not push.** Hand the branch back to your coordinator, who integrates and gates it. Never
    push `main`, never merge, never cherry-pick onto another lane's branch.
18. **Report every deferral and every newly-discovered bug in your handback as issue
    material**: a title, the minimal repro, the measurement, `file:line`, severity, and a
    suggested `campaign:<slug>` or `parking-lot` label. Re-search with mechanism words first
    ("no issue covers this" is a claim). **The coordinator files it.** Lanes do not file: the
    tracker refuses `gh issue create`, and a brief that routes around that is refused by the
    permission classifier (R46). The coordinator also needs the label decision and the dedup.
    Finishing part of the scope completely beats half-finishing all of it.

## Before you report
19. Adversarial self-pass: is the predicate over- or under-broad? does it distinguish every shape the
    spec distinguishes and no more? does any existing test's *meaning* change (a rewritten assertion
    with a different value is a silent content change — call each one out)? is it deterministic
    (never iterate an unordered container to emit)?
19a. **Measure what ELSE your change does.** The commonest defect in an accepted-looking fix is
    outside the shape it was written for: a rejection that now also fires on a valid program, a
    rejection that was removed for a program that should still be rejected, or generated code that
    now returns a wrong answer where it used to be right. Before handing back, generate a matrix
    around the fix (the spellings, positions, type kinds and declaration orders next to yours),
    run it on the base and on your tip, and report every program whose verdict or output changed.
    A change you did not intend is a defect in the fix, not a note. When the matrix pairs a raise
    row with an **admitting twin** — the same shape with a legal value — the twin is green on the
    BASE arm and on your tip, and only the raise row is red on base. The twin's green-on-base is a
    positive control: it shows the shape is genuinely admitted rather than rejected for an unrelated
    reason. Do not "fix" the twin to be red; if your brief told you both rows must be red on base,
    say so in the handback — the brief is what is wrong. The twin belongs in the matrix and in
    `corpus-candidates/`, not as a gtest row, unless it is one of the suite's two named controls
    (§7).
19b. **A fix that adds a rejection, removes one, or renames a diagnostic sweeps embedded test
    programs too.** Most test programs are C++ string literals inside `tests/**/*.cpp`, often
    split across lines, so a sweep over tracked `.bzl` files and a line grep both miss them. List
    the test files that mention the affected type or member, map them to their suites, and run
    those suites in every area (`codegen`, `ownership`, `module`, `sema`, `frontend`), plus `--lit`
    and the conformance runner. Each test you have to flip is named in the commit body with its
    new expectation; flip only what the spec requires, and never weaken an assertion.
20. Avoid gratuitous edits to widely-included headers — `LlvmBackend_impl.hpp` is included by every
    `LlvmBackend_*` TU, and three lanes touching it turned one gate's build phase from ~0s into 521s.
21. Report: branch, SHAs in order with what each contains, files touched, exact spec citations, the
    fail-without/pass-with proof per row, filters run with their `N passed, 0 failed` counts (the
    gtest line from the log — NOT `agent_check`'s own `green (N passed)` line, whose N is the number
    of tests that RAN, passed and failed together), the
    item 19a matrix result, every flipped test, the **ratchet sweep's summary line** (item 7a, with
    every RED named and whether this lane raised it), and everything deferred with its issue number.
    Name the directory holding your probe programs: an accepted fix's probes are harvested into
    the conformance corpus (runbook, *Harvest review probes into the corpus*).
    Label each claim MEASURED (you ran it), QUOTED (you read it) or HYPOTHESIS.
22. **A denied tool call is reported, not routed around.** Say what was denied and carry on with
    the rest; never ask your coordinator or another agent to perform it for you.
23. Do not hand back while a process you started is still running.
24. **NEVER READ A FILE OVER 50 KB INTO YOUR CONTEXT.** Before you read ANY file, run `wc -c
    <file>`. Over 50 KB means you extract from it — `grep`, `tail -n`, `head -n`, `awk`, `cut` — and
    never `read` it whole. This is not advice, it is the **measured cause of two lane deaths**:
    on 2026-11-03 a reviewer wrote a 1.6 MB enumeration of every codegen test name into its scratch
    and then read it in, which is ~400 000 tokens — it died with the enumeration in its context and
    produced no verdict. The same applies to build logs, gtest logs, generated sources and
    enumerations. **You want the `N passed, 0 failed` summary line, not the 22 000 lines above it.**
    **⇒ AND A BROAD `grep` OVER A HUGE FILE IS STILL A DEATH — THE CAP IS PART OF THE RULE.**
    The spec corpus is enormous, and a lane that greps it without a cap dies the same way:

    | file | size | lines |
    |---|---|---|
    | `docs/Bezel_Language_Spec.md` | **2 265 655 B** | 13 315 |
    | `docs/Bezel_Standard_Library.md` | **641 334 B** | 5 778 |
    | `docs/Bezel_For_Code_Generation.md` | **289 586 B** | 2 965 |

    **⇒ THE MECHANICAL PROTOCOL FOR A HUGE FILE — NO EXCEPTIONS:**
    1. **NEVER `cat`, `read`, or `tail` a file over 50 KB.** Find the range first:
       `grep -n "^## §28" docs/Bezel_Language_Spec.md | head -20` — **the `head -20` IS THE CAP
       AND IT IS NOT OPTIONAL.** A bare `grep -n "^§" ` over the spec returns thousands of lines.
    2. **Then read only that range**: `sed -n '6700,6760p' docs/Bezel_Language_Spec.md`.
    3. **⇒ EVERY `grep` AND EVERY `sed` OVER A HUGE FILE MUST BE CAPPED** — with `| head -40`, or
       by choosing a narrow range. **A CAPLESS `grep` IS EQUIVALENT TO READING THE FILE WHOLE.**
    4. **⇒ QUOTE ONLY THE LINES YOU NEED** (a spec citation is one line plus its section heading),
       never a block of the section.
    5. **⇒ IF A FILE'S SIZE SURPRISES YOU, `wc -c` IT BEFORE READING IT — ALWAYS.**
    **⇒ AND THE SAME RULE GOVERNS **YOUR OWN** PROBE ARTIFACTS — MEASURED, THREE LANE DEATHS
    ON 2026-11-03, ALL PRODUCERS, ALL FROM READING A FILE THEY THEMSELVES MADE:**
    a probe you compile leaves an **ELF binary** in your scratch, and `head` on an ELF is
    still garbage — one lane died on a **443 KB** ELF probe binary, another on a **2.2 MB**
    `.bin` artifact, and a third on the 2.27 MB spec above. **⇒ NEVER READ A PROBE'S OUTPUT
    OR ARTIFACT WHOLE.** **⇒ `wc -c` IT FIRST; THEN `| head -40`, `| tail -40` OR `grep`.**
    **⇒ AND DO NOT PUT A PROBE BINARY WHERE A `read` WILL FIND IT** — keep executables under a
    name you will not open (`probe/*.elf`), and put the program's **stdout** in a separate
    `.txt` you can cap. **⇒ THE PROBE'S OUTPUT IS THE EVIDENCE, NOT THE EXECUTABLE.**
25. **Write your report to disk as you go, and keep your final message short.** After each
    substantial step, append what you have found to your report file. If you are interrupted, the
    file holds everything you finished — a lane that dies mid-run with its findings only in its
    context has to redo all of it. **Your final message is a summary (the verdict, the findings, the
    measurements, the report's path), not the report.** Two lane deaths on 2026-11-03 happened
    while assembling an enormous final message.
