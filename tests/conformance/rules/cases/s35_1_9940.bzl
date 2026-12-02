//! case: s35_1_9940
//! doc: spec
//! section: 35.1
//! title: a payload field marked out owned with no field name is refused
//! rule: each `Identifier ":" Type` with an optional leading `owned` marker
//! cites: 35.1, 22.3
//! expect: reject
//! diagnostic: owned
//! issue: 10015
//! notes: Harvested from the rev-m61m63/rev-c41 (#10015) review (probe cc_out_owned_no_name_choice; the fix's observable is ONE diagnostic at `out owned`, which the corpus cannot gate)
module Conf;
// trace: a payload field is `Identifier ":" Type` with an optional leading `owned` marker (35.1); `out` is not that marker and `owned` is a reserved word, so `out owned: int` names no field. Rejected.
public choice F
  A(out owned: int),
  B;
end F;
