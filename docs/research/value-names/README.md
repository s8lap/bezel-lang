# Value names: evidence for proposal 0220

The model half is `docs/research/soundness/bzcore-l1/bzcore.py` with the switch `K5_names` (off by default: the
self-test and the recorded fields sweep are unchanged) and `examples/value_names.py`, whose outputs are
`out/value_names_*.txt` there. `python3 -I examples/value_names.py shapes` checks the 32 worked shapes.

The probes here were compiled with the r48 prerelease (25714df8) under `--checked-disposal
--report-trust-admissions` and run 12 times each. They use a nullable field and the bare `move a.f`, because
`move … with` is not implemented ([#5923](https://github.com/s8lap/bezel-lang/issues/5923)). The compiler prints
its auto-drop warning for `W` in all of them and no trust-admission line in any.

| Probe | Compiles | Runs | Under the proposal |
|---|---|---|---|
| `v1_direct` | yes | reads an object another domain owns; exit 0 | rejected |
| `v2_alias` | yes | the same | rejected |
| `v3_holder_alias` | yes | the same | rejected |
| `v4_two_params` | yes | the same | reported |
| `v5_take` | yes | the same | reported |
| `v6_getter` | yes | the same | reported |
| `v7_overwrite_alias` | yes | `DisposedAccessException`, every run | rejected (stage B) |
| `v8_taker_disposed` | yes | `DisposedAccessException`, every run | rejected (stage B) |
| `v9_direct_alias_of_taker` (control) | no: consume-site freeze | | unchanged |
| `v10_overwrite` (control) | no: use after a dominating field write | | unchanged |

Exit 0 in the first six is luck of timing, not safety: the read races with the other domain's disposal.
