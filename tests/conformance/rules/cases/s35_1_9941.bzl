//! case: s35_1_9941
//! doc: spec
//! section: 35.1
//! title: a parameter-modifier pair ref out before a payload field name is refused
//! rule: each `Identifier ":" Type` with an optional leading `owned` marker
//! cites: 35.1, 22.3
//! expect: reject
//! diagnostic: out
//! issue: 10015
//! notes: Harvested from the rev-c41 (#10015) review (probe cc_ref_out_run_choice)
module Conf;
// trace: the only leading marker a payload field admits is `owned` (35.1); `ref out` is a parameter-modifier pair (22.3 lists out owned as the only compound), so `ref out body: int` is not a payload field. Rejected.
public choice F
  A(ref out body: int),
  B;
end F;
