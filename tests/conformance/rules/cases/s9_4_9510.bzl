//! case: s9_4_9510
//! doc: spec
//! section: 9.4
//! title: a static method on a record storing into a parameter's inline-array
//!   copy is legal
//! rule: In every instance member body of a **value kind**
//! cites: 9.4, 15.1
//! expect: run
//! stdout: 1
//! issue: 8088
//! notes: Harvested from the r45-m68-record-inline-elem-store (s9_4_0047)
//!   review (corpus-candidates).
module Conf;
// trace: Mark is static: it is not an instance member body and has no this. `cells[i] := 1` stores into the
//   parameter's own copy of the inline array (a value). Returns cells[2] = 1.

public record Grid
  public static method Mark(cells: [3]int, i: int): int
    cells[i] := 1;
    return cells[i];
  end Mark;
end Grid;

public class Program
  public static method Main()
    var cells: [3]int := [0, 0, 0];
    Console.WriteLine(Grid.Mark(cells, 2));
  end Main;
end Program;
