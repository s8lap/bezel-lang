//! case: s28_9_5626
//! doc: spec
//! section: 28.9
//! title: a loop variable of function type captured by a conditional lambda yields
//!   the running total
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9
//! expect: run
//! output: 121500
//! issue: 10439
//! notes: Run(n): r = 0; the loop adds f()+1 when r is even and always f(). Traced
//!   per n with f in n, n+1, n+2, n+3: f0 (r = 0, even): r = (n+1) + n = 2n+1;
//!   f1: r is odd, r = 3n+2; f2: r = 3n+2 has the parity of n, then adds
//!   (n+2)+1 on even and always n+2; f3 likewise with n+3. Sum over n in
//!   0..199 = 121500.
module M;
import System;

public class Program
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    for var f in fs do
      if r mod 2 = 0 then
        var k := lambda() => f() + 1;
        r := r + k();
      end if;
      r := r + f();
    end for;
    return r;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
