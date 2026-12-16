# Review contract: the standing rules for a non-author reviewer

*Written 2026-10-04. Every fix gets a non-author review before it is picked (`CLAUDE.md`). Until
now the checks a review must run lived in each coordinator's memory and reached a reviewer only
through its brief, so a brief that left one out produced a review that missed it. A reviewer
brief now names the work, and this file holds the checks. The incident behind each check is in
[`coordinator-runbook.md`](coordinator-runbook.md), *Review and dispatch: where the contract rules
came from*.*

**Authority:** `CLAUDE.md` wins over this file. Where they disagree, the disagreement is a defect to
fix in whichever is stale.

## Who you are

You are a **reviewer**: a fresh agent, dispatched by a coordinator after a producer's handback
passed `scripts/handback_check.sh`. You are never the author of the work, and the coordinator who
dispatched you is not a reviewer either. A producer's handback describes its own work. Your job is
to re-measure that work with your own instruments, and your report is the evidence the integrator
picks on.

Your brief names: the branch, the SHA(s), the base (the staging tip), the worktree to work in,
and the issue. Read `CLAUDE.md` (*Test and oracle rules*), [`lane-contract.md`](lane-contract.md)
(it binds the work you are judging) and this file before your first command. Run
`scripts/lane_setup.sh` in the worktree first.

## The checks

Run every check that applies, and quote what each one printed.

1. **Read the diff, not the message.** Quote `git show --stat` for every commit. Read the whole
   diff: the subject must describe it, and every file it touches must be explained. A diff wider
   than its message is a finding.
