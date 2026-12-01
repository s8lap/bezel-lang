//! case: s9_1_9931
//! doc: spec
//! section: 9.1
//! title: a scoped modifier in a positional record field slot is rejected
//! rule: PositionalField ::= Identifier ":" Type SerializedClause? EqualityClause?
//! cites: 9.1, A.3, 22.3
//! expect: reject
//! diagnostic: modifier
//! issue: 10014
//! notes: Harvested from the #10014 review (rev-c22). `scoped` is a contextual keyword (B.2) and a
//!   ParamModifier (22.3, A.3 ParamModifiers), not part of PositionalField. Before the fix the
//!   declaration `record R(scoped x: int)` was misparsed. Accepting twin: s9_1_9932, which spells a
//!   field NAMED `scoped`.
module Conf;
// trace: `scoped x: int` is a modifier followed by a name; PositionalField is `Identifier ":" Type`,
// trace: so the modifier is the one error ground

public record R(scoped x: int, y: int);

public class Program
  public static method Main()
  end Main;
end Program;
