//! case: s9_4_9509
//! doc: spec
//! section: 9.4
//! title: a record constructor initializing its own inline-array field
//!   element is legal
//! rule: **Constructor bodies are not receiver positions**: a record
//!   constructor initializes the value under construction
//! cites: 9.4, 22.8
//! expect: run
//! stdout: 7
//! issue: 8088
//! notes: Harvested from the r45-m68-record-inline-elem-store (s9_4_0046)
//!   review (corpus-candidates).
module Conf;
// trace: The constructor assigns `_cells := [0, 0, 0]` and then `_cells[1] := 7`: its stores to the record's
//   own storage are initialization, not receiver-position stores. At(1) = 7.

public record Grid
  private _cells: [3]int;

  public constructor()
    _cells := [0, 0, 0];
    _cells[1] := 7;
  end constructor;

  public method At(i: int): int => _cells[i];
end Grid;

public class Program
  public static method Main()
    var g := new Grid();
    Console.WriteLine(g.At(1));
  end Main;
end Program;
