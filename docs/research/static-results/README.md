# Static results: evidence for proposal 0222

The model half is `docs/research/soundness/bzcore-l1/bzcore.py`, statements `sta` and `staf` with the switch `results`,
and `examples/tasks_and_results.py`, whose outputs are `out/results_*.txt` there. `run_tasks_and_results.sh`
regenerates them.

The probes were compiled with the r48 prerelease (25714df8) under `--checked-disposal`, and run 8 times each where
they compile.

| Probe | Compiles today | Under the proposal |
|---|---|---|
| `r1_static_pick` | no | accepted |
| `r2_generic_pick` | yes | unchanged |
| `r3_static_wrap` | no | accepted |
| `r4_lambda_wrap` | yes | unchanged |
| `r5_static_trim` | yes, against spec §9.7 | accepted |
| `r7_static_span` | no | accepted |
| `r8_ext_second` | no | unchanged: an extension member lends only its receiver |
| `r9_longer` | no | accepted |
| `r9b_longer_generic` | yes | unchanged |
| `r10_forgotten_owned` | no, at the declaration | rejected at the return |
| `r11_ordered` | no: the generic call's result borrows from both arguments | unchanged |
| `r12_null_source` | no: the compiler already bounds a static record result by its arguments | rejected |
