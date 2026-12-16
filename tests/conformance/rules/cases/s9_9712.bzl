//! case: s9_9712
//! doc: spec
//! section: 9
//! title: a whole-record assignment copies a function-typed component stored from a
//!   local of an inner scope
//! rule: Records have value semantics: assignment copies the value.
//! cites: 9, 28.9
//! expect: run
//! output: 43
//! issue: 10506
//! notes: Harvested from the r47 rev-c-hB review (#10506, probe issue repro).
module Conf;
// trace: each iteration stores gl (x + 9) into b.F and copies b into c; b.F(2) = 11 three times is 33; after the loop c holds the copy: c.F(1) = 10; the total is 43.
public record B1
  public F: (int) -> int := lambda(x: int) => x + 1;
end B1;

public class Program
  public static method Main()
    var acc := 0;
    var c := new B1();
    for var i in 0 ..< 3 do
      var b := new B1();
      var gl := lambda(x: int) => x + 9;
      b.F := gl;
      c := b;
      acc := acc + b.F(2);
    end for;
    acc := acc + c.F(1);
    Console.WriteLine(acc);
  end Main;
end Program;
