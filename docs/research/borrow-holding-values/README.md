# Values that hold borrows, stored: evidence for proposal 0223

Everything here only reads the repository. Rerun from any directory:

| Command | Writes | Time |
|---|---|---|
| `model/run_all.sh` | `model/out/*.txt` | 8 minutes, two processes |
| `probes/run_all.sh > probes/results.txt` | `probes/results.txt`; raw compiler text in `/var/tmp/bezel-scratch/v0223/probes/` | 1 minute; `BEZELC` names the compiler |
| `python3 -I counts/count_stores.py > counts/counts.txt` | the counts of programs; `--list KIND` prints the hits, `--check` runs it over the probes | 1 minute |
| `python3 -I counts/edits.py --show > counts/edits.txt` | every edit to the spec and the standard library, old and new text, with word counts | at once; it reads v0.370 and stops if an old text is not found |

## The model

`model/bzcore_0223.py` is a copy of proposal 0212's model (`docs/research/static-ownership-tracking/0212/model/bzcore_0212.py`) with a record value `V`, a class `D` that has an owned field and stores a `V`, and a callee that leaves a task running. The original's two self-tests still pass in the copy. The header of the file describes the statements.

- `selftest0223` runs 28 programs with known verdicts. Where a part of the rule rejects a program, the same program is run with that part switched off, and must be accepted and fail.
- `sweep0223` checks every program up to a bound, runs the accepted ones on every path, and prints the ways they fail, by who read and by how the object ended. It then does the same with each part of the rule switched off and prints only what changes. `NEW CLASS` marks a kind of failure that the rule does not have.
- Every accepted program that stores a value is also compared with its twin, the same program with the value kept in a local.

| Part switched off | What it stands for | Caught by |
|---|---|---|
| `v_mint_carries` | an instance carries the sources of its constructor's arguments | all sweeps with a holder |
| `v_store_carries` | a later store adds sources | the self-test; `kept_block`, `random` |
| `v_read_back` | a value read out carries the holder's sources | the self-test; `kept`, `kept_field`, `kept_block`, `random` |
| `v_read_binding` | a value read out carries the holder's binding | the self-test; in the sweeps it only adds programs of known kinds |
| `v_self_excluded` | proposal item 4 | all sweeps with a holder |
| `v_erasure_barred` | no value at an `Object` parameter | all sweeps |
| `v_paths` | field paths (spec 28.3.9) | the self-test; `straight`, `random` |

Not covered: generics, real calls and bodies (a member is one statement), interfaces, inline arrays, choices, collections, awaited tasks, several fields, wrapper children, and a span's own way of reading.

## The probes

Compiled with the r48 prerelease (25714df8) under `--checked-disposal --report-trust-admissions`. The prerelease lags the spec, so a probe shows what the compiler does.

| Probe | Shows |
|---|---|
| `f1`, `f3`, `c1` | a record, a span and a collection of records in a field: rejected |
| `f2`, `c2` | the same programs with the record written out as its parts: accepted on trust |
| `f4`, `f5` | the source is sent away while a holder of the parts, or a local record, is used: accepted and faults; rejected |
| `f6`, `f7`, `f8` | an inline array of borrows and a `CancellationToken` in a field: accepted, against the spec; the remedy for a token |
| `c3`, `c4` | a local collection of records passed to an `async` method; elements moved between slots |
| `g1` to `g3` | generic storage at a class and at a record (accepted, against §9.7), and a bare `T` that stores nothing |
| `o1` to `o3` | an object that reaches an abandoned task through a plain `Object` parameter: accepted. The record forms: rejected |
| `r1` | a record read out of a local collection is bounded by the collection |
| `s1`, `s2` | a span over the object's own buffer: rejected. The class-typed form: accepted, then faults |
| `s3`, `s4` | a local record, and a local span, over a field that a method replaces: a fault; no fault, although the memory is freed |
| `s5`, `s6` | an owned child that keeps the parts of a record over a sibling field: accepted; faults, or goes unnoticed when the value is sent away |
| `t1` to `t3` | a record over a temporary within one statement: accepted |
| `t4`, `t5` | a constructor that keeps a part of such a record, or the temporary itself: accepted on trust |
| `x1`, `x2` | a member takes an object out while a local borrows it, and it is sent away: accepted. What `x2` prints varies |

## The counts

`count_stores.py` reads the declarations of each program and no flow. It was checked with `--check`, whose answers are known, and by reading every hit of the kinds `field`, `coll`, `generic`, `null` and `static`. The hits of `local` were searched for a transfer or disposal of a source, and none was found in a program that compiles.

Tests whose expectation changes, found by reading:

- Corpus: `s9_7_0007`, `s9_7_0009`, `s9_7_0037`, `s9_7_0038`, `l4_14_0005`, `s35_4_0003`, `s28_11_0018`.
- lit, all in `ownership/`: `choice_borrow_field_2209__record_with_choice_field_still_rejected`, `choice_borrow_field_2209__instance_field_store_rejected`, `span_field_store_1251__field_initializer_rejected`, `record_choice_field_borrow_2159__instance_field_store_rejected`, `choice_direct_field_borrow_2209__constructor_body_rejected`, `record_span_field_escape_2127__instance_field_store_rejected`.
- C++, 13 rows: `span_field_store_1251` (5), `choice_borrow_field_owning_4708` (3), `record_field_collection_store_1540` (2), and one each in `generic_choice_instantiation_guard_6166`, `choice_holds_borrows_cycle_guard_6169` and `instance_field_borrow_lambda_3701`.
