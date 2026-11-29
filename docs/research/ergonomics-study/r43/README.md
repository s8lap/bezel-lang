# Ergonomics recheck on r43

*2026-11-29. Pre-release compiler r43 (`bezelc-0.0.0-c81a9e5f`), compared side by side with r42 (`bezelc-0.0.0-8ccf7ff0`). Both were run in checked disposal mode, as `bezelc --checked-disposal file.bzl -o exe`. Docs on this branch are at v0.361. Evidence only: no proposals. The issues for the frictions that had none were filed on 2026-11-29.*

## Runner totals

`../run.sh` over every study program and repro (r43 report: `/var/tmp/bezel-ergo-run/20261129-223742-9ppif8xi/report.tsv`):

| | finals | drafts | repros |
|---|---|---|---|
| r42 | 62/63 | 79/138 | 24/42 |
| **r43** | **62/63** | **93/138** | **38/42** |

No item regressed. t40 is still half done, because its mutex half cannot be written (`Locked<T>`, #1721). Four repros still fail:

- B08 (#6698);
- B17 (#7170/#7215);
- NB01: `IFailure` now resolves (#8414 is closed), but an arm binding `var f: IFailure =>` is typed `IFailure` and not `Exception`, so `f.Message` is rejected (#8415);
- NB08 (#9051).

## Friction rows

`data/recheck-frictions.tsv` rechecks 103 rows. It has the 63 first-study rows that were `still` or `changed` on r42, and all 40 rows from `../r42/data/new-frictions.tsv`. Each row keeps its r42 columns and adds `r43_status`, `evidence_r43` and `open_issue_r43`.

| r43_status | first-study rows (63) | r42 new rows (40) | total |
|---|---|---|---|
| resolved | 8 | 15 | **23** |
| still | 25 | 10 | **35** |
| changed | 0 | 2 | **2** |
| n/a (language rule or user error, re-confirmed at v0.361) | 29 | 12 | **41** |
| known-gap (reflection, #3819) | 1 | 1 | **2** |

**Resolved on r43.** All 23 were fixed in the compiler. None needed a document change.

- **Stdlib items that are now implemented:**
  - `Counter<K>`: F005, F036 and N036.
  - The `Json` facade: F054.
  - A stored `GroupBy` result: F011.
  - `string.IsEmpty`: N002.
  - `IFailure` as a marker: N001 and N008.
- **Inference residuals:**
  - B1/NB16: F003 and F004.
  - B3/NB17: F012 and F031.
- **Generic code:** NB6, NB7, NB9 and NB10 (N017, N018, N022 and N023), and NB15 (N040).
- **Ownership:** collection-literal locals (#8498, still open): N015.
- **Serialization:** an array of choices now deserializes: N016.
- **Exceptions:** `Exception.ToString()` now includes the message: N006.
- **Concurrency:**
  - The bounded channel (N026): 25/25 runs correct at capacity 1, and 25/25 at capacity 4, where the sum is 165.
  - The `AcquireAsync` stall (N028): 25/25.
  - The scoped-handler over-release (N031): 25/25.

**Stale doc markers.** Several documents still mark these items as not yet implemented:

- `Counter` (code-generation reference, #3848, closed);
- the `Json` facades (reference §5 import table);
- the stored `GroupBy` (#4694, closed);
- `s.IsEmpty` (#2348).

r43 implements all of them. Remove the markers through the spec-change process.

## Remaining frictions by theme (still + changed, 37 rows)

| Theme | Rows | Open issue |
|---|---|---|
| **Narrowed local typed nullable in an `if`-expression or `case` arm (B8).** The error is reported at the later use. | F017, F018, N035 | #6698 |
| **`Select` with an interpolated projection rejected as a leak (B17)** | F071, F082 | #7170, #7215 |
| **`IFailure` arm binding typed `IFailure`, so `f.Message` is rejected** | N004, N024 (changed) | #8415 |
| **Spurious `internal:` short-circuit warning in a generic body** | N020 | #9051 |
| **A missing file reads as empty (no `FileNotFoundException`)** | N003 | #7057 |
| **Trust report silent on a primary-constructor parameter stored by a field initializer** | N032 | #7467 |
| **`Locked<T>` not implemented, and its cascade** | F094, F095 | #1721 |
| **Diagnostic cascades and misplaced errors.** These are: nested `case` (215 lines); unknown `"""` literal (17 lines); `out` as a name (5 to 8 lines); t28's 8 conversion errors before the call-bounded cause; t09's typeof plus `Equals` errors; the JSON end-of-object run-time messages; and `return` as an arm body, where the error is reported at the following `end` line. | F027, F060, F066, F077, F085, N011, N039 | #9957, #9959, #9956, #9955, #9953, #9954, #9958 |
| **Query surface: no `MaxBy`/`MinBy`** | F024, F068 | #1457 (proposal 0026) |
| **Text stdlib** | | |
| — no regex | F006, N037 | #1449 (proposal 0020) |
| — no whitespace split | F001 | #9960 |
| — no CSV reader | F016 | #9961 |
| **Serialization shape** | | |
| — `JsonOptions` is five positional components with no defaults | F057, N012 | #9962 |
| — no naming policy | F061, N013 | #9963 |
| — no end-of-object probe in `IDeserializer` | F059 | #9964 |
| — no default for `serialized optional` | N014 | #9965 |
| **IO and dates** | | |
| — no file-size API | F051 | none (proposal 0071 not in stdlib) |
| — `DateOnly` has no arithmetic | F091 | #9966 |
| **Design gaps, by design today** | | |
| — no tuples | F034, F070 | none (DECLINED.md: deferred, D-0002) |
| — no choice case-name string | F025 | #9967 |
| — no single-lookup upsert | F039 | #9968 |

Known gaps, not probed further: reflection (F029 `typeof(E).EnumValues`, N005 `GetType()`; #3819).

**Issues filed on 2026-11-29 for the frictions that had none:**

- Diagnostics:
  - nested statement `case` cascade (F085): #9953;
  - `"""` literal cascade (N011): #9954;
  - `out` as a parameter name (F077): #9955;
  - nested generic calls, spurious conversion errors before the call-bounded cause (F066): #9956;
  - `typeof` failure followed by a bogus `Equals` arity error (F027): #9957;
  - `return` as an arm body, reported at the `end` (N039): #9958;
  - JSON end-of-object run-time messages (F060): #9959.
- Stdlib gaps:
  - whitespace split (F001): #9960;
  - a CSV reader (F016): #9961;
  - `JsonOptions` positional components with no defaults (F057, N012): #9962;
  - a JSON naming policy (F061, N013): #9963;
  - an `IDeserializer` end-of-object probe (F059): #9964;
  - a `serialized optional` default (N014): #9965;
  - `DateOnly` arithmetic (F091): #9966;
  - a choice case-name string (F025): #9967;
  - a single-lookup upsert (F039): #9968.
- Docs: the sender-minting trap (N025): #9969.

**Not filed:**

- The file-size API (F051): proposal 0071 is pending and has no tracking issue (its header says "none yet"), so there was nothing to comment on.
- Tuples (F034, F070): deferred as D-0002.

## Method

- **Where the runner decides a row, its result is used.** These are the B/NB repro verdicts and the per-draft results. For a compile-time row, each study draft was also compiled with both compilers, and the diagnostics were diffed with the paths stripped. In every row marked `still`, the diagnostic is identical to r42's.
- **Where it does not decide a row, a minimal probe was written.** These are `Counter`, `Json`, the stored `GroupBy`, `MaxBy`, `Split()`, NB11 at capacity 4, and the trust report on n17. The concurrency repros were looped 25 times.
- **Scratch** is in `/var/tmp/bezel-scratch/r43/frictions/`.
- **Spec check.** Each `n/a` row's rule was checked in spec, stdlib or Appendix B at v0.361. The v0.360 and v0.361 changelog entries change none of these rules.
- **Issue numbers** come from the GitHub REST search and issue endpoints.
