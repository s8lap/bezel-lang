# Pending tasks: evidence for proposal 0221

The model half is `docs/research/soundness/bzcore-l1/bzcore.py` with the switch `K6_pending` (off by default: the
self-test is unchanged) and `examples/tasks_and_results.py`, whose outputs are `out/tasks_*.txt` there.
`run_tasks_and_results.sh` regenerates them in about seven minutes on 4 cores.

The probes were compiled with the r48 prerelease (25714df8) under `--checked-disposal --report-trust-admissions` and
run 8 times each. All seven compile, and none draws a trust-admission line.

| Probe | Runs | Under the proposal |
|---|---|---|
| `t12_task_pending` | `DisposedAccessException`, every run | rejected |
| `t13_task_awaited` (control) | correct | accepted |
| `t20_abandoned` | exit 0; the task's line is never printed, its fault being held by a task nobody awaits | rejected |
| `t21_same_domain` | correct | rejected: the cost of the rule |
| `t22_store_first` (the repair) | correct | accepted |
| `t23_handler` | exit 0; the second task's line is never printed | rejected |
| `t24_whenall` (control) | correct | accepted |

`count_transfers.py` is the tree count of proposal 0221 §4.
