//! case: s9_4_9506
//! doc: spec
//! section: 9.4
//! title: a record method storing into a static inline-array field is legal
//! rule: The rule keys on **where the store would land** — never on the
//!   chain's root or the statement's form
//! cites: 9.4, 15.1
//! expect: run
//! stdout: 7
//! issue: 8088
//! notes: Harvested from the rev-m68 (rev68_static_array_legal) review
//!   (corpus-candidates).
module Conf;
// trace: _tab is a static field: a static is not reached through this and is not the receiver's own storage,
//   so the store `_tab[i] := 7` lands elsewhere and is legal. Mark returns _tab[1] = 7.
public record Grid
  private static _tab: [3]int := [0, 0, 0];
  public constructor() end constructor;
  public method Mark(i: int): int
    _tab[i] := 7;
    return _tab[i];
  end Mark;
end Grid;
public class Program
  public static method Main()
    var g := new Grid();
    Console.WriteLine(g.Mark(1));
  end Main;
end Program;
