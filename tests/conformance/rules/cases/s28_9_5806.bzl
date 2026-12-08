//! case: s28_9_5806
//! doc: spec
//! section: 28.9
//! title: an exception caught inside the loop body before a lambda captures the function-typed loop variable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.4, 31.2
//! expect: run
//! output: 81600
//! notes: Boom(v) throws for odd v before r changes. An odd f: the catch adds 1 and
//!   the lambda line is skipped. An even f: r += f, then k() = f+1. n even
//!   (f parities even, odd, even, odd): r = 2n+1, 2n+2, 4n+7, 4n+8; n odd
//!   (odd, even, odd, even): r = 1, 2n+4, 2n+5, 4n+12. Sum: 4*9900+800 over
//!   even n plus 4*10000+1200 over odd n = 81600.
module M;
import System;

public class Program
  public static method Boom(v: int): int
    if v mod 2 = 1 then throw new InvalidOperationException("x"); end if;
    return v;
  end Boom;
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var r := 0;
    for var f in fs do
      try
        r := r + Boom(f());
        var k := lambda() => f() + 1;
        r := r + k();
      catch
        InvalidOperationException => r := r + 1;
      end try;
    end for;
    return r;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
