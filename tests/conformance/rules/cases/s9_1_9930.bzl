//! case: s9_1_9930
//! doc: spec
//! section: 9.1
//! title: a parameter modifier in a positional record field slot is rejected
//! rule: PositionalField ::= Identifier ":" Type SerializedClause? EqualityClause?
//! cites: 9.1, A.3, 22.3
//! expect: reject
//! diagnostic: modifier
//! issue: 9993
//! notes: Harvested from the #9993 review (rev-m22, probe modifier_out_middle). A positional field is
//!   `Identifier ":" Type ...` (A.3): no modifier may precede its name, and ParamModifiers belong to
//!   parameter lists only (22.3). The `out` before `b` is the only error ground; the declaration is
//!   otherwise well formed. Accepting twin: s9_1_9932.
module Conf;
// trace: the second field is written `out b: int`; PositionalField starts with an Identifier, `out`
// trace: is not one in that slot (it is the parameter modifier of 22.3), so the record is rejected

public record R(a: int, out b: int, c: int);

public class Program
  public static method Main()
  end Main;
end Program;
