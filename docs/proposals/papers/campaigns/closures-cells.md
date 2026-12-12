# Campaign 6: closures-cells (ownership track)

## Entry
- **ACTIVE since 2026-11-19, by the owner's ruling.** The R42 coordinator reported that since the 2026-11-18 gate, 42 of
  51 producer issues carried `campaign:closures-cells` while master-plan §6 listed the campaign as QUEUED (blocked on
  campaign 4). The owner chose to make it official. Campaign 1 (using-heads) is PARKED at EXIT to free the
  ownership-track slot. Campaign 2 (builtin-call-admission, the sema track) stays ACTIVE (§1.2: one campaign per track).
- **Members:** the label query `campaign:closures-cells` returned 183 issues at entry, 169 OPEN and 14 CLOSED.
- **Scope:** closure capture cells, closure-argument release, and lambda-frame discharge (§27.5, §28.3.11, §28.9,
  §28.11, §28.14; v0.359).
- **No anchor lane was run.** The campaign was entered mid-run with instance lanes already landing. The exit review
  must say whether a shared root cause should have been anchored (§2).

## Coordinator block
- R42 coordinator. The run ends **2026-11-20 02:00 NZDT**, with one gate on Thursday evening 2026-11-19 and then the
  static pre-release.
- R43 coordinator (Claude Code). The run ends **2026-11-30 02:00 NZDT (MONDAY)** (owner extension 2026-11-26; originally 2026-11-27 02:00), with two gates: one on 2026-11-26 and one near the end.
- R44 coordinator (OpenCode MiniMax-M4). The run runs **2026-12-04 → 2026-12-07 16:36 NZDT (MONDAY)** (owner extension 2026-12-04 ~16:35 NZDT, 72 more hours), and the answer to the gate question **was** *"No gate, keep banking"* — **superseded on 2026-12-05**, when the owner authorised the gate: it **PASSED both oracles and PUSHED at 2026-12-05 19:59:12 NZDT**, and **`origin/main` IS NOW `1c2c61064`**. **⇒ THE GATE ALREADY RAN AND PUSHED: the remaining haul is BANKED ON `r30-c1`, NOT GATED, and neither a gate nor a push happens again without the owner's say-so**, so the `staging` row's "closable N/100 — run pregate, then gate" ACTION is to be ignored until the owner says otherwise. **⇒ THAT IS THIS RUN's OWNER DIRECTIVE, NOT A NEW RULE: a later run follows the standing one-gate-per-run cadence unless its own owner says otherwise.** Pool: 4 MiniMax agents — producers **AND** reviewers, so a non-author MiniMax verdict IS a pick verdict in this run — and **no Claude model or agent is dispatched for anything**. **⇒ R44 (2026-12-05, owner directive): the pool was reduced from 6 to 4** (the repeated 2056 token-plan outages correlate with pool size) — **that is this run's owner directive, not a new rule**. The heartbeat is an OpenCode in-session **automation** (id `aut_245b6700e001TnKAlB6SmWuLwD`, every 20 minutes, `Pacific/Auckland`, `expires 2026-12-07T16:36:00+13:00`), not a CronCreate job and not an `sch_…` schedule. The **#9543** campaign (`campaign:uniform-plus-one`) is out of scope for this run.
- R46 coordinator (Claude Code session, MiniMax-M3.1-Flash lanes). The run runs **2026-12-13 02:30 → 2026-12-15 01:30 NZDT** (48 hours). Pool: **7 MiniMax-M3.1-Flash lanes, producers AND reviewers**, dispatched with the harness `Agent` tool (the owner forbids OpenCode lanes), every commit's trailer `Co-Authored-By: MiniMax-M3.1-Flash <noreply@anthropic.com>`. The **#9543 campaign (`campaign:uniform-plus-one`) is PARKED** for this run — no lane, no review, no pick, no issue work on it — and its landed-but-unpicked branches are parked with their SHAs in `/var/tmp/bezel-scratch/r46-coord/parked-uniform-plus-one.tsv`. **ONE gate, near the run's end**, carrying the run's 100+ closures; the heartbeat never launches it. Campaigns worked: 7 (generic-boundaries — where R45's banked haul sits), 6 (closures-cells), 2 (builtin-call-admission), diagnostics-ergonomics; their hot-file sets are declared disjoint.
