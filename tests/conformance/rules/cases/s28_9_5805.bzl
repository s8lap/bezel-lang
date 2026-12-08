//! case: s28_9_5805
//! doc: spec
//! section: 28.9
//! title: an exception thrown out of a loop that captured a function-typed loop variable is caught outside
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.4, 31.2
//! expect: run
//! output: 1400
//! notes: Inner(n): f0 (r=0 even): r = n+1, guard r > 2n+2 false, r = 2n+1. f1: r odd,
//!   guard false, r = 3n+2. f2: n even: r even, r += n+3 gives 4n+5 > 2n+2;
//!   n odd: r odd, and 3n+2 > 2n+2 for n >= 1. The throw fires for every n,
//!   so Run returns 7; 200 * 7 = 1400.
module M;
import System;

public class Program
  public static method Inner(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    for var f in fs do
      if r mod 2 = 0 then
        var k := lambda() => f() + 1;
        r := r + k();
      end if;
      if r > 2 * n + 2 then throw new InvalidOperationException("x"); end if;
      r := r + f();
    end for;
    return r;
  end Inner;
  public static method Run(n: int): int
    try
      return Inner(n);
    catch
      InvalidOperationException => return 7;
    end try;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