2. **FAIL-WITHOUT, per row.** Put the fix back the way the base had it, and run each row by name
   with `scripts/agent_check.sh <suite.name>`. It rebuilds the test binary, which a `bezelc`-only
   rebuild would not. **Revert with `git revert -n --no-edit <sha>`** — it reverts what the fix
   **ADDED** as well — and **CONFIRM that it LANDED**: right after the revert `git status --short`
   must be **non-empty** and the tree must differ from the tip's (`git write-tree` != `git
   rev-parse HEAD^{tree}`). **A revert step that cannot be performed is NOT a pass**: an error, an
   empty status, or two identical trees mean the base leg is **unmeasured** — report that instead
   of quoting the row's result. Put the new row's test files back (`git checkout <sha> -- <the
   test files>`) so the row still EXISTS. Then restore with `git revert --quit` and `git reset
   --hard HEAD`, run again, and confirm `git status --short` is clean. Never `git stash`. **⚠ Do
   NOT put the base's copies back with a `git checkout` pathspec** — #10322 measured that spelling
   to be a **SILENT no-op** for a fix that **ADDED** a file, and check 12 forbids it, so a reviewer
   who follows it literally produces a proof that is not a proof. **A tool now performs this leg**
   — `scripts/fail_without.sh` — and it **FAILS CLOSED** when the revert does not land; it does
   **not** make faking impossible, because its transcript is **not tamper-evident**, so it closes
   the mechanical no-op and not faking. **What a reviewer is REQUIRED to do — the tool, or a
   hand-run proof — is NOT settled here: it is a policy question for the coordinator and the
   owner, and this check states only what is measured.** Report each row: the fix rows must
   fail on the base, and any control rows pass in both legs. An aggregate like "4/4 PASS" hides
   a row that never failed. **Count the base-green rows** (owner, 2026-11-12): at most two per
   suite, each named in the commit body with the wrong fix it would catch. Every other base-green
   gtest row is a finding: it moves to the corpus (list it in your report for the harvest lane).
   Two or fewer unnamed is ACCEPT-W-NOTES; more is REJECT. A control row that stays green on the
   base is otherwise doing its job: an
   **admitting twin** — the same shape with a legal value — is meant to be green on BOTH arms,
   because the base admitting the legal value is correct behaviour. If a brief told the lane that
   both rows must be red on base, the brief is what is wrong; say so rather than rejecting a
   correct fix (runbook, *Review and dispatch*).
3. **Run every accept row whose program the base rejected.** Check what it prints, not only its
   exit code: a silent zero-fill exits 0, and so does wrong code that happens not to crash.
4. **Deleted or weakened existing rows are a REJECT,** whatever the fix's merit. Diff every
   touched test file for removed `TEST`/`TEST_F` bodies, removed `EXPECT`/`ASSERT`/`CHECK` lines,
   and changed expected values. One exception: a behaviour flip the spec requires, where the commit
   body names each flipped test and its new expectation (`CLAUDE.md`, *Test and oracle rules*).
   Check each named flip against the spec section it cites. An unnamed change is a REJECT. Moving
   a row is not deleting it, but say where it went.
5. **Behaviour-flip grep.** `git grep` every test named in the commit, every test in the touched
   files, and every diagnostic needle the diff renames or removes, in gtest *and*
   `tests/lit` (a `CHECK-NOT` on vanished text passes vacuously). Run
   `scripts/pregate_stale_needles.py`.
6. **Check a soundness probe against the base first.** If a probe you write also fails on the
   base, it is a pre-existing gap: report it for an issue, and do not reject the fix for it.
7. **Re-measure what the producer called pre-existing.** Any divergence or failure the handback
   dismisses as "pre-existing" or "unrelated" is measured again at the base.
8. **A conflict resolution claimed as a UNION:** read `git diff <base>..<sha>` on each conflicted
   file and confirm both sides' rows and logic survive. Passing tests do not show this. A conflict
   under `tests/conformance/rules/cases/` is an **id collision** until proven textual, and
   `--ours`/`--theirs` deletes the other side's program outright (runbook, *Merging into the
   conformance corpus*).
9. **Areas.** Run the full `--area` of every area whose `src/` the fix touches, and quote the gtest
   `N passed, 0 failed, N total` line (not the lit discovered-tests count).
   **The BASE arm comes from the shared staging build** (lane contract item 3b: `shared_build.sh
   path --tree`, `agent_check.sh --use-shared auto`). Only the TIP arm, and a fail-without that
   compiles the new rows against base `src/`, are built in your throwaway worktree.
   **Whole-area passes may come from the results cache** (lane contract item 3a). The cache
   serves a PASS only when the binary, `bezelc`, runtime, clean source tree, toolchain and env
   are byte-identical, so it hits only on the SAME build: a `--use-shared` build of the tip,
   or a re-run in the same worktree. It also needs the same exported `BEZEL_*` env (runbook,
   *Test results cache*). A whole-area run whose passes are already cached for
   this tip need not re-execute them. Quote its `RESULTS CACHE: N reused, M executed (… key K)`
   line next to the gtest line, and say the passes were reused. Still EXECUTE the following
   with `--no-results-cache`: the fail-without and pass-with arms (check 2), the targeted suites
   the fix names, and your own probes. An `off (…)` summary means everything executed. A
   `[ POISON ]` line on a row that passes is a flake: report it. The cache never serves a FAIL, so every failing
   row in the area was executed.
10. **ASan,** when the fix touches allocation, layout, retain/release or disposal:
    `BEZEL_AOT_FORCE_SANITIZE=address scripts/agent_check.sh …` must print
    `NATIVE SANITIZER: 0 check(s) skipped`, and `grep -c 'LeakSanitizer: detected'` on its log must
    be 0. A leak incidental to what a row pins is fixed in the row (e.g. `using var` on the
    temporary) and filed as an issue. It is not exempted.
11. **Corpus rows** (`tests/conformance/rules/`): `python3 tests/conformance/rules/corpus.py lint`,
    `python3 tests/conformance/rules/corpus.py check`, and `python3 scripts/gate_rule_corpus_baseline.py --strict`, quoting its
    REGRESSION and UNBANKED counts. `corpus.py --strict` is not a valid invocation, and it exits 0.
    Read the `manifest.tsv` diff **line by line** and quote the spec sentence that governs each
    changed row: `manifest.tsv` is derived from the case headers, so a changed `expect:` or
    `diagnostic:` is a semantic change, and it is invisible to the gtest and lit needle greps of
    check 5. The doc-example corpus (`tests/conformance/`) is a separate track with its own
    manifest: a change to what a program prints breaks its `run:` expectation, and no gtest or lit
    grep finds it.
12. **The ratchet sweep — the check that catches a ratchet the commit raised.** Run
    `scripts/ratchet_sweep.sh` **on the tree under review**: the reviewed commit's tree, in a
    worktree the reviewer controls (its own worktree, checked out at the reviewed SHA), with
    check 2's temporary revert restored first. The producer's worktree is the producer's to move,
    and a sweep run there measures the producer's tree, not the commit this report is about. The
    sweep is build-free, but it is not quick: the script's own docstring says "~70 s", and a
    MEASURED full sweep on an idle box took **237 s (3m56s)** — budget minutes, not a minute.
    **Quote its summary line in the report**:
    `ratchet_sweep: N/N PASS`, or `ratchet_sweep: R of N RED — do NOT launch a gate`, with every
    RED's ratchet named. This is the reviewer's own measurement of the tree under review; it does
    **not** replace the coordinator's pre-gate sweep on the staging tip (runbook, *Gate protocol*,
    step 4), which is the sweep that certifies the tree a gate runs on.
    - **The compiler must be FRESH.** `check_internal_residual` refuses to measure against a
      `build/bezelc` older than the newest `src/` file and exits 2 with
      `check_internal_residual: build/bezelc is STALE (… s older than …)` (#5011); with **no**
      `build/` at all it exits 2 the same way with
      `check_internal_residual: no usable bezelc found. Tried: …`. Either way that RED is an
      **artifact, not a defect**: rebuild and re-run. A RED that disappears after the rebuild is
      not a finding. A **`src/`-touching** fix gets the fresh compiler from check 9's whole-area
      run; a **doc-only** fix has no area, so check 9 builds nothing and the reviewer refreshes
      the compiler separately (`scripts/agent_check.sh --build-only`, which also builds the six
      test binaries, so it is not free).
    - **A RED the reviewed commit introduced is a REJECT**, unless the commit carries a legitimate
      baseline bank **with its evidence** — the banked count, the checker's own remedy shape, and
      the issue the debt is registered under, all in the commit body — **and** the banked site
      carries the checker's own per-site marker (`// SEAM-DEBT: #N <reason>`,
      `// LOCALDECL-DEBT: #N <reason>`, `// AMBIGUOUS-RAN-FALSE-DEBT: #N <reason>`), which is what
      excuses the per-file ceiling that a bank alone leaves unexcused — MEASURED:
      `check_imported_symbol_reads` REFUSES the update outright without it (`REFUSING to update:
      new debt above the grandfathered ceiling (#3590) needs a per-site marker`), and
      `check_ambiguous_ran_false` lands the bank and stays RED on the ceiling arm; **or** the
      flagged site
      carries the checker's **count-clearing** marker — `// AMBIGUOUS-RAN-FALSE-OK: <reason>`
      (`check_ambiguous_ran_false`), `// SEAM-ACCESSOR: <reason>` (`check_imported_symbol_reads`),
      `// LOCALDECL-ONLY: <reason>` (`check_localdecl_only_walkers`). A commit that raises a
      ratchet and says nothing about it is a REJECT, however correct the fix it carries is. **The
      grandfather file is never the remedy on its own**: `scripts/*.grandfather` is a ratchet
      **exemption**, so a row added to it silences the check that row provoked — make the row
      sound, or mark the site.
    - **A `-DEBT` marker does NOT clear a count-based RED.** It justifies only a rise past the
      **per-file ceiling**, and each checker's own docstring says so. MEASURED: with
      `// AMBIGUOUS-RAN-FALSE-DEBT: #N <reason>` on the flagged row the count arm still reads
      `ROSE: baseline 38, tree has 39 (+1)`, and with `// SEAM-DEBT: #N <reason>` on the flagged
      read the count arm still reads `24 read(s), baseline allows 23 (+1)`; only the
      `AMBIGUOUS-RAN-FALSE-OK` / `SEAM-ACCESSOR` forms drop the count back to the baseline. So a
      `-DEBT` marker on its own is never a remedy for a RED the commit introduced — it is the
      second half of the banked remedy, not a substitute for it.
    - **A marker must sit ABOVE the construct it excuses, on its own line.** The count-clearing
      forms attach to the construct BELOW them: `AMBIGUOUS-RAN-FALSE-OK` to the next `BEZEL_TEST`
      opener within 8 lines, `LOCALDECL-ONLY` to the next cast line within 8 lines,
      `SEAM-ACCESSOR` to its own line and the next non-blank, non-`//` line within 8. A marker
      placed ON the flagged line, or INSIDE the body it describes, attaches to nothing and the RED
      stands — MEASURED: the same `AMBIGUOUS-RAN-FALSE-OK` marker placed inside the test body
      leaves the count RED, and placed above the `BEZEL_TEST` opener it gives `OK (count=38)`.
    - **A RED that is PRE-EXISTING is not the commit's fault — but it must be MEASURED, not
      asserted.** Re-measure with the commit reverted, and quote **both** legs:
      `git revert -n --no-edit <sha>` in the reviewer's own worktree (never `git stash`), then
      `git status --short` to **confirm the revert landed** — a revert that changed nothing is
      not a measurement. **A stack of two or more commits is reverted as a RANGE, not one commit
      at a time**: `git revert -n --no-edit <base>..<tip>`, where `<tip>` is the **last**
      reviewed commit and `<base>` is the commit the stack **sits on** — the **parent of the
      FIRST reviewed commit** (`git rev-parse <first>^`), which is the tree the base leg must
      measure. MEASURED: on the two-commit stack `4fb78c93b` + `5d233ef45` the range revert
      exits 0, lands two paths in `git status --short`, and reaches the base tree exactly
      (`git write-tree` == `git rev-parse d5c57b739^{tree}` == `080f4b11…`), so the two legs
      are different trees with different counts (`check_ambiguous_ran_false` 38 OK on the tip,
      `ROSE: baseline 38, tree has 39 (+1)` on the base leg). **The base leg is MEASURED only when
      the reverted tree IS the base's tree**, so quote that comparison instead of assuming it:
      The base leg is certified by **four facts**, and all four must hold: **(i)** `git write-tree`
      **equals** `git rev-parse <base>^{tree}` — the index IS the base's tree; **(ii)** `git diff
      --quiet` exits **0** — the working tree agrees with the index, so no tracked file was
      edited in place — **and no index entry carries `assume-unchanged` or `skip-worktree`**;
      **(iii)** `git status --short` shows **no `??` path** — no untracked file
      (`git ls-files --others --exclude-standard` must be empty: it is the same set of paths,
      without `git status`'s `status.showUntrackedFiles` switch, which MEASURED to hide them);
      **(iv)** `git ls-files --others --ignored --exclude-standard` lists **no file at all under
      `src/`, `tests/`, `docs/` or `scripts/`** — no **ignored** file, of **any** kind. (iv) has
      **no kind list and no exclusion list**, and that is deliberate: a kind list is a completeness
      claim about 26 checks that nobody re-derives, and it was MEASURED false —
      `check_deprecated_jit_oracle.py`'s `bare_grep` control walks `tests/` with
      `_iter_files(tests_dir, cpp_only=False, skip_support=False)` and counts `runJit(` in **every**
      file it finds, so ONE ignored `tests/lit/parser/Output/*.txt` moves that baselined count
      (`bare_grep ROSE: baseline 16, tree has 17 (+1)`, `--strict` rc=1) and the sweep goes RED on
      a tree a kind-filtered (iv) certified as "the working tree IS the base leg". An **exclusion
      list** does not close it either, and that is MEASURED too: an ignored
      `tests/parser/__pycache__/*.pyc` holding `runJit(` moves the same count (the same
      `bare_grep ROSE: baseline 16, tree has 17 (+1)`, `--strict` rc=1), so excluding `__pycache__/`
      or `*.pyc` — the shapes that look most obviously benign — would re-open the hole under
      `tests/`. An ignored file
      that is not there cannot be read by any walk, so the condition holds for every kind, every
      check and every artifact shape, present or future. The four roots are the union of the roots
      the sweep's checks walk or read a fixed path under, re-derived from the checks by
      `scripts/gate/tests/test_review_base_leg.py`; `build/` is **not** one of them and (iv) says
      nothing about it. **(ii) ALSO READS THE INDEX FLAGS**, and that is deliberate: `git diff
      --quiet` compares the working tree with the index, and git **skips** a file whose index
      entry is marked `assume-unchanged` or `skip-worktree` — the flag tells git to pretend the
      file has not changed — so the comparison is **suppressed** for that file, and `git status
      --short` is blind to it as well. MEASURED: a tracked file edited in place and then marked
      `assume-unchanged` reads as CLEAN (`git diff --quiet` exits 0, `git status --short` is
      EMPTY, `git write-tree` still equals the base's tree) while the file on disk differs from
      the index, so (ii) certified a leg whose working-tree content differs from the base tree —
      the false accept (iv) exists to close, reached by a different road (#10349). The flag is
      **deliberate** and is **not** carried by `clone`, `fetch` or `git worktree add`, so it is
      reachable in practice and not only in theory: a producer sets it in its own worktree, and a
      reviewer certifying another worktree never sees it. While such a flag stands the
      comparison is **not measured**, so (ii) reports **CANNOT MEASURE** — the existing exit-2
      path — and not a FAIL (which would claim the tree differs) and not a PASS.
      `git ls-files -v` prints the tag of every index entry: `H` for a plain cached file, a
      **lowercase** tag for `assume-unchanged`, and `S` for `skip-worktree` (the two together
      print `s`). MEASURED on a throwaway repo, git 2.56.1; a symlink and an intent-to-add entry
      both read `H`, so neither is a false positive. **So certify BEFORE running the sweep on the base leg** — the sweep's own
      checks leave ignored `__pycache__` entries under `scripts/` (MEASURED:
      `check_timeout_satisfiable_negatives.py`, `check_toolchain_skip_surface.py` and
      `check_uninstrumented_emit_runners.py` each import `check_ambiguous_ran_false`, so one sweep
      run leaves `scripts/__pycache__/check_ambiguous_ran_false.cpython-*.pyc` and (iv) then fails
      on a leg that was clean a moment earlier) — or clean first with
      `git clean -Xdf -- src tests docs scripts` (ignored files only; MEASURED to remove them and
      no tracked file).
      A clean `git revert -n` satisfies all four (MEASURED on the stack above). The three facts
      after (i) are not
      decoration: `git write-tree` writes the **index** while the sweep reads the **working tree**,
      so a stray unstaged edit leaves the comparison equal on a tree the sweep never reads —
      MEASURED: with one unstaged line in `src/ownership/Ownership.cpp`, `git write-tree` is still
      `080f4b11…` == `d5c57b739^{tree}`, `git status --short` shows `MM`, and the working file is
      24428 lines against the index's 24426. The same divergence has two further forms, because the
      sweep discovers files by walking the filesystem (`tests_dir.rglob('*_test.cpp')`): an
      **untracked** path is read by the sweep while being in neither the index nor
      `git diff --quiet` — MEASURED: with one untracked `tests/parser/*_test.cpp` carrying a
      counted row, `git write-tree` is still `080f4b11…` and `git diff --quiet` still exits 0,
      while the sweep reads `ROSE: baseline 38, tree has 40 (+2)` instead of `39 (+1)` — and an
      **ignored** path is read by the sweep while being in neither the index nor
      `git diff --quiet` **nor** the `??` listing, so it satisfies (i), (ii) and (iii) while the
      sweep reads a different count — MEASURED: with one ignored
      `tests/lit/parser/Output/*_test.cpp` carrying a counted row, `git write-tree` is still
      `080f4b11…`, `git diff --quiet` still exits 0, and `git status --short` shows **no `??`
      path** at all, while the sweep reads the same `ROSE: baseline 38, tree has 40 (+2)`
      instead of `39 (+1)`. **An ignored `*_test.cpp` is reachable today**: `.gitignore:100`
      ignores `tests/lit/**/Output/`, so a counted row written under a lit `Output/` directory is
      invisible to `git write-tree`, to `git diff --quiet` and to the `??` listing, while the
      sweep reads it.
      **A tree that is not `<base>`'s tree is the wrong leg, whatever produced it.**
      **The four facts are one command.** `scripts/review_base_leg.py <base-ref>` checks all
      four and prints each one (`F1 index == base tree`, `F2 worktree == index`,
      `F3 no untracked file`, `F4 no ignored file under the roots`), exits 0 only when all four
      hold, exits 1 when one FAILS ("the base leg is NOT CERTIFIED; check 12 has no verdict for
      this leg"), and exits 2 when a fact could not be measured — which is check 12's **NO
      VERDICT** consequence, not a PASS. **No fact is ever a PASS by default**: (iii) and (iv) read
      a git listing, and a git command that FAILS returns no lines, so both report CANNOT MEASURE
      on a non-zero exit instead of PASS — an empty listing from a failed command is not an empty
      filesystem, and reading it as one would certify a leg that was never measured (MEASURED: with
      a pathspec git rejects, rc=128, (iv) reports CANNOT MEASURE and the script exits 2). **The
      certified path must be the worktree's TOP LEVEL** (`git rev-parse --show-prefix` is empty
      exactly there), because every listing and every pathspec is resolved against the current
      directory: MEASURED, from a subdirectory `git ls-files --others --exclude-standard` reports
      only the files UNDER it and the four roots' pathspecs match nothing, so (iii) and (iv) read
      PASS on a tree that has neither, and `git diff --quiet` narrows too under
      `diff.relative=true` (MEASURED: an edit at the top level then reads as no difference). Each
      of those is a command that SUCCEEDS and reports the wrong thing — the same class as the
      index flags above — so a subdirectory is CANNOT MEASURE and never a PASS. **It is
      invoked by the reviewer, by hand** — no sweep
      check and no gate script calls it, and it is deliberately not named `scripts/check_*.py`,
      so `scripts/ratchet_sweep.sh` does not pick it up and no gate verdict moves. What keeps it
      honest is `scripts/gate/tests/test_review_base_leg.py`, which the gate's
      `python3 -m unittest discover -s scripts/gate/tests` runs: it drives `--self-test`,
      re-checks the ignored-file shapes a kind list missed, re-checks that a failed git listing is
      not a PASS, and re-derives the four roots from the
      checks. It is reviewer-side: it runs no gate script, reads no verdict
      file and changes no gate state, and it neither reverts nor runs the sweep, so the revert
      procedure and the sweep step above stay exactly as they are. Its `--self-test` builds a
      synthetic tree and requires the detector to FAIL on each of the four shapes — a wrong
      tree, an unstaged edit, an untracked file and an **ignored** file (#10335, of any kind,
      under any of the roots) — and to PASS on the clean base leg and on an ignored file OUTSIDE
      the roots, so a green that matched nothing cannot certify a base leg that was never
      measured. It also requires the two shapes that SUCCEED while reporting the wrong thing to
      be refused: an index entry flagged `assume-unchanged`/`skip-worktree` (#10349), and a
      certified path that is not the worktree's top level.
      **The left endpoint of the range
      is the FIRST reviewed commit's PARENT, not the first reviewed commit**: `git revert A..B`
      takes the commits *after* A, so a range that starts AT the first reviewed commit leaves
      that commit in the tree — MEASURED: `git revert -n --no-edit 4fb78c93b..5d233ef45` exits
      0, lands ONE path, and yields the tree of `4fb78c93b` (`0dc6e1b2…`), which is neither
      the tip's nor the base's; that is a measurement of the wrong leg and it does **not** count
      as one. Take the **range**, not a list of commits: git applies a range newest-first,
      while an explicit list in the other order CONFLICTs (MEASURED: `git revert -n --no-edit
      87101a189 9a797fd9c` conflicts; `9a797fd9c 87101a189` does not). **A stack that CONTAINS a
      merge commit is the one shape the range cannot cover.** The range revert **aborts into the
      wrong leg** rather than failing cleanly: MEASURED on `693c02fd4` → `f7f64b099` (a merge, the
      first reviewed commit) → `58c89f199`, `git revert -n --no-edit 693c02fd4..58c89f199` exits
      **128** (`error: commit f7f64b099… is a merge but no -m option was given`), lands **9** paths
      in `git status --short`, and yields `9c7ec479…` == `f7f64b099^{tree}` — the first reviewed
      commit's tree, neither the tip's `7c7414be…` nor the base's `d7ec6dbb…` — with the **tip's**
      count (`OK (count=38)`). `-m 1` on the whole RANGE does not rescue it: MEASURED exit 1,
      `CONFLICT (content): Merge conflict in README.md`, **138** dirty paths, `git write-tree`
      fails on the unmerged path — the range carries **34** commits of which only **2** are on the
      first-parent line, so the sequencer walks into the merge's second-parent side
      (`b6311f154…`, not an ancestor of the base). Name the reviewed commits instead,
      **newest-first**, with `-m 1` — `-m 1` keeps the merge's FIRST parent as the mainline, which
      is right when the reviewed commits sit on the first-parent line (the shape a lane merging
      `main` into itself produces, and the shape MEASURED here):
      `git revert -n --no-edit -m 1 <tip> … <first>`. MEASURED on the stack above, where the merge
      IS the first reviewed commit (`git revert -n --no-edit -m 1 58c89f199 f7f64b099` exits 0 and
      `git write-tree` reaches `d7ec6dbb…` == `693c02fd4^{tree}`), and on the two
      merge-in-the-middle stacks `257a489c6 → 693c02fd4 → f7f64b099 → 58c89f199` and `0af8492d5 →
      2ae10a677 → 5875a1fb2 → 362e14a38`: it exits 0 and `git write-tree` reaches the base tree
      **exactly** (`134f064a…`, `aa1ccd20…`), where the range revert on those same stacks aborted
      into the merge's tree (`9c7ec479…`, `83c3a0c4…`). `r30-c1` carries **167** merge commits, so
      this is not an exotic shape. The comparison above certifies the result either way: a `-m 1`
      that conflicts, or any revert that lands anywhere but `<base>`'s tree, leaves the base leg
      **unmeasured**. Restore the reviewer's
      worktree afterwards with `git revert --quit` then `git reset --hard <tip>`. A range
      against the **live staging tip** is empty when the reviewed tip is already an ancestor of
      it (`error: empty commit set passed`), so the base is the stack's own parent, not the
      staging tip. `git checkout <base> -- <the files the commit touched>` is **NOT** the
      procedure: git aborts the whole pathspec list on a path the base does not have, so for a
      commit that **ADDED** a file it reverts **nothing** — both legs are then the same tree, and
      the "same count ⇒ pre-existing" rule below would fire on a measurement that never
      happened. Revert **only the MODIFIED files**
      (`git checkout <base> -- <the files the commit MODIFIED>`) when a revert is not available.
      **A revert step that cannot be performed is NOT "the counts match"**: an error, an empty
      `git status --short`, or two identical trees means the base leg is **unmeasured**, and the
      report says so instead of quoting a count. **The WRONG LEG is a fourth way to leave the base
      leg unmeasured, and it fires none of those three**: MEASURED, `git revert -n --no-edit
      4fb78c93b..5d233ef45` (left endpoint = the first reviewed commit rather than its parent)
      exits **0**, lands **one** path in `git status --short`, and yields `0dc6e1b2…` — neither the
      tip's `a0aac700…` nor the base's `080f4b11…` — carrying the **tip's** count (`OK
      (count=38)`, against the base leg's `ROSE: baseline 38, tree has 39 (+1)`), so the "same
      count ⇒ pre-existing" rule below fires on a leg that never measured the base. **A tree that
      is not `<base>`'s tree is therefore unmeasured**, exactly as an error is: the report says so
      instead of quoting a count, and the `NO VERDICT` consequence below applies unchanged.
      **An unmeasured base leg means the review
      CANNOT BE COMPLETED**: the reviewer writes **`NO VERDICT`** (below) with the reason, and the
      coordinator re-dispatches a reviewer who can measure it. The RED is neither excused as
      pre-existing nor attributed to the commit by that comparison — it is never a quiet ACCEPT,
      and the comparison itself yields no REJECT (it needs a MEASURED base to compare against);
      a REJECT on any **other** ground stands on its own. The same count on a MEASURED base ⇒
      the RED is pre-existing: the report names it as a finding **against the base**, with its
      issue, and it is not a REJECT of this commit. A different count ⇒ the commit raised it ⇒
      the REJECT rule above applies.
    - **A reviewer that CANNOT run the sweep** (build budget, no compiler, no time) writes
      **`NO VERDICT`** in place of the summary line, with the reason. It never skips the check
      silently: a report that carries a verdict but no sweep line is an incomplete review, and its
      verdict is a **NO VERDICT** (below), which the coordinator answers with a re-dispatch.
    - **The same sweep also runs MECHANICALLY, before the review.**
      `scripts/handback_check.sh`'s `ratchet-sweep` row runs `scripts/ratchet_sweep.sh` on the
      tree under review — the worktree that has the branch checked out, which is the branch tip's
      tree — BEFORE a reviewer is dispatched, so a red tree never reaches the review queue. Its
      outcomes mirror this check's: a RED there is a **FAIL** of the handback, and a sweep that
      **could not measure** — a ratchet that refused to report green (`exit 2`: a stale or missing
      `build/bezelc`, no compile database) — is **neither PASS nor FAIL** but a `WARN` that says
      the sweep did not run and what to do about it. It does not replace this check: the row
      measures the branch, this check measures the reviewed SHA.

## Verdict

**WHERE THE VERDICT GOES, AND HOW IT IS HARVESTED.** The report lives in the run's `reviews/`
directory — one file per review, named `<review-id>.md` — and it **ENDS** in the verdict line: the
verdict is the report's LAST non-blank line. The coordinator harvests the verdicts **by name**:

    scripts/verdict_tokens.py --harvest <run>/reviews

That tool reads each review report, takes its terminal verdict line, and requires it to be one of
the five verdicts below; it fails closed on a report that carries none, and it **never reads the
producer handbacks** in the run's log directory. That last part is the load-bearing one: because
the harvest is name-scoped, a producer handback's verdict token is a MENTION the harvest cannot
see, so the `verdict-token` row of `scripts/handback_check.sh` can keep its **positional** rule — a
line declares a verdict when the line's CONTENT begins with `VERDICT:` — without a mid-line mention
in a handback being readable as a review verdict for a branch that has no review (#10332; ruled in
rev-n57 §6c, which refused the token-based alternative because it fires on honest prose).

A review report may contain OTHER verdict-shaped lines in its body: it routinely pastes
`handback_check.sh`'s own output, which prints `VERDICT: PASS` and `VERDICT: FAIL`. Those are
**check** verdicts, not review verdicts, and the harvest reads the report's TERMINAL line. A
report whose last line is a check verdict is a finding, not a review.

Return exactly one:

- **ACCEPT**: correct and complete for its scope.
- **ACCEPT-W-NOTES**: correct, with caveats the integrator should see (a stale comment, a
  follow-up issue).
- **ACCEPT-HOLD**: correct on its merits, but it must wait for a sibling commit before it is
  picked. Name the sibling. The coordinator holds it, and it is picked as ACCEPT once the
  sibling is reviewed (`pick_stage.sh` takes only ACCEPT and ACCEPT-W-NOTES).
- **REJECT**: incorrect, fails its own scope, or weakens a test. Give the reason and the evidence.
- **NO VERDICT**: the review could not be completed — a required check could not be run (check 12's
  ratchet sweep, with no compiler; or check 12's base leg left **unmeasured**; the reason is in
  the report). The coordinator re-dispatches a
  reviewer that can run it. A NO VERDICT is never picked (`pick_stage.sh` takes only ACCEPT and
  ACCEPT-W-NOTES), and it is never a quiet ACCEPT: a review that could not measure does not get
  to say the work is correct.

Label every claim MEASURED (you ran it), QUOTED (you read it in the handback) or HYPOTHESIS.

**Harvest list.** With every ACCEPT or ACCEPT-W-NOTES, name the directory holding your probe
programs and their base and tip outputs, and mark which probes are worth keeping as conformance
cases, each with the spec sentence that decides its verdict. A harvest lane turns them into
cases (runbook, *Harvest review probes into the corpus*). Keep the directory under
`/var/tmp/bezel-scratch/<your-worktree-name>/` and leave it in place.

## Never

- Commit, amend or rebase the branch under review, or leave it edited: check 2's temporary
  revert is restored before you hand back. Findings go in your report.
- Pick, push, merge, or run the full suite.
- Run anything in a worktree while another lane's build or codegen sweep runs there.
- Hand back while a process you started is still running. Check each PID with `kill -0`,
  including `setsid`/`nohup` children.
- **Read a file over 50 KB into your context.** Run `wc -c <file>` before every read; over 50 KB,
  extract with `grep`/`tail`/`head`/`awk`/`cut` instead. This is the **measured cause of two
  reviewer deaths on 2026-11-03**: a 1.6 MB enumeration of every codegen test name was read into
  the context (~400 000 tokens) and the reviewer died with it, leaving no verdict. **Write your
  report to disk as you go and keep your final message to a summary** — the report lives in the
  file, not in the message.
