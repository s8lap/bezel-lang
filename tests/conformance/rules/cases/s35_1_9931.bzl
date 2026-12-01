//! case: s35_1_9931
//! doc: spec
//! section: 35.1
//! title: an out modifier in the second payload slot of a choice case is rejected
//! rule: CaseField       ::= "owned"? Identifier ":" Type SerializedClause? EqualityClause?
//! cites: 35.1, A.3, 22.3
//! expect: reject
//! diagnostic: modifier
//! issue: 10015
//! notes: Harvested from the #10015 review (rev-c22). The same ground as s35_1_9930 in a non-first
//!   payload slot, with the modifier `out`. The `owned` marker stays legal (s35_1_9932).
module Conf;
// trace: the second payload field is `out y: int`; `out` is not an `owned` marker, so CaseField
// trace: cannot be formed there and the declaration is rejected

public choice K
  A(x: int, out y: int),
  B;
end K;

public class Program
  public static method Main()
  end Main;
end Program;
