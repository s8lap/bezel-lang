//! case: s28_9_5807
//! doc: spec
//! section: 28.9
//! title: a labelled continue from an inner while skips the lambda capturing a function-typed loop variable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.5
//! expect: run
//! output: 88533
//! notes: The inner while runs j to 3 unless r mod 3 = 1 at its first test, which does
//!   r += 1 and continues the outer loop (21.5). Otherwise j = 3
//!   afterwards, k() = f()+3 when r is even, then r += f(). Branch
//!   conditions depend on n mod 6; per-n values are traced by an
//!   independent model of the loop rules (selfcheck record), not by a
//!   compiler run. Sum over n in 0..199 = 88533.
module M;
import System;

public class Program
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    outer: for var f in fs do
      var j := 0;
      while j < 3 do
        j := j + 1;
        if r mod 3 = 1 then r := r + 1; continue outer; end if;
      end while;
      if r mod 2 = 0 then
        var k := lambda() => f() + j;
        r := r + k();
      end if;
      r := r + f();
    end outer;
    return r;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
