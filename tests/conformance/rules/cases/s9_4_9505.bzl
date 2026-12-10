//! case: s9_4_9505
//! doc: spec
//! section: 9.4
//! title: an element store through a local copy of this is legal
//! rule: The rule keys on **where the store would land** — never on the
//!   chain's root or the statement's form
//! cites: 9.4, 15.1
//! expect: run
//! stdout: 1
//! issue: 8088
//! notes: Harvested from the rev-m68 (rev68_self_alias_legal) review
//!   (corpus-candidates).
module Conf;
// trace: `var s := this;` copies the record value into the local s; `s._cells[i] := 1` lands in s's storage,
//   not in the receiver's own storage (the chain is rooted at s, not this), so it is legal. Mark returns
//   s._cells[1] = 1.
public record Grid
  public _cells: [3]int;
  public constructor() _cells := [0, 0, 0]; end constructor;
  public method Mark(i: int): int
    var s := this;
    s._cells[i] := 1;
    return s._cells[i];
  end Mark;
end Grid;
public class Program
  public static method Main()
    var g := new Grid();
    Console.WriteLine(g.Mark(1));
  end Main;
end Program;
