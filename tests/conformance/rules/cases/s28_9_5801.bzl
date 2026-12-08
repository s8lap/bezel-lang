//! case: s28_9_5801
//! doc: spec
//! section: 28.9
//! title: an iterator capturing a function-typed loop variable before each yield returns every value
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.4, 29.3
//! expect: run
//! output: 121400
//! notes: Gen yields, per f (value n+j, j = 0..3), k() = f()+1 first when r is even,
//!   then r += 1, then f(). j=0 (r=0): n+1, n; j=1 (r=1, odd): n+1; j=2
//!   (r=2): n+3, n+2; j=3 (r=3): n+3. Per n 6n+10; sum 6*19900+2000 =
//!   121400.
module M;
import System;

public class Program
  public static method Gen(fs: Array<() -> int>): IEnumerable<int>
    var r := 0;
    for var f in fs do
      if r mod 2 = 0 then
        var k := lambda() => f() + 1;
        yield return k();
      end if;
      r := r + 1;
      yield return f();
    end for;
  end Gen;
  public static method Run(n: int): int
    var fs: Array<() -> int> := [lambda() => n, lambda() => n + 1, lambda() => n + 2, lambda() => n + 3];
    var t := 0;
    for var v in Gen(fs) do t := t + v; end for;
    return t;
  end Run;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Run(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
