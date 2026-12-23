# Pending tasks: evidence for proposal 0221

The model half is `docs/research/soundness/bzcore-l1/bzcore.py` with the switch `K6_pending` (off by default: the
self-test is unchanged) and `examples/tasks_and_results.py`, whose outputs are `out/tasks_*.txt` there.
`run_tasks_and_results.sh` regenerates them in about nine minutes on 4 cores.

The probes were compiled with the r48 prerelease (25714df8) under `--checked-disposal --report-trust-admissions` and
run 8 times each. All of them compile, and none draws a trust-admission line.

| Probe | Runs | Under the proposal |
|---|---|---|
| `t12_task_pending` | `DisposedAccessException`, every run | rejected |
| `t13_task_awaited` (control) | correct | accepted |
| `t20_abandoned` | exit 0; the task's line is never printed, its fault being held by a task nobody awaits | rejected |
| `t21_same_domain` | correct | rejected: the cost of the rule |
| `t22_store_first` (the repair) | correct | accepted |
| `t23_handler` | exit 0; the second task's line is never printed | rejected |
| `t24_whenall` (control) | correct | accepted |
| `t30_wait_raises` | the task prints the other domain's 99 | rejected |
| `t31_cleared_collection` | the same | rejected |
| `t32_captured_reassigned` | the same | rejected |
| `t33_owned_iterator` | the same | rejected |
| `t34_scope_slot` | the same | rejected |
| `t35_out_task` | the same | rejected |
| `t36_returned_array` | the same | rejected |
| `t37_lambda_abandons` | the same | accepted: stays with the programmer |
| `t38_start_then_return` | correct | rejected: a cost of the rule |
| `t39_stored_in_argument` | the task prints the other domain's 99 | accepted: stays with the programmer |
| `t40_returned_array_awaited` | correct | accepted |
| `t41_scoped_handler` | an event handler, not a task, prints 99 | not covered |

`t30` to `t41` come from the critique.

`count_transfers.py` is the tree count of proposal 0221 §4.
