//! case: s19_2_9906
//! doc: spec
//! section: 19.2
//! title: a lambda captures a variable initialised from a case expression whose arms read a field
//! rule: the only form an expression-position `case` admits (where the whole `case` produces a
//!   value)
//! cites: 19.2, 27.5, 28.9
//! expect: run
//! stdout: 1600
//! notes: Harvested from the #9596 review (r43-rev-m254-9596, probe q03_field_arms). A
//!   lambda captures a variable initialised from an expression-position `case` whose arms are
//!   function-typed values. Both arms read bx.f (default lambda returning 7); bx.f := null
//!   afterwards does not touch g: 8 per iteration, 1600. The printed total (no crash) is the
//!   oracle.
module Conf;

public class Box
  public f: (() -> int)? := lambda() => 7;
end Box;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var bx := new Box();
      var g := (case i mod 2 of 0 => bx.f, _ => bx.f);
      var h := lambda() => g!() + 1;
      bx.f := null;
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
