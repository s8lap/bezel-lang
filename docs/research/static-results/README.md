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
| `r5_static_trim` | yes: string spans are exempt from §9.7 | unchanged |
| `r7_static_span` | no | accepted |
| `r8_ext_second` | no | unchanged: an extension member lends only its receiver |
| `r9_longer` | no | accepted |
| `r9b_longer_generic` | yes | unchanged |
| `r10_forgotten_owned` | no, at the declaration | rejected at the return |
| `r11_ordered` | no: the generic call's result borrows from both arguments | unchanged |
| `r12_null_source` | no: the compiler already bounds a static record result by its arguments | rejected |
| `r13_choice_result` | yes, prints 4 | rejected at the caller's return: a cost of the rule |
| `r14_retyped_reference` | no | rejected (item 6) |
| `r15_owned_t_witness` | no | the witness accepted, the caller's assignment rejected |
| `r16_retyped_lambda` | no | rejected (item 6) |
| `r17_owned_choice_argument` | yes, then `DisposedAccessException`: a function value drops the borrow its `owned` choice carries | rejected (the exception for move-only arguments) |

`r13` to `r17` come from the critique. The compiler refuses `r14` and `r16` already; the
spec does not say so.

`count_borrow_holders.py` is the count of static methods in proposal 0222 §4.
