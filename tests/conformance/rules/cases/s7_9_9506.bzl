//! case: s7_9_9506
//! doc: spec
//! section: 7.9
//! title: an owning inline-array field of class elements assigned in every
//!   constructor is admitted
//! rule: A field of `[N]T` at a non-defaultable element type (a non-nullable
//!   class type is the common case), and `[N owned]T` in every form, requires
//!   an explicit initializer or assignment in every constructor like any
//!   other non-defaultable field.
//! cites: 7.9, 15.1, 17.11
//! expect: run
//! output: 4
//!   5
//! notes: Harvested from the rev-m57 (cand_s7_9_f) review
//!   (corpus-candidates).
module Conf;
// trace: Box(n) assigns v := [new Cell(), new Cell()] and sets the tags n, n + 1; Box() delegates to this(4):
//   tags 4 and 5, printed on two lines.

public class Cell
  public tag: int := 3;
  public constructor()
  end constructor;
end Cell;

public class Box
  public v: [2 owned]Cell;
  public constructor(n: int)
    v := [new Cell(), new Cell()];
    v[0].tag := n;
    v[1].tag := n + 1;
  end constructor;
  public constructor()
    this(4);
  end constructor;
end Box;

public class Program
  public static method Main()
    using var b := new Box();
    Console.WriteLine(b.v[0].tag);
    Console.WriteLine(b.v[1].tag);
  end Main;
end Program;
