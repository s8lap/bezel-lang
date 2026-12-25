# The heartbeat — its standing rule, and how to recreate it

*Added 2026-11-03. This file is the COMMITTED COPY of the heartbeat's contract and of the
exact schedule that implements it, so that the NEXT run recreates the heartbeat with the new
behaviour instead of inheriting the old one.*

A heartbeat is a session artifact: it lives in the orchestrator's scheduler, not in the
repository, so it dies with the session. **This file is what makes it survive.** The next
coordinator reads it, re-creates the schedule with the same name, cadence and prompt, and
inherits the standing rule below. A run that starts without a heartbeat is a run that can
go silent for hours; a run that starts with the OLD heartbeat is a run that goes silent in
a different way — see *Why the rule changed* below.

## The standing rule

**The heartbeat STATUSES and then REKINDLES. A partial pool is a REFILL, not a
report-and-stop.**

1. Run `scripts/run_status.sh --staging <staging-wt> --claims <claims.tsv> --pool 7` and
   report the table (gate, jobserver, builders, memory, disk, staging, lanes, pool, stale).
2. **If the `pool` row reads fewer than 7 live lanes, DISPATCH lanes in the SAME turn to
   fill every empty slot.** **The pool target is 7** (owner directive 2026-11-02 ~23:55 set
   it at 7; the owner's directive of 2026-11-03 ~23:05 — *"reduce the pool to 5 agents.
   record this durably"* — **LOWERED IT TO 5**, because the coordinator over-launched the
   pool to 16–17 lanes, the box ran out of build budget, and **every lane died at once**;
   **⇒ ⇒ ⇒ AND THE OWNER'S DIRECTIVE OF 2026-11-04 ~13:55 — *"Raise the pool to 7,
   review-weighted"* — RAISED IT BACK TO 7, because the box was then measured at ~20 % CPU
   with 19–20 of 20 jobserver tokens FREE and 6 GB of 31 GB RAM used: the limit had never
   been CPU/RAM/DISK, and the real bottleneck was the REVIEW QUEUE**). **⇒ ⇒ ⇒ ⇒ AT 7 LANES
   THE POOL IS WEIGHTED TOWARD REVIEW — a producer only deepens the queue a reviewer must
   drain — AND A MARGINAL REVIEWER LANE HAS NOTHING TO REVIEW (every R35/R38 lane branch is
   already in `origin/main` by patch-id), so a marginal lane's work is ISSUE VERIFICATION:
   reproduce an OPEN issue on the shipping tree and return a DISPOSITION (still reproduces /
   already fixed / the repro is wrong / it needs an owner ruling).** **⇒ WHAT DID NOT CHANGE:
   at most TWO lanes cold-build `--area codegen` at once; lanes build with `JOBS=4` through
   the jobserver and never poll it for free tokens (retired 2026-12-16); dispatch in PAIRS WITH A STAGGER, never
   the whole pool in one burst.** `CLAUDE.md`'s *Pools* bullet says 7. The `pool` row counts
   the DISTINCT lanes holding a live claim in the claims file. **A lane that dies counts as a
   slot that freed** — refill it in that same turn, do not wait for the next heartbeat.
3. **PICK landed commits.** If a lane has delivered a commit and a NON-AUTHOR review has
   recorded a verdict, pick it onto the staging branch with `scripts/pick_stage.sh`. Never
   pick a commit whose review says REJECT. A `narrow` commit is recorded with kind `fix`
   but its issue stays OPEN on GitHub.
4. Keep lanes file-disjoint (no two on the same hot dispatch function: `typeCall`,
   `lowerBinary`, the `tryLower*Call` family). At most **two** lanes may cold-build
   `--area codegen` at once — the pool size is not the build budget; the rest queue.
5. Append every new lane to the claims ledger BEFORE dispatching it. The ledger is
   append-only, its columns are
   `issue, lane, branch, worktree, hot_files, start, status`, and **the status is the LAST
   field** — a row whose `start` and `status` are swapped is invisible to the pool count.

### What the heartbeat must NEVER do

- **Never launch a gate.** One gate per run, near the end, carrying 100+ issue closures
  (owner directive 2026-11-03). The heartbeat must not spend a ~50-minute cycle on a haul
  of 20, and it must not drain the pool to gate.
- **Never push to `origin`.** The push is what closes the GitHub issues, and it belongs to
  the one deliberate gate at the end of the run.
- **Never edit source in the staging worktree.** The staging worktree is read-only to
  everyone but the coordinator, and even the coordinator parks edits outside it.

The Cycle-9 scar still holds for the *gate* half of the rule: a misfiring cron once hit the
hard-stop early and left the ASan oracle INCOMPLETE. The heartbeat is a **backstop, not a
scheduler**; the pool refill it now performs is a dispatch of *lanes*, which is what the
heartbeat is for, not a gate.

### Why the rule changed

Measured 2026-11-03, on the R38 `builtin-call-admission` run: the pool fell to **1 live
lane of 7** and STAYED there. The old heartbeat prompt said *"If the table shows a problem
(a stale builder, a failed gate, a full disk, a partial pool), report it and stop."* — so
the heartbeat dutifully reported the partial pool and stopped, **twenty minutes later**,
reporting the same thing again, while the box sat **completely idle** (0 lane build
processes, 0 heavy processes box-wide) with six of seven lane slots empty and the banked
count pinned at 20. A heartbeat that only observes a stalled pool watches the stall. The
owner's directive (2026-11-03) was explicit: *"REKINDLE THE POOL TO 7"*.

## Recreating the schedule — verbatim

