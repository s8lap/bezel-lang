//! case: s9_4_9502
//! doc: spec
//! section: 9.4
//! title: a lambda in a record constructor storing into the record's own
//!   inline-array element is rejected
//! rule: one inside a value kind's constructor body as a member body too
//! cites: 9.4, 22.8, 27.5
//! expect: reject
//! diagnostic: in a lambda body inside a record constructor
//! issue: 8088
//! notes: Harvested from the rev-m68 (rev68_ctor_lambda_elem_reject) review
//!   (corpus-candidates).
module Conf;
// trace: The lambda formed in the record constructor is read as a member body (9.4: "one inside a value
//   kind's constructor body as a member body too"), and its `_cells[0] := 1` is an inline-array-field chain
//   rooted at this, a store into the receiver's own storage: rejected at the store.
public record Grid
  private _cells: [3]int;
  public constructor()
    _cells := [0, 0, 0];
    var f := lambda() => do _cells[0] := 1; end;
    f();
  end constructor;
  public method Mark(i: int): int => _cells[i];
end Grid;
public class Program
  public static method Main()
    var g := new Grid();
    Console.WriteLine(g.Mark(0));
  end Main;
end Program;
