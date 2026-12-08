//! case: s28_9_5808
//! doc: spec
//! section: 28.9
//! title: a reassigned function-typed loop variable captured by a lambda affects only its own iteration
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.4, 21.5
//! expect: run
//! output: 91031
//! notes: Per 21.4 the loop variable is freshly bound each iteration and assigning it
//!   affects only that iteration. r mod 3 = 0: f := n*10, r += 1, continue;
//!   else on even r f := n*3; then r += f()+1 through k. Branch conditions
//!   depend on n mod 6; per-n values are traced by an independent model of
//!   the loop rules (selfcheck record), not by a compiler run. Sum over n
//!   in 0..199 = 91031.
module M;
import System;

public class Program
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    for var f in fs do
      if r mod 3 = 0 then
        f := lambda() => n * 10;
        r := r + 1;
        continue;
      end if;
      if r mod 2 = 0 then
        f := lambda() => n * 3;
      end if;
      var k := lambda() => f() + 1;
      r := r + k();
    end for;
    return r;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
