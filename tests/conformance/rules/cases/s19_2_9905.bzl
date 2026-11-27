//! case: s19_2_9905
//! doc: spec
//! section: 19.2
//! title: a lambda captures a variable initialised from a case expression over two function-typed locals
//! rule: the only form an expression-position `case` admits (where the whole `case` produces a
//!   value)
//! cites: 19.2, 27.5, 28.9
//! expect: run
//! stdout: 700
//! notes: Harvested from the #9596 review (r43-rev-m254-9596, probe q02_local_arms). A
//!   lambda captures a variable initialised from an expression-position `case` whose arms are
//!   function-typed values. Even i selects a (2), odd i selects b (3); h adds 1: 100*3 + 100*4 =
//!   700. The printed total (no crash) is the oracle.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var a: (() -> int)? := lambda() => 2;
      var b: (() -> int)? := lambda() => 3;
      var g := (case i mod 2 of 0 => a, _ => b);
      var h := lambda() => g!() + 1;
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
