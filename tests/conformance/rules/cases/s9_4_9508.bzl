//! case: s9_4_9508
//! doc: spec
//! section: 9.4
//! title: a class member body storing into its own inline-array field is
//!   legal
//! rule: In every instance member body of a **value kind**
//! cites: 9.4
//! expect: run
//! stdout: 1
//! issue: 8088
//! notes: Harvested from the r45-m68-record-inline-elem-store (s9_4_0045)
//!   review (corpus-candidates).
module Conf;
// trace: Grid is a class, not a value kind, so 9.4 does not govern its member bodies: `this._cells[i] := 1`
//   is legal and At(1) = 1.

public class Grid
  private _cells: [3]int;

  public constructor()
    _cells := [0, 0, 0];
  end constructor;

  public method Mark(i: int)
    this._cells[i] := 1;
  end Mark;

  public method At(i: int): int => _cells[i];
end Grid;

public class Program
  public static method Main()
    using var g := new Grid();
    g.Mark(1);
    Console.WriteLine(g.At(1));
  end Main;
end Program;
