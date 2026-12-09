//! case: s28_9_6709
//! doc: spec
//! section: 28.9
//! title: a function value stored in a record and also captured by another
//!   lambda is runtime-managed
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 9.7, 27.5
//! expect: run
//! output: 1200
//! notes: Harvested from the rev-laneG-own review (harvest-now set).
module P;
import System;
record R(f: () -> int);
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var g := lambda() => 3; var c := lambda() => g(); var r := new R(g); acc := acc + r.f() + c();
    end;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
