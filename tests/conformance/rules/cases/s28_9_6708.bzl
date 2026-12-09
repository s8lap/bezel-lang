//! case: s28_9_6708
//! doc: spec
//! section: 28.9
//! title: a local function value stored as a record component and called
//!   later is runtime-managed
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 9.7
//! expect: run
//! output: 600
//! notes: Harvested from the rev-laneG-own review (harvest-now set).
module P;
import System;
record R(f: () -> int);
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var g := lambda() => 3; var r := new R(g); acc := acc + r.f();
    end;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
