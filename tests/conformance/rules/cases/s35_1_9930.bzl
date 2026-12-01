//! case: s35_1_9930
//! doc: spec
//! section: 35.1
//! title: a ref modifier in a choice payload field slot is rejected
//! rule: CaseField       ::= "owned"? Identifier ":" Type SerializedClause? EqualityClause?
//! cites: 35.1, A.3, 22.3
//! expect: reject
//! diagnostic: modifier
//! issue: 10015
//! notes: Harvested from the #10015 review (rev-c22, probe reject_one_diag_each_slot_then_next_member_still_parsed,
//!   reduced to the single payload site). A payload field admits only the optional `owned` marker
//!   before its name (A.3 CaseField), never `ref`. The `ref` is the only error ground. Accepting twin:
//!   s35_1_9932.
module Conf;
// trace: `ref body: int` puts a ParamModifier where CaseField allows only an `owned` marker or the
// trace: Identifier, so the choice declaration is rejected

public choice K
  A(ref body: int),
  B;
end K;

public class Program
  public static method Main()
  end Main;
end Program;
