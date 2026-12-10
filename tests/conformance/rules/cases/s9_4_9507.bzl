//! case: s9_4_9507
//! doc: spec
//! section: 9.4
//! title: a bare element store of a string into the record's own [N]string
//!   field is rejected
//! rule: The rule keys on **where the store would land** — never on the
//!   chain's root or the statement's form
//! cites: 9.4, 15.1
//! expect: reject
//! diagnostic: so a store that would land in the receiver's own storage
//! issue: 8088
//! notes: Harvested from the rev-m68 (rev68_string_elem_reject) review
//!   (corpus-candidates).
module Conf;
// trace: The bare `_c[i] := "x"` stores into the record's own inline-array field: the rule keys on where the
//   store lands, not the spelling, so it is a store into the receiver's own storage in a record method body,
//   whatever the element type: rejected.
public record Grid
  private _c: [2]string;
  public constructor() _c := ["a", "b"]; end constructor;
  public method Mark(i: int)
    _c[i] := "x";
  end Mark;
end Grid;
public class Program
  public static method Main()
    var g := new Grid();
    g.Mark(1);
  end Main;
end Program;
