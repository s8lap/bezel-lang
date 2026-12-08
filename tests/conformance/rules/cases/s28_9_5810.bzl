//! case: s28_9_5810
//! doc: spec
//! section: 28.9
//! title: an iterator yielding before a continue and a later capture of a function-typed loop variable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.4, 21.5, 29.3
//! expect: run
//! output: 121800
//! notes: Each f: r += 1, yield f(); r odd continues, else yield k() = f()+1. r=1: n;
//!   r=2: n+1, n+2; r=3: n+2; r=4: n+3, n+4. Total 6n+12; sum 6*19900+2400
//!   = 121800.
module M;
import System;

public class Program
  public static method Gen(fs: Array<() -> int>): IEnumerable<int>
    var r := 0;
    for var f in fs do
      r := r + 1;
      yield return f();
      if r mod 2 = 1 then continue; end if;
      var k := lambda() => f() + 1;
      yield return k();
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
