//! case: s28_9_5811
//! doc: spec
//! section: 28.9
//! title: an iterator capturing a function-typed loop variable on odd iterations and continuing after a yield
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 21.4, 21.5, 29.3
//! expect: run
//! output: 81200
//! notes: Each f: r += 1; odd r: yield k() = f()+1 and continue; even r: yield f().
//!   r=1: n+1; r=2: n+1; r=3: n+3; r=4: n+3. Total 4n+8; sum 4*19900+1600 =
//!   81200.
module M;
import System;

public class Program
  public static method Gen(fs: Array<() -> int>): IEnumerable<int>
    var r := 0;
    for var f in fs do
      r := r + 1;
      if r mod 2 = 1 then
        var k := lambda() => f() + 1;
        yield return k();
        continue;
      end if;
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
