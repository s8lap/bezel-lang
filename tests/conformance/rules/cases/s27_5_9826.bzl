//! case: s27_5_9826
//! doc: spec
//! section: 27.5
//! title: a loop-body closure returned under an `if` in a generic instance method is released
//!   once
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9, 14.1
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9674 review (r43-rev-c170-9674, probe q09_instance_generic). A
//!   closure local that is returned only under a branch must still be released exactly
//!   once on every exit (28.9: every class value is freed at a statically known point).
//!   Leak-only on the base (output unchanged); it guards the new release arming against a
//!   double release or an early free. Trace: Tag "t", n = 0..2 return i = n with value
//!   len("t" + i) + i + n = 2, 4, 6 and n = 3 returns 0: 12 per cycle, 50 cycles: 600.
module Conf;
import System;
public class Maker
  public Tag: string;
  public constructor(t: string) Tag := t; end constructor;
  public method Pick<T>(n: int, v: T): () -> int
    for var i in 0 ..< 3 do
      var s := Tag + i.ToString();
      var f := lambda() => s.Length + i + n;
      if i = n then
        return f;
      end if;
    end for;
    return lambda() => 0;
  end Pick;
end Maker;
public class Program
  public static method Main(): int
    var total := 0;
    using var m := new Maker("t");
    for var j in 0 ..< 200 do
      var f := m.Pick<int>(j mod 4, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