The tool is `schedule_create` (the docs' older name for it is *CronCreate*). There is no
`schedule_update`, so **changing the heartbeat means deleting the old schedule and
creating the new one** — do the two back to back so there is no gap with no heartbeat:

```
schedule_delete({ id: "<the old schedule id>" })
schedule_create({
  name: "r38-heartbeat",
  when: { every: "20 minutes", tz: "Pacific/Auckland" },
  ends: { at: "<the run's end, e.g. 2026-11-05T02:00:00.000+13:00>" },
  prompt: "<the prompt below, VERBATIM>",
})
```

The 2026-11-03 instance was `sch_19eff064a001uPPxyMG3Muoa2P`, replacing
`sch_19d81bf5d001RX3ZhdilKdMqk6` (which replaced `sch_19be9316a0011lGl6KSAqQku3Q`, the old
report-and-stop one). The cadence is coarse on purpose — tens of minutes; a tight interval
burns budget re-reading state that has not moved. The `ends` bound is the run's own deadline,
so the schedule cannot fire past it.

### Extending the run — the rule, so the next extension is mechanical

**The run's end is the schedule's `ends` bound AND a line in TWO committed files. An
extension that changes only the schedule is not durable** — the next session reads the
files, not the scheduler, and would inherit the old deadline.

An owner extension of the run's end is therefore THREE steps, in this order:

1. **Delete the old schedule and create the new one, back to back** (there is no
   `schedule_update`), with the SAME name, the SAME cadence, the SAME prompt **verbatim**,
   and `ends.at` = the new end. **⇒ Do the two back to back: a gap with no heartbeat is
   worse than a stale end.** The new schedule's id is printed by `schedule_create` — record
   it in this file.
2. **Update the `ends` example above in this file** (it is the committed copy of the
   instance) and add the new instance id to the paragraph above.
3. **Record the extension in `docs/proposals/papers/master-plan.md` §6** (the plan's
   handback section) and in the campaign's coordinator block
   (`docs/proposals/papers/campaigns/builtin-call-admission.md`), with the date, the old end,
   the new end, and the directive that caused it.

**⇒ The extension does NOT change the gate cadence.** The run still ends with **ONE** gate,
near the end, carrying 100+ issue closures, and the pool is still refilled to 7 every time
the agent count goes down. A longer run means MORE haul before that one gate — it does not
mean more gates, and it does not mean a drained pool.

**MEASURED 2026-11-03 (the R38 run's first extension).** The owner extended the R38 run by
**24 hours**: the end moved from **2026-11-04 02:00 NZDT** to **2026-11-05 02:00 NZDT**.
The schedule was recreated as `sch_19eff064a001uPPxyMG3Muoa2P` with the identical prompt
and cadence and `ends.at = 2026-11-05T02:00:00.000+13:00`.

**MEASURED 2026-11-03 ~23:05 (the R38 run's pool reduction).** The pool target was lowered
from **7 to 5**, so the schedule's prompt changed and **the schedule was recreated** — there is
no `schedule_update` ⇒ the only way to change a prompt is delete + create. **⇒ THE CREATION
CALL'S END FIELD IS `ends: { at: "<iso>" }`, NOT `endsAt` — MEASURED: `endsAt` IS SILENTLY
IGNORED AND THE NEW SCHEDULE IS BORN WITH NO END.** The current instance is
**`sch_1a0df553a001e742yLwXJrJm7b`**, `ends.at = 2026-11-05T02:00:00.000+13:00`, prompt carrying
`--pool 5`. **⇒ A heartbeat survives a
session restart** — the schedule lives in the orchestrator's server, not in the session
(measured: the R38 heartbeat fired 17 times across a restart and kept its cadence).

**R43 (2026-11-24).** The coordinator is a Claude Code session, so the heartbeat is a session `CronCreate` job (`7,27,47 * * * *`, id `a552b24e`). Its run end is **2026-11-30 02:00 NZDT (MONDAY)** (owner directive 2026-11-26 ~10:30, extending it from 2026-11-27 02:00; the job was deleted and recreated back to back with the new bound), and the prompt deletes the job once that time has passed. The extension also permits **more than one gate**: one soon after the directive, and another near the run's end. Its pool row uses `--pool 14` (6 Claude + 8 MiniMax). A session cron dies with the session: a resumed coordinator recreates it.

### The prompt, verbatim

```
HEARTBEAT for the R38 campaign run. STATUS CHECK, THEN REKINDLE THE POOL.

1. Run: scripts/run_status.sh --staging /mnt/fast/worktrees/r28-staging --claims /var/tmp/bezel-scratch/r38-coord/claims.tsv --pool 5
2. Report the table (gate, jobserver, builders, memory, disk, staging, lanes, pool, stale). The pool target is 7 lanes (owner directive 2026-11-02 ~23:55 set it at 7; the owner's directive of 2026-11-03 ~23:05 LOWERED IT TO 5 — "reduce the pool to 5 agents. record this durably" — because the pool had been over-launched to 16-17 lanes and the box ran out of build budget; the standing rule in CLAUDE.md is 5). The `pool` row counts the DISTINCT lanes holding a live claim in the claims file, FLAGs a PARTIAL pool, and reads INFO for a drained one. The `builders` row carries a 5-second window as well as the instantaneous verdict, so a CLEAN instant next to a busy window means the box is building, not idle.
3. REKINDLE THE POOL TO 5 (owner directive 2026-11-03 ~23:05). If the pool row reads fewer than 5 live lanes, DISPATCH lanes IN THE SAME TURN to fill every empty slot. A PARTIAL POOL IS A REFILL, NOT A REPORT-AND-STOP. A lane that dies counts as a slot that freed; refill it in the same turn. Keep lanes file-disjoint (no two on the same hot dispatch function: typeCall, lowerBinary, the tryLower*Call family). At most TWO lanes may cold-build --area codegen at once; the rest queue behind them. Append each new lane to /var/tmp/bezel-scratch/r38-coord/claims.tsv (issue, lane, branch, worktree, hot_files, start, status; status is the LAST field) BEFORE dispatching it.
4. PICK LANDED COMMITS. If a lane has delivered a commit and a NON-AUTHOR review has recorded a verdict, pick it onto the staging branch: scripts/pick_stage.sh --branch r30-c1 --pool r38 --lane <branch> --reviewer <rev> --verdict ACCEPT|ACCEPT-W-NOTES --kind fix|test<sha>. A `narrow` commit is recorded with kind `fix` but its issue stays OPEN on GitHub. Never pick a commit whose review says REJECT.
5. DO NOT launch a gate. DO NOT push to origin — the one gate near the end of the run is a separate, deliberate act. DO NOT edit source in the staging worktree.
6. ONE GATE PER RUN, NEAR THE END, CARRYING 100+ ISSUE CLOSURES (owner directive 2026-11-03) => DO NOT DRAIN THE POOL TO GATE. Bank the haul; gate when the run ends.
7. If the table shows a failed gate, a stale builder, or a full disk, report it loudly and stop that part; the pool refill still happens.
```

The prompt names concrete paths (the staging worktree, the claims ledger). **The next run
must point those at ITS OWN paths** — the text above is the R38 instance. What must survive
the edit is the *rule*: status, then refill to 7, then pick landed commits; never gate,
never push.

## Where the rule also lives

- `CLAUDE.md` → *Gates* and *Pools and multiple coordinators* — the one-line standing rules.
- `docs/ops/coordinator-runbook.md` → *The orchestrator MUST run a CronCreate heartbeat* —
  the narrative and the Cycle-9 scar.
- `docs/proposals/papers/master-plan.md` → the gate cadence, restated by the owner's
  directive of 2026-11-03: **one** gate, near the run's end, carrying 100+ closures.
- `docs/proposals/papers/campaigns/builtin-call-admission.md` → the campaign's coordinator
  blocks, where the call is recorded with its date and its measurement.

**MEASURED 2026-11-04 ~17:25 (R38-ext: the coordinator moves to Claude Code; the run ends SATURDAY).**
The owner moved coordination from the OpenCode session to a Claude Code session. The OpenCode
coordinator deleted its schedules (`sch_1a0df553a001e742yLwXJrJm7b` and the end-of-run one-shot
`sch_1a2070f7e0019l8OjIgnYtkfdG`) on handover. The owner then set the run's end to
**2026-11-07 02:00 NZDT (Saturday)**. The Claude Code coordinator's heartbeat is a CronCreate job
in its own session (cadence `13,43 * * * *`). It is not an OpenCode schedule, so it does NOT
survive the end of that session: a successor coordinator recreates it from the standing rule
above. The rule itself is unchanged: STATUS then REKINDLE, one gate near the end, never gate or
push from the heartbeat.

**MEASURED 2026-11-11 02:11 NZDT (the R41 run's chain, with ONE gate still to come).** The staging
branch `r30-c1` stands at **`8e50676fa`** — **86 commits over `origin/main`** (`714ba5490`) — and
`scripts/run_status.sh --staging /mnt/fast/worktrees/r28-staging --claims
/var/tmp/bezel-scratch/r41-coord/claims.tsv --pool 6 --target 100` prints, on its `staging` row,
**`r30-c1 @ 8e50676fa | +86 over origin/main | closable 100/100 | fix-named 98`** — **⇒ THE OWNER's
100-CLOSURE FLOOR IS REACHED, AND THE ROW READS `FLAG` AND NAMES `scripts/pregate.sh`.** The
ledger's own summary (`scripts/pick_ledger.sh origin/main..r30-c1`) reads **86 commit(s)** ·
**`distinct fix issues: 98`** · **`distinct issues GitHub would close (keyword rule, subject+body,
any kind): 100`** · **`UNATTRIBUTED: 2 commit(s)`** — the two `bank:` commits, whose diffs touch only
`scripts/internal_residual.baseline` and `tests/conformance/rules/baseline.tsv`, so there was no
source change in them for a reviewer to read. **The 100 are 36 `campaign:using-heads`, 61
`campaign:builtin-call-admission` and 3 unlabelled (#3480, #8361, #8363); 97 of them are still OPEN
on GitHub and 3 (#3480, #4126, #7915) are already closed, so the push is a no-op re-close for those
three.** Both ratchets are **GREEN ON THIS TREE**: the corpus ratchet reads **`OK (5781 cases, 3742
ok, 210 known-divergent, 1829 unclassified)`** and the internal-residual ratchet reads **`OK
(total_internal_lines=69)`** — **69 IS THE BANKED BASELINE IN THIS TREE, SO THE COUNT IS EXACT, NOT
MERELY UNDER IT** (the corpus runner's own summary: `5781 cases: 3742 ok, 210 known-divergent, 1829
unclassified, 0 REGRESSION, 0 UNBANKED`). They were measured at `84e36307f6`
(`reviews/r41-final-ratchet.md`), **whose TREE IS BYTE-IDENTICAL TO THIS TIP's** —
`git rev-parse 84e36307f6^{tree}` = `git rev-parse r30-c1^{tree}` =
`ab591f5804a24f4756abd5a54a39d1cdc8053245` — because the three message surgeries that followed
changed commit MESSAGES ONLY, and a message cannot move a corpus row or an `internal:` emission.
**⇒ THE CONSEQUENCE: THE HEARTBEAT's REMAINING JOB IS TO HOLD THE POOL AND TO **NOT** GATE; THE GATE
IS THE RUN's LAST ACT.** The R41 gate has **NOT** run — the `gate` row still reads `pid: none | done:
0` and names `a30bb11d_cycle.log`, whose last line is `[gate_full_cycle 23:03:30] cycle COMPLETE
(/mnt/fast/worktrees/r28-staging @ a30bb11d): both oracles trustworthy-green + conformance green`,
and **`a30bb11d` IS R40's TIP — THE `origin/main` THIS RUN OPENED ON — NOT R41's**. **⇒ THE GATE's
VERDICT IS NOT YET MEASURED; IT WILL BE RECORDED HERE WHEN IT IS.**

## R44 (2026-12-04 → 2026-12-07) — the MiniMax-only instance (its gate RAN and PUSHED on 2026-12-05)

**This instance differs from the inherited R38 instance in four ways — two of them (the pool
target and the gate cadence) are decisions this run's owner took about the rule the R38 text
states at line 158, and two of them (the automation instead of a schedule, and the commit
trailer) are facts the R38 text does not cover.**

**The next run must inherit the differences as its TEMPLATE, not the R38 text — but the
differences are THIS run's owner's decisions, not a new rule: the pool size, the models and
the gate cadence belong to the owner of the run they govern, so a LATER run follows the
STANDING RULE at line 54 (one gate per run, near the end) unless its own owner says
otherwise.**

1. **The pool is 4 MiniMax agents — producers AND reviewers.** `minimax/MiniMax-M3.1-Flash`
   for most lanes (`#medium` / `#high` variants), `minimax/MiniMax-M4` for harder work
   (soundness reviews, fix-forwards). **The owner's directive of 2026-12-04 makes reviewers
   MiniMax lanes too, which OVERRIDES `CLAUDE.md`'s "OpenCode lanes are PRODUCERS ONLY".**
   A MiniMax verdict is a pick verdict in this run. **No Claude model or agent is dispatched
   for anything.** **⇒ R44 (2026-12-05, owner directive): THE POOL WAS REDUCED FROM 6 TO 4**
   (the repeated 2056 token-plan outages correlate with pool size) — **and that is this run's
   owner directive, not a new rule: the standing pool target of 7 is unchanged.**
2. **THE GATE ALREADY RAN AND PUSHED.** The owner answered the gate question **"No gate, keep
   banking"** on 2026-12-04 and **changed that answer on 2026-12-05**: the gate **PASSED both
   oracles and PUSHED at 2026-12-05 19:59:12 NZDT**, so **`origin/main` IS `1c2c61064`** and
   the 2026-12-04 answer no longer holds for this run. **THE REMAINING HAUL IS
   BANKED, NOT GATED: neither a gate nor a push happens again without the owner's say-so**
   (the live heartbeat's own instruction), so the `staging` row's "closable N/100 — run
   pregate, then gate" ACTION is **to be ignored** until the owner says otherwise. **LANES
   STILL NEVER GATE OR PUSH.** THE STANDING "ONE GATE PER RUN, NEAR THE END" CADENCE DOES NOT
   GOVERN THE REMAINING HAUL — A LATER RUN FOLLOWS THE STANDING RULE AT LINE 54 UNLESS ITS OWN
   OWNER SAYS OTHERWISE.
3. **The heartbeat is an OpenCode in-session AUTOMATION, not a CronCreate job and not an
   `sch_…` schedule:** id **`aut_245b6700e001TnKAlB6SmWuLwD`**, every **20 minutes**,
   `Pacific/Auckland`, `expires 2026-12-07T16:36:00+13:00`, targeting this coordinator
   session. **The run ends 2026-12-07 16:36 NZDT.** It is paused/resumed with
   `tools.automation.resume` / `.pause` — and it was PAUSED twice in this run, both times
   because of the token-plan outage below.
4. **The commit trailer names the model that actually wrote the commit** —
   `Co-Authored-By: MiniMax-M3.1-Flash <noreply@anthropic.com>` or
   `Co-Authored-By: MiniMax-M4 <noreply@anthropic.com>` — **one line, nothing else.** This
   overrides `CLAUDE.md`'s Claude trailer for every lane in this run, the coordinator's own
   commits included.

### Paths for this instance

- **Staging:** branch `r30-c1` in `/mnt/fast/worktrees/r28-staging`.
- **Claims ledger:** `/var/tmp/bezel-scratch/r44-coord/claims.tsv` (append-only; a claim's
  current status is its LAST row).
- **Coordinator scratch:** `/var/tmp/bezel-scratch/r44-coord/` — `STATE.md` is the
  authoritative run log, `briefs/RUN.md` carries the facts every lane reads.
- **Out of scope:** the **#9543** campaign (`campaign:uniform-plus-one`) — no issue, lane,
  review or pick of a #9543 commit, and **never touch `/mnt/fast/worktrees/r44-w10`**.

### The prompt, verbatim (R44)

```
HEARTBEAT for the R44 campaign run (continued; MiniMax-only pool of 4). STATUS CHECK, THEN REKINDLE THE POOL.

1. Run: scripts/run_status.sh --staging /mnt/fast/worktrees/r28-staging --claims /var/tmp/bezel-scratch/r44-coord/claims.tsv --pool 4
2. Report the table (gate, jobserver, builders, memory, disk, staging, lanes, pool, stale).
3. REKINDLE THE POOL TO 4. If the pool row reads fewer than 4 live lanes, DISPATCH lanes IN THE SAME TURN to fill every empty slot (a lane that dies counts as a slot that freed). A PARTIAL POOL IS A REFILL, NOT A REPORT-AND-STOP. A producer's handback frees its slot for ITS REVIEWER FIRST. Dispatch with scripts/lane_dispatch.sh (never the harness subagent tool), in PAIRS with a stagger, at most TWO cold --area codegen builds machine-wide. Append each new lane to /var/tmp/bezel-scratch/r44-coord/claims.tsv (issue, lane, branch, worktree, hot, start, status; status is the LAST field) BEFORE dispatching it, and record the session id the script prints as live:<role>:ses_...
4. MODELS: only MiniMax, mostly minimax/MiniMax-M3.1-Flash (#medium/#high); minimax/MiniMax-M4 for harder tasks (soundness reviews, fix-forwards). NEVER dispatch a Claude model or agent.
5. COMMIT TRAILER: exactly one line naming the model that actually wrote the commit — "Co-Authored-By: MiniMax-M3.1-Flash <noreply@anthropic.com>" for a 3.1 lane, "Co-Authored-By: MiniMax-M4 <noreply@anthropic.com>" for an M4 lane (including the coordinator's own commits). Verify it on every pick.
6. SCOPE: do NOT work the #9543 campaign (no campaign:uniform-plus-one issue, no #9543 lane, no review/pick of a #9543 commit; never touch /mnt/fast/worktrees/r44-w10). Take mostly EASY issues; defer hard ones (hand back "HARD").
7. PICK LANDED COMMITS. If a lane has delivered a commit and a NON-AUTHOR review has recorded a verdict, pick it onto the staging branch: scripts/pick_stage.sh --branch r30-c1 --pool r44 --lane <branch> --reviewer <rev> --verdict ACCEPT|ACCEPT-W-NOTES --kind fix|test|bank|infra <sha>. Never pick a commit whose review says REJECT.
8. DO NOT launch a gate. DO NOT push to origin. DO NOT edit source in the staging worktree.
9. If the table shows a failed gate, a stale builder, or a full disk, report it loudly and stop that part; the pool refill still happens.
```

**⇒ R44 (2026-12-05): the block above is the R44 prompt AS CREATED, with its pool figure
refreshed to the live automation's current one (6 → 4). THE LIVE AUTOMATION IS THE AUTHORITY:
its prompt has since recorded that the gate already ran and passed (`origin/main` =
`1c2c61064`), and it carries three further items — the closure hazard, the
proof-must-be-able-to-fail rule, and the 2056 recovery. Read it THERE, not here.**

### Three lessons this run paid for — inherit them

- **A token-plan outage (`Token Plan usage limit reached`, error 2056) kills the WHOLE pool at
  once, twice in this run.** The procedure that worked both times: **pause the heartbeat, close
  the claims, audit each lane's WIP, probe with ONE `--resume`, and only then refill by
  `--resume`** (a lane's branch already exists, so a fresh `git switch -c` would fail anyway).
  Never kill anything and never re-dispatch fresh. Three reviews were cut off mid-write, so
  every resume brief must demand a real last line (`VERDICT: …` or `NO VERDICT`).
- **`minimax/MiniMax-M4` takes NO variant** — `minimax/MiniMax-M4#high` fails with
  `Variant unavailable for minimax/MiniMax-M4: high`. Only `MiniMax-M3.1-Flash` takes
  `#medium` / `#high`.
- **Nothing was pushed until the gate, so a picked commit's closing keyword does not fire
  until the push — and R44's gate HAS pushed (2026-12-05 19:59:12 NZDT), so from here on
  this reads as a statement about a commit picked AFTER that push.** Every `fix #N` issue
  therefore stays OPEN on GitHub **until the push**. Hand-close
  only an issue that **no** commit names (a bookkeeping or duplicate issue), never a `fix #N`
  one — a hand-closed issue will not be closed by the eventual push. **⇒ R44 (2026-12-05): THE
  GATE PUSHED ON 2026-12-05 (19:59:12 NZDT, `origin/main` = `1c2c61064`) — so of the 282 issues
  its 402 commits name with a closing keyword, the 260 that were still OPEN CLOSED as that push
  drained (the other 22 were already closed before that push; the drain ran 9m05s, ending
  20:08:17 NZDT), and a commit picked after it stays open until the next push.**
  **CORRECTED 2026-12-05 (coordinator, after `fix #10312` landed as `a0b5aca173`).** This
  paragraph used to say the `closable` figure is computed from **commit messages only** and
  that hand-closing "does not move it — it makes the figure OVERSTATE", because the
  already-closed subtraction's cutoff was the **base commit's date**. That is no longer
  true: the figure is now **the count of issues that are OPEN NOW**, with a **now-cutoff**
  subtraction, so **a hand-close now REDUCES the figure correctly**. `rev-n47b` measured
  that with its own fixture (1 -> 0). The advice above (hand-close only what no commit names)
  survives; the reason does not.
  **Two operational facts `rev-n47b` measured, both worth inheriting:**
  1. **The figure depends on WHICH `scripts/` you run.** `scripts/run_status.sh` invoked from
     the **main checkout** uses that checkout's `pick_ledger`, which is at `origin/main` and
     does **not** have the now-cutoff — it prints the **RAW** figure. Invoked from the
     **staging worktree** it prints the honest one. Measured on the same frozen range:
     main-checkout scripts `closable 275/100`, staging-worktree scripts `closable 253/100`;
     after this run's later picks the staging figure read `255/100`. **Run the status check
     from the staging worktree, or the number you report is the raw one.**
  2. **Precision:** on that range all 22 closed issues were closed *before* the base commit's
     date (latest `2026-11-29T22:22:05Z` < base `23:16:25Z`), so the 22 came from the
     raw->subtracted fix, **not** from the new now-cutoff, whose marginal contribution that
     day was **0**.


## R46 (2026-12-13 → 2026-12-15) — the MiniMax-only instance (pool 4 as of 2026-12-14, harness-dispatched)

**This instance continues R45's staging ref `r30-c1` and inherits R44's MiniMax-only pattern with
four differences. Three are this run's owner's decisions of 2026-12-13 (the pool size, the lane
mechanism, the campaign scope); the fourth is the standing gate cadence. None of them is a new
rule — a later run follows the standing rule unless its own owner says otherwise.**

1. **The pool is 4 MiniMax-M3.1-Flash lanes — producers AND reviewers.** The owner's directive of
   2026-12-13 set the pool at **7**; the owner's directive of **2026-12-14** lowered it to **4** and
   every model in the run is the same MiniMax M3.1 Flash. **A MiniMax verdict is a pick verdict in this run.** This overrides
   `CLAUDE.md`'s "OpenCode lanes are PRODUCERS ONLY" for this run, the same override R44
   recorded.
2. **THE LANE MECHANISM IS THE HARNESS `Agent` TOOL, NOT `scripts/lane_dispatch.sh`.** The
   owner's directive of 2026-12-13 says *"Do not use OpenCode lanes."* `lane_dispatch.sh`
   creates an OpenCode child session, so it is not used in this run: the lanes are **harness
   subagents** (`Agent`, `model: sonnet`, which this environment maps to
   `MiniMax-M3.1-Flash[1m]`). **⇒ THE `CLAUDE.md` WARNING THAT THE HARNESS `subagent` TOOL
   BLOCKS THE TURN IS AN OPENCODE-HARNESS MEASUREMENT, NOT A CLAUDE-CODE ONE: the Claude Code
   `Agent` tool returns immediately with an agent id and the lane runs in the background.** The
   pool is counted with the agent list reconciled against the claims ledger
   (`scripts/live_lanes.py`, exit 3 on a mismatch). **Each brief carries the ABSOLUTE worktree
   path**, because the `Agent` tool's `isolation: "worktree"` lands under `/home` (which the
   project forbids); `git worktree add` under `/mnt/fast/worktrees` is the mechanism.
3. **THE #9543 CAMPAIGN IS PARKED BY NAME.** The owner's directive of 2026-12-13 says *"Don't
   work on the 9543 campaign, work on other open work items."* **⇒ EVERY issue labelled
   `campaign:uniform-plus-one` IS OUT OF SCOPE FOR THIS RUN: no lane, no review, no pick, no
   issue work on it.** The six branches that hold landed-but-unpicked work in that campaign are
   PARKED, with their SHAs, in `/var/tmp/bezel-scratch/r46-coord/parked-uniform-plus-one.tsv`,
   so the work is not lost; a later owner that un-parks the campaign reads that file as the work
   list. **⇒ "REVIEW ALL LANE OUTPUT WORK" IS READ AS: every commit a lane in THIS run produces
   gets a non-author review before it is picked.**
4. **The commit trailer** names the model that actually wrote the commit —
   `Co-Authored-By: MiniMax-M3.1-Flash <noreply@anthropic.com>` — **one line, nothing else**,
   for every lane and for the coordinator's own commits.
5. **THE GATE CADENCE IS THE STANDING ONE: ONE GATE, NEAR THE RUN'S END, CARRYING 100+
   CLOSURES.** The staging tip carries 282 GitHub-closable issues, over the floor. **THE
   HEARTBEAT NEVER LAUNCHES A GATE**: the coordinator does, after the pool is drained, with
   `scripts/gate_and_push.sh`, and only after `scripts/pregate.sh` says READY, with zero agents
   and zero builders and the tree frozen.

**The campaigns worked this run are 7 (generic-boundaries), 6 (closures-cells), 2
(builtin-call-admission) and diagnostics-ergonomics.** Campaign 7 is where R45's banked haul
sits — the three review lanes are on ITS landed fixes — and its hot-file sets are declared
disjoint from campaigns 2 and 6's (semantics track: 2 and 7; ownership track: 6). **⇒ THAT IS
A DEVIATION FROM THE "ONE CAMPAIGN PER REPOSITORY, A SECOND ONLY IN THE OTHER TRACK, NEVER
THREE" RULE, and it is THIS run's owner's directive plus the R45 haul's shape: the deviation is
RECORDED, not hidden.**

### Paths for this instance

- **Staging:** branch `r30-c1` in `/mnt/fast/worktrees/r28-staging`.
- **Claims ledger:** `/var/tmp/bezel-scratch/r46-coord/claims.tsv` (append-only; a claim's
  current status is its LAST row).
- **Coordinator scratch:** `/var/tmp/bezel-scratch/r46-coord/` — `STATE.md` is the authoritative
  run log, `briefs/` holds the lane briefs, `logs/` holds the handbacks and review reports.
- **Parked work:** `/var/tmp/bezel-scratch/r46-coord/parked-uniform-plus-one.tsv`.
- **Heartbeat:** a **CronCreate** job, id **`ee464072`**, at `7,27,47 * * * *`, session-only,
  **the run ends 2026-12-15 16:00 NZDT** (the owner's 2026-12-14 directive extended R46's end from 01:30 to 16:00 the same day).
- **Out of scope:** the **#9543** campaign (`campaign:uniform-plus-one`) — no issue, lane,
  review or pick of a #9543 commit, and **never touch `/mnt/fast/worktrees/r44-w10`**.

### The prompt, verbatim (R46)

```
HEARTBEAT for the R46 Bezel run (continues R45's staging ref r30-c1). STATUS CHECK, THEN REKINDLE THE POOL.

Every tick, in this order - NEVER report-and-stop:

1. STATUS. Run `scripts/run_status.sh --claims /var/tmp/bezel-scratch/r46-coord/claims.tsv --pool 4` FROM THE STAGING WORKTREE (/mnt/fast/worktrees/r28-staging) - the main checkout's scripts print the RAW closable figure. Read the table and every ACTION line.
2. COUNT. The pool target is 4 LIVE lanes. A lane whose last claims.tsv row is `live` is a CLAIM, not an agent - the measurement is the agent list (ListAgents) reconciled against the ledger (phantom = live row with no agent; unrecorded = a running agent with no live row). scripts/live_lanes.py exits 3 on a mismatch.
3. REKINDLE. If fewer than 4 lanes are live, DISPATCH lanes IN THE SAME TICK - pairs, staggered, never the whole pool in one burst. A lane that dies counts as a slot that freed. Refill priority: (a) a PRODUCER'S REVIEWER first (a producer's handback frees its slot for its reviewer), (b) REVIEW of landed-but-unpicked in-scope work, (c) new producers on unclaimed open issues that are NOT campaign:uniform-plus-one.
4. THE SCOPE. The #9543 campaign (campaign:uniform-plus-one) is PARKED: no lane, no review, no pick, no issue work on it. Its landed-but-unpicked branches are listed in /var/tmp/bezel-scratch/r46-coord/parked-uniform-plus-one.tsv - leave them there. Never touch /mnt/fast/worktrees/r44-w10.
5. PICKS. **⇒ WAIT FOR THE REVIEWING AGENT'S COMPLETION** - a verdict line can MOVE while the report is still being written (the #10477 report said ACCEPT at 10:10 and its handback said ACCEPT-W-NOTES at 10:36). When a lane's handback has a non-author review ending in a final `VERDICT:` line, pick it with `scripts/pick_stage.sh --branch r30-c1 --pool r46 --lane <branch> --reviewer <id> --verdict ACCEPT|ACCEPT-W-NOTES --kind fix|test|bank|infra <sha>...` - ancestor first, and verify the REF (`git log -1 <branch>`; `git merge-base --is-ancestor r30-c1 <branch>`), not the SHA the handback names. Every staging commit needs a pick note; UNATTRIBUTED 0 is a gate precondition.
6. THE MODEL. Every lane is MiniMax-M3.1-Flash, dispatched with the harness Agent tool - OpenCode lanes are FORBIDDEN by the owner's directive. Every commit's trailer is exactly `Co-Authored-By: MiniMax-M3.1-Flash <noreply@anthropic.com>`, one line, nothing else.
7. NEVER: launch a gate, push to origin, edit the staging worktree, run the full suite, or run more than 4 lanes.

The run ends 2026-12-15 16:00 NZDT (4 pm Tuesday; the owner's 2026-12-14 directive extended R46's end from 01:30 to 16:00 the same day). **⇒ STOP DISPATCHING AT 2026-12-15 11:00 NZDT** - that leaves 5h for the gate, the push, and a fix-forward. ONE gate, near the end, carrying 100+ closures, is the standing cadence - but the heartbeat NEVER launches it: the coordinator does, after the pool is drained, with scripts/gate_and_push.sh, and only after scripts/pregate.sh says READY. **⇒ THE POOL TARGET IS 4, NOT 7 (owner directive 2026-12-14).**
```


## R47 (2026-12-16 → 2026-12-19) — the #9543-primary instance (6 Claude + 14 MiniMax lanes)

**This instance continues staging ref `r30-c1` from `origin/main` `caba543b5` (R46's pushed tip). The
owner's directive of 2026-12-16 sets five things; everything else is the standing rule.**

1. **The run ends 2026-12-20 14:00 NZDT** (72 hours from 2026-12-16 ~14:10, extended 24 h by the owner on
   2026-12-18; producers stop 2026-12-20 08:00, then drain, then the one gate).
2. **#9543 (`campaign:uniform-plus-one`) is the PRIMARY campaign again**, un-parking it after R46.
   R46's parked list (`/var/tmp/bezel-scratch/r46-coord/parked-uniform-plus-one.tsv`) is this run's
   first review work. Other campaigns fill the remaining slots (*"fill the lanes with bugfixes and
   features from other campaigns too"*). **This is a deviation from the one-campaign rule, and it is
   recorded, not hidden.**
3. **The pool is 4 Claude lanes + 16 MiniMax-M3.1-Flash lanes** (owner, 2026-12-17 after the reboot; it was
   6 + 14 at the start). The Claude lanes are harness `Agent`
   subagents (producers, reviewers and harvest lanes together, with at least one producer). The
   MiniMax lanes are OpenCode, and **every new one runs STANDALONE**:
   `scripts/lane_dispatch.sh --standalone` (owner 2026-12-18, after the R47 harness test tied; runbook,
   *Standalone lanes*). The shared server only resumes sessions that already live there. Never MiniMax-M4.
4. **An EASY MiniMax fix may be reviewed by a MiniMax lane, and that verdict is a pick verdict** —
   the owner's exception to "OpenCode lanes are producers only". Ownership, disposal and #9543
   soundness reviews stay Claude.
5. **Fable is allowed for hard fixes** (and remains the rule after two refutations). Economy comes from
   the model and effort chosen per dispatch, never from a smaller pool.

The gate cadence is the standing one: **ONE gate near the end, carrying 100+ closures**; the
heartbeat never launches it.

### Paths for this instance

- **Staging:** branch `r30-c1` in `/mnt/fast/worktrees/r28-staging`.
- **Claims:** `/var/tmp/bezel-scratch/r47-coord/claims.tsv`. **Log:** `STATE.md` there.
- **Heartbeat:** CronCreate `42ea30df`, `7,27,47 * * * *`, session-only. **The run ends 2026-12-19
  14:00 NZDT.**

### The prompt, verbatim (R47)

The cron's prompt points at this file's copy:

```
HEARTBEAT for the R47 Bezel run (staging r30-c1; ends 2026-12-19 14:00 NZDT). STATUS CHECK, THEN REKINDLE THE POOL. Never report-and-stop.

1. STATUS: run `bash /var/tmp/bezel-scratch/r47-coord/hb.sh` (run_status table, MiniMax session reconciliation, newest handbacks/reviews). Read every ACTION line. Read the LAST lines of /var/tmp/bezel-scratch/r47-coord/STATE.md.
2. COUNT: targets are 6 Claude lanes (harness Agent; producers+reviewers+harvest; at least 1 producer) and 14 MiniMax-M3.1-Flash lanes (OpenCode, via /var/tmp/bezel-scratch/r47-coord/dispatch_lane.sh). A `live` claim is a promise; the measurement is the agent list / running opencode sessions. MiniMax handbacks arrive SILENTLY: a DONE row in hb.sh output means read logs/<lane>.handback.md.
3. REKINDLE in the same tick, pairs, staggered: (a) a producer's REVIEWER first (Claude for ownership/codegen-soundness/#9543 work; an EASY MiniMax fix may be reviewed by a MiniMax lane, role=reviewing, owner 2026-12-16), (b) #9543 (campaign:uniform-plus-one) producers from reports/triage-9543.md, (c) fillers from other campaigns. Five-source check before every dispatch.
4. PICKS: only on a final `VERDICT:` line of a non-author review, after the reviewing agent has COMPLETED. scripts/handback_check.sh first; verify the REF; pick with scripts/pick_stage.sh --branch r30-c1 --pool r47 ... ancestor first. Queue accepted reviews' probe dirs for a harvest lane (one per 4-6 picks).
5. MODELS/EFFORT: economise by choice, not pool size. Sonnet medium for mechanical, Sonnet/Opus high for soundness reviews, Opus for hard fixes, Fable high after two refutations or for design-level #9543 work. MiniMax M3.1 only (never M4). Trailers: exactly one line naming the writing model.
6. NEVER: launch a gate, push, edit the staging worktree, run the full suite. ONE gate near the end with 100+ closures: stop dispatching producers at 2026-12-19 08:00 NZDT, drain (let lanes finish), then pregate + gate_and_push.
7. Append a one-line tick summary to STATE.md.
```

---

## R49 (2026-12-22 → 2026-12-29) — the Emitter-split and fix instance (3 Claude lanes, 10 MiniMax lanes)

**This instance continues staging ref `r30-c1` from `origin/main` `6e73e00d1`. The owner's directive of
2026-12-22 ~16:00 NZDT sets these; everything else is the standing rule.**

1. **The run ends 2026-12-29 00:00 NZDT** (the owner extended it by 48 hours on 2026-12-24 and again
   on 2026-12-25; it was 2026-12-25 00:00). Last producer stop 2026-12-28 17:00.
2. **The `Emitter` split comes first**, before the agent pool starts.
3. **The pool is 3 Claude lanes and 10 MiniMax lanes** (owner, 2026-12-25; it was 16, then 6, then
   4 Claude lanes): running lanes finish, none is killed, and a lane is started or resumed only when
   fewer than that are live. Standalone MiniMax M3.1 lanes do the easy fixes. **This run's
   override of "OpenCode lanes are producers only"** (owner, 2026-12-23): MiniMax may review simple
   MiniMax fixes; a fix that touches memory, ownership or codegen keeps its Claude review.
4. **Work:** #9543 (`campaign:uniform-plus-one`), then issues of other campaigns.
5. **Every fix gets a thorough non-author review, and every discovered issue is filed.**

**Two gates, because the run was extended twice:** a middle one about 21:30 on 2026-12-26 (no new
lanes from 17:00 that day until it has passed) and the final one about 21:30 on 2026-12-28. The
heartbeat never launches a gate. A later run follows the standing cadence of one.

### Paths for this instance

- **Staging:** branch `r30-c1` in `/mnt/fast/worktrees/r28-staging`.
- **Claims:** `/var/tmp/bezel-scratch/r49-coord/claims.tsv`. **Log:** `STATE.md` there.
- **Heartbeat:** CronCreate, `13,43 * * * *`, recurring, not durable (session-only). **The run ends
  2026-12-29 00:00 NZDT.**

### The prompt, verbatim (R49)

```
R49 heartbeat (ends 2026-12-29 00:00 NZDT, extended another 48 h by the owner on 2026-12-25). First check that cat /proc/self/cgroup names bezel-lane.slice (the capped shell); if not, start /var/tmp/bezel-scratch/r49-coord/bezelc_memguard.sh with the session scope name as its argument. Read the tail of /var/tmp/bezel-scratch/r49-coord/STATE.md and claims.tsv, check date, agents, MiniMax lanes, jobserver, memory, /mnt/fast disk, and the last line of logs/keep-warm.log. POOL (owner, 2026-12-25 21:49): 3 Claude lanes and 10 MiniMax lanes for the rest of the run, to save Claude usage. Let running ones finish, never kill one; start or resume a Claude lane only when fewer than 3 are live (reviewers first, then rework of refused fixes), then hold it at 3. Start or resume a standalone MiniMax M3.1 lane (scripts/lane_dispatch.sh --standalone, model minimax/MiniMax-M3.1-Flash) only when fewer than 10 are live, then hold it at 10: producers of easy fixes and reviewers of simple ones. Every MiniMax fix gets a non-author review: the simple ones may be reviewed by another MiniMax lane (owner, 2026-12-23), everything that touches memory, ownership or codegen by Claude; read a MiniMax report yourself before a pick. MiniMax lanes end silently: check their client PIDs, logs, handback and review files at every tick. Queued briefs first, then #9543, then other campaigns. Pick only on a final VERDICT from a finished non-author reviewer, using handback_check.sh and pick_stage.sh; file the issue material of every report; queue accepted probes for harvest. A dead lane is resumed, not redispatched. Do not launch a gate or push from this tick. Middle gate about 21:30 on 2026-12-26, no new lanes from 17:00 that day until it has passed; then refill the pool. Last producer stop 2026-12-28 17:00; final gate about 21:30 on 2026-12-28. Append one line to STATE.md.
```
