//! case: s9_4_9501
//! doc: spec
//! section: 9.4
//! title: a store beyond a class-typed element of the receiver's own inline
//!   array is legal
//! rule: a store beyond such a hop lands in the borrowed heap object, not in
//!   the receiver, and is **legal**
//! cites: 9.4, 9.7, 15.1
//! expect: run
//! stdout: 6
//! issue: 8088
//! notes: Harvested from the rev-m68 (rev68_class_hop_elem_legal) review
//!   (corpus-candidates).
module Conf;
// trace: Mark(1): `_cells[i].V := 5` hops through the class-typed element (a borrow of the Cell, 9.7), so the
//   store lands in the Cell c2, not in the record, and is legal; `this._cells[i].V += 1` likewise makes V 6;
//   Mark returns 6.
public class Cell
  public V: int;
  public constructor() V := 0; end constructor;
end Cell;
public record Grid
  private _cells: [2]Cell;
  public constructor(h1: Cell, h2: Cell) _cells := [h1, h2]; end constructor;
  public method Mark(i: int): int
    _cells[i].V := 5;
    this._cells[i].V += 1;
    return _cells[i].V;
  end Mark;
end Grid;
public class Program
  public static method Main()
    using var c1 := new Cell(); using var c2 := new Cell(); var g := new Grid(c1, c2);
    Console.WriteLine(g.Mark(1));
  end Main;
end Program;
