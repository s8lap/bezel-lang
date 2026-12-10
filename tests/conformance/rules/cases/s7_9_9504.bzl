//! case: s7_9_9504
//! doc: spec
//! section: 7.9
//! title: an inline-array field of a defaultable value element holds the
//!   element zero value per slot
//! rule: all-`null` at a nullable element type, the element's zero value
//!   otherwise
//! cites: 7.9, 15.1, 17.11
//! expect: run
//! output: 0
//!   0
//! notes: Harvested from the rev-m57 (cand_s7_9_d) review
//!   (corpus-candidates).
module Conf;
// trace: `[3]int` and `[2]double` are defaultable; each slot holds the element zero value: b.v[1] = 0,
//   int(b.z[1]) = int(0.0) = 0.

public class Cell
  public tag: int := 3;
  public constructor()
  end constructor;
end Cell;

public class Box
  public v: [3]int;
  public z: [2]double;
  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    var b := new Box();
    Console.WriteLine(b.v[1]);
    Console.WriteLine(int(b.z[1]));
  end Main;
end Program;
