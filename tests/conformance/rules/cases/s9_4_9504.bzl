//! case: s9_4_9504
//! doc: spec
//! section: 9.4
//! title: an increment of an element of the record's own inline-array field
//!   is rejected
//! rule: a compound assignment or `++`/`--` classifies through its
//!   [§6.6](#sec-compound-assignments)/[§17.6](#sec-the-increment-and-decrement-operators)
//!   desugaring
//! cites: 9.4, 6.6, 17.6
//! expect: reject
//! diagnostic: cannot increment/decrement to the receiver's own storage
//! issue: 8088
//! notes: Harvested from the rev-m68 (rev68_incr_elem_reject) review
//!   (corpus-candidates).
module Conf;
// trace: `_cells[i]++` classifies through its desugaring `_cells[i] := _cells[i] + 1`, a store into the
//   receiver's own inline-array field in a record method: rejected.
public record Grid
  private _cells: [3]int;
  public constructor() _cells := [0, 0, 0]; end constructor;
  public method Mark(i: int)
    _cells[i]++;
  end Mark;
end Grid;
public class Program
  public static method Main()
    var g := new Grid();
    g.Mark(1);
  end Main;
end Program;
